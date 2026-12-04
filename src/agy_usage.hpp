#pragma once
#include "platform.hpp"
#include <cwchar>

namespace pulse {
inline Quota parseAgyUsage(const std::string &output) {
    const auto payload = parse(output);
    const auto &groups = field(field(field(payload, "command"), "data"), "groups");
    Quota quota;
    if (!groups.is_array())
        return quota;
    std::set<std::string> seen;
    for (const auto &group : groups) {
        const auto &buckets = field(group, "buckets");
        if (!buckets.is_array())
            continue;
        for (const auto &bucket : buckets) {
            if (boolean(bucket, "disabled"))
                continue;
            const double remaining =
                number(field(bucket, "remaining_fraction"), number(field(bucket, "remainingFraction")));
            if (remaining < 0 || remaining > 1)
                continue;
            auto id = str(bucket, "id", str(bucket, "bucket_id", str(bucket, "bucketId")));
            auto label = str(bucket, "display_name", str(bucket, "displayName", id));
            auto groupName = str(group, "display_name", str(group, "displayName"));
            auto period = str(bucket, "window");
            Window win;
            win.name = !groupName.empty() && !period.empty() ? groupName + " · " + period : std::move(label);
            if (win.name.empty() || (!id.empty() && !seen.insert(id).second))
                continue;
            if (period == "5h" || (period.empty() && id.size() >= 3 && id.compare(id.size() - 3, 3, "-5h") == 0))
                win.seconds = FIVE_HOUR_WINDOW_SECONDS;
            win.used = std::round((1 - remaining) * 10000) / 100;
            win.reset = isoTime(str(bucket, "reset_time", str(bucket, "resetTime")));
            quota.windows.push_back(std::move(win));
        }
    }
    if (quota.usable()) {
        quota.source = "agy";
        quota.observed = std::time(nullptr);
    }
    return quota;
}

// Search PATH explicitly so a binary in the working directory cannot shadow the CLI.
inline fs::path findOnPath(const wchar_t *name) {
    std::wistringstream paths(env(L"PATH"));
    std::wstring dir;
    std::error_code error;
    while (std::getline(paths, dir, L';')) {
        if (dir.size() >= 2 && dir.front() == L'"' && dir.back() == L'"')
            dir = dir.substr(1, dir.size() - 2);
        fs::path folder(dir);
        if (folder.is_absolute() && fs::is_regular_file(folder / name, error))
            return folder / name;
    }
    return {};
}

inline fs::path findAgy() {
    std::error_code error;
    const fs::path overridePath(env(L"AGY_BIN"));
    if (overridePath.is_absolute() && fs::is_regular_file(overridePath, error))
        return overridePath;
    auto exe = findOnPath(L"agy.exe");
    if (!exe.empty())
        return exe;
    for (const auto &base : {fs::path(env(L"LOCALAPPDATA")), fs::path(env(L"USERPROFILE")) / L"AppData" / L"Local"}) {
        auto candidate = base / L"agy" / L"bin" / L"agy.exe";
        if (base.is_absolute() && fs::is_regular_file(candidate, error))
            return candidate;
    }
    return {};
}

struct AgyResult {
    Quota quota;
    std::wstring error;
};

namespace agy_detail {
struct Handle {
    HANDLE value = nullptr;
    ~Handle() { close(); }
    void close() {
        if (value && value != INVALID_HANDLE_VALUE)
            CloseHandle(value);
        value = nullptr;
    }
};
struct Pipe {
    Handle input, output;
    bool open(SECURITY_ATTRIBUTES &security) {
        return CreatePipe(&input.value, &output.value, &security, 0) &&
               SetHandleInformation(input.value, HANDLE_FLAG_INHERIT, 0);
    }
    bool drain(std::string &text) const {
        char buffer[4096];
        DWORD available = 0, read = 0;
        while (PeekNamedPipe(input.value, nullptr, 0, nullptr, &available, nullptr) && available) {
            if (!ReadFile(input.value, buffer, std::min<DWORD>(available, sizeof buffer), &read, nullptr) ||
                !read)
                break;
            if (text.size() + read > 1024 * 1024)
                return false;
            text.append(buffer, read);
        }
        return true;
    }
};
inline std::wstring probeEnvironment() {
    constexpr wchar_t key[] = L"AGY_CLI_NONINTERACTIVE_HEADLESS=";
    std::vector<std::wstring> entries{std::wstring(key) + L"1"};
    if (auto vars = GetEnvironmentStringsW()) {
        for (const wchar_t *p = vars; *p; p += std::wcslen(p) + 1)
            if (_wcsnicmp(p, key, std::size(key) - 1) != 0)
                entries.emplace_back(p);
        FreeEnvironmentStringsW(vars);
    }
    std::sort(entries.begin(), entries.end(),
              [](const auto &a, const auto &b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });
    std::wstring block;
    for (const auto &entry : entries) {
        block += entry;
        block.push_back(L'\0');
    }
    return block;
}
} // namespace agy_detail

inline AgyResult fetchAgyUsage(const fs::path &exe, const std::atomic<bool> &cancel) {
    using namespace agy_detail;
    SECURITY_ATTRIBUTES security{sizeof security, nullptr, TRUE};
    Pipe output, errors;
    Handle input{CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &security,
                             OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr)};
    if (!output.open(security) || !errors.open(security) || input.value == INVALID_HANDLE_VALUE)
        return {{}, L"无法打开 AGY 命令的输出"};
    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = input.value;
    startup.hStdOutput = output.output.value;
    startup.hStdError = errors.output.value;
    PROCESS_INFORMATION info{};
    std::wstring command = L"\"" + exe.wstring() + L"\" -p /usage --output-format json";
    auto environment = probeEnvironment();
    if (cancel.load() ||
        !CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, TRUE,
                        CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT, environment.data(), nullptr,
                        &startup, &info))
        return {{}, L"无法启动 AGY 命令"};
    Handle process{info.hProcess}, thread{info.hThread};
    output.output.close();
    errors.output.close();
    std::string stdoutText, stderrText;
    const auto started = GetTickCount64();
    for (;;) {
        const DWORD state = WaitForSingleObject(process.value, 25);
        const bool validOutput = output.drain(stdoutText) && errors.drain(stderrText);
        if (state == WAIT_OBJECT_0 && validOutput)
            break;
        const bool timedOut = GetTickCount64() - started >= 20000;
        if (cancel.load() || timedOut || !validOutput || state == WAIT_FAILED) {
            TerminateProcess(process.value, 1);
            WaitForSingleObject(process.value, 1000);
            return {{}, timedOut ? L"AGY 额度查询超时" : L"AGY 额度查询未完成"};
        }
    }
    DWORD exitCode = 1;
    GetExitCodeProcess(process.value, &exitCode);
    if (stderrText.find("Authentication required") != std::string::npos ||
        stderrText.find("Please visit the URL to log in") != std::string::npos ||
        stdoutText.find("Authentication required") != std::string::npos)
        return {{}, L"请先在 AGY 中登录"};
    if (exitCode != 0)
        return {{}, L"AGY 额度命令执行失败"};
    auto quota = parseAgyUsage(stdoutText);
    if (!quota.usable())
        return {{}, L"AGY 未返回可用的额度数据"};
    return {std::move(quota), {}};
}
} // namespace pulse

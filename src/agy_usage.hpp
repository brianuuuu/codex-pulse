#pragma once
#include "platform.hpp"
#include <cctype>
#include <cstring>
#include <cwchar>

namespace pulse {
inline Quota parseAgyUsage(const std::string &output) {
    const auto payload = parse(output);
    const auto &groups = field(field(field(payload, "command"), "data"), "groups");
    Quota quota;
    if (!groups.is_array())
        return quota;
    auto endsWith = [](const std::string &s, const char *suffix) {
        const size_t n = std::strlen(suffix);
        return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
    };
    auto startsWith = [](const std::string &s, const char *prefix) {
        const size_t n = std::strlen(prefix);
        return s.size() >= n && s.compare(0, n, prefix) == 0;
    };
    auto hasWord = [](const std::string &s, const char *needle) {
        std::string lower = s;
        for (char &c : lower)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return lower.find(needle) != std::string::npos;
    };
    struct Entry {
        size_t familyOrder;
        int periodRank;
        Window window;
    };
    std::vector<Entry> entries;
    std::map<std::string, size_t> familyIndex;
    std::set<std::string> seen;
    for (const auto &group : groups) {
        const auto &buckets = field(group, "buckets");
        if (!buckets.is_array())
            continue;
        auto groupName = str(group, "display_name", str(group, "displayName", str(group, "name")));
        for (const auto &bucket : buckets) {
            if (boolean(bucket, "disabled"))
                continue;
            const double remaining =
                number(field(bucket, "remaining_fraction"), number(field(bucket, "remainingFraction")));
            if (remaining < 0 || remaining > 1)
                continue;
            auto id = str(bucket, "id", str(bucket, "bucket_id", str(bucket, "bucketId")));
            auto label = str(bucket, "display_name", str(bucket, "displayName", str(bucket, "name", id)));
            auto period = str(bucket, "window");
            if (!id.empty() && !seen.insert(id).second)
                continue;
            const bool is5h = period == "5h" || (period.empty() && endsWith(id, "-5h"));
            const bool isWeekly = period == "weekly" || (period.empty() && endsWith(id, "-weekly"));
            std::string family = groupName;
            std::string prefix = groupName;
            if (startsWith(id, "gemini-") || (id.empty() && hasWord(groupName, "gemini"))) {
                family = "gemini";
                prefix = "Gemini";
            } else if (startsWith(id, "3p-") || hasWord(groupName, "claude") || hasWord(groupName, "gpt")) {
                family = "3p";
                prefix = "Claude / GPT";
            } else if (family.empty()) {
                family = id;
            }
            Window win;
            if (is5h) {
                win.seconds = FIVE_HOUR_WINDOW_SECONDS;
                win.name = prefix.empty() ? "5 小时额度" : prefix + " 5 小时额度";
            } else if (isWeekly) {
                win.seconds = WEEK_WINDOW_SECONDS;
                win.name = prefix.empty() ? "每周额度" : prefix + " 每周额度";
            } else {
                win.name = !prefix.empty() && !period.empty() ? prefix + " · " + period : std::move(label);
            }
            if (win.name.empty())
                continue;
            win.used = std::round((1 - remaining) * 10000) / 100;
            win.reset = isoTime(str(bucket, "reset_time", str(bucket, "resetTime")));
            const auto [it, inserted] = familyIndex.emplace(family, familyIndex.size());
            (void)inserted;
            entries.push_back({it->second, is5h ? 0 : isWeekly ? 1 : 2, std::move(win)});
        }
    }
    std::stable_sort(entries.begin(), entries.end(), [](const Entry &a, const Entry &b) {
        if (a.familyOrder != b.familyOrder)
            return a.familyOrder < b.familyOrder;
        return a.periodRank < b.periodRank;
    });
    for (auto &entry : entries)
        quota.windows.push_back(std::move(entry.window));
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
    // The updater launches its own console independently of CREATE_NO_WINDOW. Disable
    // it only for this read-only probe. AGY expects the literal "true", not "1".
    constexpr wchar_t headless[] = L"AGY_CLI_NONINTERACTIVE_HEADLESS=";
    constexpr wchar_t noUpdate[] = L"AGY_CLI_DISABLE_AUTO_UPDATE=";
    std::vector<std::wstring> entries{std::wstring(headless) + L"1", std::wstring(noUpdate) + L"true"};
    if (auto vars = GetEnvironmentStringsW()) {
        for (const wchar_t *p = vars; *p; p += std::wcslen(p) + 1)
            if (_wcsnicmp(p, headless, std::size(headless) - 1) != 0 &&
                _wcsnicmp(p, noUpdate, std::size(noUpdate) - 1) != 0)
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
    startup.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;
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

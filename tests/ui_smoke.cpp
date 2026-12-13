#define UNICODE
#define _UNICODE
#include <windows.h>
#include <shellapi.h>
#include <iostream>
#include <string>
int main(int argc, char **argv) {
    int mode = argc > 1 ? atoi(argv[1]) : 0;
    HWND h = FindWindowW(L"CodexPulse.Window.1", mode == 20 ? L"Codex Pulse" : L"Codex Pulse · 演示");
    if (!h) {
        std::cerr << "No demo window\n";
        return 1;
    }
    if (mode == 20) {
        SendMessageW(h, WM_COMMAND, 103, 0);
        for (int i = 0; i < 100; ++i) {
            wchar_t label[100]{};
            GetWindowTextW(GetDlgItem(h, 103), label, 100);
            if (std::wstring(label) == L"刷新   F5")
                break;
            Sleep(100);
        }
        SendMessageW(h, WM_COMMAND, 104, 0);
        if (!OpenClipboard(nullptr))
            return 1;
        auto mem = GetClipboardData(CF_UNICODETEXT);
        auto p = mem ? static_cast<wchar_t *>(GlobalLock(mem)) : nullptr;
        std::wstring report = p ? p : L"";
        if (p)
            GlobalUnlock(mem);
        CloseClipboard();
        if (report.find(L"今日总计：300") == std::wstring::npos ||
            report.find(L"输入：240，其中缓存：120") == std::wstring::npos ||
            report.find(L"API Key 模式") == std::wstring::npos ||
            report.find(L"演示数据") != std::wstring::npos) {
            std::cerr << "Fixture report mismatch\n";
            return 1;
        }
        wchar_t self[32768]{};
        GetModuleFileNameW(nullptr, self, 32768);
        std::wstring exe = self;
        exe = exe.substr(0, exe.find_last_of(L"\\/")) + L"\\CodexPulse.exe";
        std::wstring command = L"\"" + exe + L"\"";
        STARTUPINFOW si{};
        si.cb = sizeof si;
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si,
                            &pi))
            return 1;
        DWORD wait = WaitForSingleObject(pi.hProcess, 3000), code = 1;
        GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        if (wait != WAIT_OBJECT_0 || code != 0 || !IsWindowVisible(h))
            return 1;
        std::cout << "PASS: 6 fixture / single-instance integration checks\n";
        return 0;
    }
    if (mode == 1) {
        SendMessageW(h, WM_COMMAND, 102, 0);
        SendMessageW(h, WM_COMMAND, 110, 0);
        SendMessageW(h, WM_COMMAND, 110, 0);
        SendMessageW(h, WM_COMMAND, 100, 0);
        return 0;
    }
    if (mode == 2) {
        SendMessageW(h, WM_COMMAND, 101, 0);
        return 0;
    }
    if (mode == 3) {
        SendMessageW(h, WM_COMMAND, 102, 0);
        return 0;
    }
    if (mode == 4) {
        SendMessageW(h, WM_COMMAND, 110, 0);
        SendMessageW(h, WM_COMMAND, 100, 0);
        return 0;
    }
    if (mode == 6) {
        SendMessageW(h, WM_COMMAND, 100, 0);
        SetWindowPos(h, nullptr, 100, 60, 700, 950, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    if (mode == 5) {
        SendMessageW(h, WM_COMMAND, 102, 0);
        SetWindowPos(h, nullptr, 100, 40, 840, 1140, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    if (mode == 9) {
        SendMessageW(h, WM_DESTROY, 0, 0);
        return 0;
    }
    int checks = 0;
    auto check = [&](bool ok, const char *label) {
        ++checks;
        if (!ok) {
            std::cerr << "FAIL: " << label << "\n";
            ExitProcess(1);
        }
    };
    if (mode == 21 || mode == 22) {
        // Use --demo --widget for 21 or --demo --widget=both for 22. Do not touch the clipboard.
        // Match the app's coordinate space when comparing physical bounds at fractional scale.
        SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        DWORD pid{};
        GetWindowThreadProcessId(h, &pid);
        HWND bar = nullptr;
        while ((bar = FindWindowExW(nullptr, bar, L"CodexPulse.FloatingBar.1", nullptr))) {
            DWORD owner{};
            GetWindowThreadProcessId(bar, &owner);
            if (owner == pid)
                break;
        }
        check(bar && IsWindowVisible(bar), "widget-only launch shows the bar");
        check(!IsWindowVisible(h), "widget-only launch keeps the main window hidden");
        auto barHeight = [&] {
            RECT r{};
            GetWindowRect(bar, &r);
            return r.bottom - r.top;
        };
        auto dual = [&] {
            return barHeight() == MulDiv(128, GetDpiForWindow(bar), 96);
        };
        check(barHeight() == MulDiv(mode == 22 ? 128 : 72, GetDpiForWindow(bar), 96),
              "startup selects the requested number of rows");
        SendMessageW(bar, WM_CLOSE, 0, 0);
        check(!IsWindowVisible(bar) && !IsWindowVisible(h), "closing bar leaves tray running");
        wchar_t self[32768]{};
        GetModuleFileNameW(nullptr, self, 32768);
        const std::wstring path(self);
        const auto exe = path.substr(0, path.find_last_of(L"\\/")) + L"\\CodexPulse.exe";
        for (int i = 0; i < 2; ++i) {
            std::wstring cmd = L"\"" + exe + L"\" --demo --widget";
            if (i == 1)
                cmd += L"=both";
            STARTUPINFOW si{};
            si.cb = sizeof si;
            PROCESS_INFORMATION pi{};
            check(CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr,
                                 &si, &pi), "start second widget instance");
            check(WaitForSingleObject(pi.hProcess, 5000) == WAIT_OBJECT_0, "second instance exits");
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            for (int j = 0; j < 50 && !IsWindowVisible(bar); ++j)
                Sleep(20);
            check(IsWindowVisible(bar) && !IsWindowVisible(h), "relaunch shows the existing bar and keeps it open");
            if (i == 1) {
                for (int j = 0; j < 50 && !dual(); ++j)
                    Sleep(20);
                if (!dual())
                    std::cerr << "Bar height " << barHeight() << " at " << GetDpiForWindow(bar) << " DPI\n";
                check(dual(), "second launch can request two providers without restoring dashboard");
            }
        }
        SendMessageW(h, WM_APP + 1, 0, MAKELONG(NIN_KEYSELECT, 1));
        check(IsWindowVisible(h), "restore main window from tray");
        SendMessageW(GetDlgItem(h, 129), BM_CLICK, 0, 0);
        check(!IsWindowVisible(bar), "dashboard button hides bar");
        SendMessageW(h, WM_COMMAND, 102, 0);
        check(IsWindowVisible(GetDlgItem(h, 131)), "settings exposes the provider selector");
        SendMessageW(GetDlgItem(h, 130), BM_CLICK, 0, 0);
        check(IsWindowVisible(bar) && dual(), "settings switch restores both services");
        HWND icons = GetDlgItem(h, 132);
        auto trayIconPresent = [&] {
            NOTIFYICONIDENTIFIER id{};
            id.cbSize = sizeof id;
            id.hWnd = h;
            id.uID = 1;
            RECT r{};
            return SUCCEEDED(Shell_NotifyIconGetRect(&id, &r));
        };
        check(IsWindowVisible(icons) && trayIconPresent(), "tray switch starts on with registered Codex icon");
        SendMessageW(icons, BM_CLICK, 0, 0);
        check(!trayIconPresent() && IsWindowVisible(bar) && dual(), "hiding icons preserves the dual bar");
        SendMessageW(h, WM_CLOSE, 0, 0);
        check(!IsWindowVisible(h) && IsWindowVisible(bar), "bar-only mode does not require a tray icon");
        SendMessageW(bar, WM_CLOSE, 0, 0);
        check(IsWindowVisible(h) && IsIconic(h) && !IsWindowVisible(bar), "last entry falls back to taskbar");
        SendMessageW(h, WM_SYSCOMMAND, SC_RESTORE, 0);
        SendMessageW(icons, BM_CLICK, 0, 0);
        check(trayIconPresent(), "enabling icons registers a new Codex icon");
        SendMessageW(GetDlgItem(h, 130), BM_CLICK, 0, 0);
        SendMessageW(h, WM_SYSCOMMAND, SC_MINIMIZE, 0);
        check(IsWindowVisible(bar) && !IsWindowVisible(h), "minimizing keeps the bar visible");
        SendMessageW(h, WM_APP + 1, 0, MAKELONG(NIN_KEYSELECT, 1));
        SendMessageW(h, WM_COMMAND, 100, 0);
        SendMessageW(GetDlgItem(h, 129), BM_CLICK, 0, 0);
        check(IsWindowVisible(h) && !IsWindowVisible(bar), "restore clean dashboard");
        std::cout << "PASS: " << checks << " widget-only / single-instance checks\n";
        return 0;
    }
    check(IsWindowVisible(h), "window visible");
    SendMessageW(h, WM_COMMAND, 102, 0);
    check(IsWindowVisible(GetDlgItem(h, 110)), "settings controls shown");
    SendMessageW(h, WM_COMMAND, 100, 0);
    check(!IsWindowVisible(GetDlgItem(h, 110)), "settings controls hidden on overview");
    SendMessageW(h, WM_COMMAND, 104, 0);
    check(OpenClipboard(nullptr), "clipboard opens");
    auto mem = GetClipboardData(CF_UNICODETEXT);
    check(mem != nullptr, "Unicode report copied");
    auto p = static_cast<wchar_t *>(GlobalLock(mem));
    std::wstring report = p ? p : L"";
    if (p)
        GlobalUnlock(mem);
    CloseClipboard();
    check(report.find(L"230,200") != std::wstring::npos, "report token total");
    check(report.find(L"演示数据") != std::wstring::npos, "demo label in report");
    check(report.find(L"access_token") == std::wstring::npos, "report contains no credentials");
    SendMessageW(h, WM_CLOSE, 0, 0);
    check(!IsWindowVisible(h), "close hides to tray");
    SendMessageW(h, WM_APP + 1, 0, MAKELONG(WM_LBUTTONDBLCLK, 1));
    check(IsWindowVisible(h), "tray double click restores");
    SendMessageW(h, WM_SYSCOMMAND, SC_MINIMIZE, 0);
    check(!IsWindowVisible(h), "minimize hides to tray");
    SendMessageW(h, WM_APP + 1, 0, MAKELONG(NIN_KEYSELECT, 1));
    check(IsWindowVisible(h), "tray keyboard restores");
    SendMessageW(h, WM_COMMAND, 101, 0);
    SendMessageW(h, WM_VSCROLL, SB_PAGEDOWN, 0);
    SendMessageW(h, WM_COMMAND, 100, 0);
    check(IsWindowVisible(h), "tabs and scroll remain responsive");
    std::cout << "PASS: " << checks << " UI smoke checks\n";
    return 0;
}

#pragma once
#include "ui_drawing.hpp"
#include <commctrl.h>

namespace pulse::ui {
// These values are copied from the current snapshot on the UI thread.
// No account identifiers, credentials, timers or fetches belong to the bar.
struct BarRow {
    bool agy = false, busy = false;
    std::wstring status;
    Color statusTone;
    Window primary, weekly;
};
struct BarData {
    BarRow first;
    std::optional<BarRow> second;

    bool busy() const {
        return first.busy && (!second || second->busy);
    }
    bool hasWeekly() const {
        return first.weekly.valid() || (second && second->weekly.valid());
    }
};
enum class BarAction {
    None, Grip, Source, Primary, Weekly, SecondSource, SecondPrimary, SecondWeekly, Refresh, Pin, Compact, Hide,
    Codex, Agy, Both, Copy, Settings, Reset, Moved
};
inline void appendBarModes(HMENU menu, BarMode selected) {
    auto add = [&](BarMode mode, BarAction action, const wchar_t *label) {
        AppendMenuW(menu, MF_STRING | (selected == mode ? MF_CHECKED : 0), static_cast<UINT_PTR>(action), label);
    };
    add(BarMode::Codex, BarAction::Codex, L"仅显示 Codex");
    add(BarMode::Agy, BarAction::Agy, L"仅显示 AGY");
    add(BarMode::Both, BarAction::Both, L"同时显示 Codex 和 AGY");
}
inline bool secondRow(BarAction action) {
    return action >= BarAction::SecondSource && action <= BarAction::SecondWeekly;
}
struct BarLayout {
    static constexpr float margin = 8;
    float width = 0, height = 0;
    std::array<RectF, static_cast<size_t>(BarAction::Hide) + 1> targets{};
    BarLayout(bool compact, const BarData &data) {
        const bool dual = data.second.has_value();
        const float h = compact ? 42.f : 56.f;
        // Service names and the handle form a single safe drag surface. Only the chevron
        // opens the menu, so a short drag over a name never turns into an accidental click.
        const float grip = compact ? 56.f : 68.f;
        const float source = compact ? 18.f : 22.f;
        const float quota = compact ? 74.f : 101.f;
        const float left = margin + grip, start = left + source;
        const float actions = start + quota * (data.hasWeekly() ? 2 : 1) + 5;
        const float body = h * (dual ? 2 : 1);
        auto add = [&](BarAction action, float x, float y, float w, float height) {
            targets[static_cast<size_t>(action)] = RectF(x, y, w, height);
        };
        add(BarAction::Grip, margin, margin, grip, body);
        auto addRow = [&](float y, BarAction name, BarAction primary, BarAction weekly) {
            add(name, left, y, source, h);
            add(primary, start, y, quota, h);
            if (data.hasWeekly())
                add(weekly, start + quota, y, quota, h);
        };
        addRow(margin, BarAction::Source, BarAction::Primary, BarAction::Weekly);
        if (dual)
            addRow(margin + h, BarAction::SecondSource, BarAction::SecondPrimary, BarAction::SecondWeekly);
        // Use a single shared set of tools. In two-row mode stack them to save desktop width.
        float x = actions;
        if (!compact) {
            add(BarAction::Refresh, x, margin, 30, h);
            add(BarAction::Pin, x + 30, margin, 30, h);
            if (!dual)
                x += 60;
        }
        if (dual && compact) {
            add(BarAction::Compact, x, margin, 30, h);
            add(BarAction::Hide, x, margin + h, 30, h);
            x += 30;
        } else {
            const float y = dual ? margin + h : margin;
            add(BarAction::Compact, x, y, 30, h);
            add(BarAction::Hide, x + 30, y, 28, h);
            x += 58;
        }
        width = x + 7 + margin;
        height = body + 2 * margin;
    }
    const RectF &operator[](BarAction action) const {
        return targets[static_cast<size_t>(action)];
    }
    BarAction hit(float x, float y) const {
        for (size_t i = 1; i < targets.size(); ++i)
            if (targets[i].Contains(x, y))
                return static_cast<BarAction>(i);
        return BarAction::None;
    }
};
inline std::wstring shortCountdown(time_t reset, time_t now) {
    if (!reset)
        return L"未提供";
    const auto minutes = (reset - now + 59) / 60;
    if (minutes <= 0)
        return L"待刷新";
    if (minutes >= 1440)
        return std::to_wstring(minutes / 1440) + L"d " + std::to_wstring(minutes % 1440 / 60) + L"h";
    if (minutes >= 60)
        return std::to_wstring(minutes / 60) + L"h " + std::to_wstring(minutes % 60) + L"m";
    return std::to_wstring(minutes) + L"m";
}
inline void drawBarQuota(Graphics &g, const RectF &r, const Window &q, bool compact, time_t now) {
    const auto tone = quotaTone(q);
    const float cy = r.Y + r.Height / 2, cx = r.X + (compact ? 16 : 24);
    const auto value = q.valid() ? quotaPercent(100 - q.used) : L"—";
    const auto ink = q.valid() ? usageTone(q.used) : colors.tertiary;
    if (compact) {
        rounded(g, RectF(cx - 12, cy - 11, 24, 22), 7, alpha(tone, colors.dark ? 45 : 25));
        text(g, periodLabel(q), cx - 12, cy - 11, 24, 22, 11, tone, Weight::Semibold, StringAlignmentCenter);
        fittedText(g, value, cx + 16, cy - 11, 43, 22, 14, ink);
        return;
    }
    drawSmallRing(g, q, cx, cy);
    fittedText(g, value, cx + 23, cy - 22, 54, 24, 17, ink);
    const auto wait = q.valid() ? shortCountdown(q.reset, now) : L"无数据";
    fittedText(g, wait, cx + 23, cy + 2, 54, 17, 11.5f,
               q.reset && q.reset <= now ? colors.warning : colors.secondary, Weight::Regular);
}
inline void drawBar(Graphics &g, const BarData &data, const BarSettings &prefs, const BarLayout &layout,
                    BarAction hover, BarAction pressed, time_t now) {
    const bool compact = prefs.compact;
    const float mid = layout.height / 2;
    const float m = BarLayout::margin, radius = compact ? 16.f : 20.f;
    const RectF body(m, m, layout.width - 2 * m, layout.height - 2 * m);
    // Translucent edges and a soft shadow, with an opaque center for text contrast on any wallpaper.
    for (int i = 6; i > 0; --i)
        rounded(g, RectF(m - i, m - i + 1.5f, body.Width + 2 * i, body.Height + 2 * i), radius + i,
                Color((7 - i) * 3, 8, 17, 36));
    glassPanel(g, body, radius, alpha(colors.glass, 255), false);
    const auto &grip = layout[BarAction::Grip];
    if (hover == BarAction::Grip)
        rounded(g, RectF(grip.X + 4, grip.Y + 5, grip.Width - 4, grip.Height - 10), 10,
                pressed == hover ? colors.pressed : colors.hover);
    const auto dots = hover == BarAction::Grip ? colors.accent : alpha(colors.tertiary, 168);
    for (float x : {m + 7, m + 11})
        for (int i = -1; i <= 1; ++i)
            rounded(g, RectF(x, mid + i * 4.5f - 1, 2.2f, 2.2f), 1.1f, dots);
    if (hover > BarAction::Grip && hover <= BarAction::Hide) {
        const auto &r = layout[hover];
        const bool menu = hover == BarAction::Source || hover == BarAction::SecondSource;
        const float h = menu ? 24.f : hover >= BarAction::Refresh ? 28.f : r.Height - 10;
        rounded(g, RectF(r.X, r.Y + (r.Height - h) / 2, r.Width, h), 9,
                hover == BarAction::Hide ? alpha(colors.critical, 28)
                                       : pressed == hover ? colors.pressed : colors.hover);
    }
    const auto &firstAction = layout[compact ? BarAction::Compact : BarAction::Refresh];
    auto drawRow = [&](const BarRow &row, BarAction name, BarAction primary, BarAction weekly) {
        const auto &source = layout[name];
        const float cy = source.Y + source.Height / 2;
        const float labelX = grip.X + (compact ? 14 : 17), labelW = source.X - labelX;
        const float titleY = row.status.empty() ? cy - 10 : cy - 19;
        text(g, row.agy ? L"AGY" : L"Codex", labelX, titleY, labelW, 20, compact ? 12 : 13,
             colors.text, Weight::Semibold, StringAlignmentCenter);
        drawGlyph(g, Glyph::Down, source.X + source.Width / 2 - 6, cy - 6, 12, colors.secondary);
        if (!row.status.empty())
            text(g, row.status, labelX - 2, cy, labelW + 4, 18, compact ? 10.f : 11.f, row.statusTone,
                 Weight::Regular, StringAlignmentCenter);
        for (auto x : {source.GetRight(), firstAction.X - 3})
            hairline(g, x, cy - 12, x, cy + 12, colors.separator);
        drawBarQuota(g, layout[primary], row.primary, compact, now);
        if (data.hasWeekly()) {
            if (row.weekly.valid())
                drawBarQuota(g, layout[weekly], row.weekly, compact, now);
            else {
                const auto &cell = layout[weekly];
                text(g, L"—", cell.X, cell.Y, cell.Width, cell.Height, 13, colors.tertiary,
                     Weight::Regular, StringAlignmentCenter);
            }
        }
    };
    drawRow(data.first, BarAction::Source, BarAction::Primary, BarAction::Weekly);
    if (data.second) {
        hairline(g, grip.X + 18, mid, firstAction.X - 3, mid, colors.separator);
        drawRow(*data.second, BarAction::SecondSource, BarAction::SecondPrimary, BarAction::SecondWeekly);
    }
    auto icon = [&](BarAction action, Glyph glyph, Color tone) {
        const auto &r = layout[action];
        drawGlyph(g, glyph, r.X + r.Width / 2 - 8, r.Y + r.Height / 2 - 8, 16, tone);
    };
    if (!compact) {
        icon(BarAction::Refresh, Glyph::Refresh, data.busy() ? colors.tertiary : colors.secondary);
        icon(BarAction::Pin, Glyph::Pin, prefs.pinned ? colors.accent : colors.secondary);
    }
    icon(BarAction::Compact, compact ? Glyph::Expand : Glyph::Collapse, colors.secondary);
    icon(BarAction::Hide, Glyph::Close, hover == BarAction::Hide ? colors.critical : colors.secondary);
}

inline POINT clampBarPosition(POINT pt, SIZE size, RECT work) {
    return {std::clamp(pt.x, work.left, std::max(work.left, work.right - size.cx)),
            std::clamp(pt.y, work.top, std::max(work.top, work.bottom - size.cy))};
}

class FloatingBar {
    HWND hwnd = nullptr, tooltip = nullptr;
    BarSettings &prefs;
    void (*notify)(BarAction);
    BarLayout layout{false, BarData{}};
    BarData data;
    float scale = 1;
    BarAction hover = BarAction::None, pressed = BarAction::None;
    POINT down{}, origin{};
    bool dragging = false;
    std::wstring tip;

    int pixels(float dip) const {
        return static_cast<int>(std::lround(dip * scale));
    }
    POINT position() const {
        RECT r{};
        GetWindowRect(hwnd, &r);
        return {r.left, r.top};
    }
    bool paint() const {
        SIZE size{pixels(layout.width), pixels(layout.height)};
        Canvas canvas(nullptr, size.cx, size.cy);
        if (!canvas.ok())
            return false;
        {
            Bitmap image(size.cx, size.cy, size.cx * 4, PixelFormat32bppPARGB, static_cast<BYTE *>(canvas.bits));
            Graphics g(&image);
            g.Clear(Color(0, 0, 0, 0));
            g.SetSmoothingMode(SmoothingModeAntiAlias);
            g.SetPixelOffsetMode(PixelOffsetModeHalf);
            g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
            g.ScaleTransform(scale, scale);
            drawBar(g, data, prefs, layout, hover, pressed, std::time(nullptr));
        }
        POINT from{};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        return UpdateLayeredWindow(hwnd, nullptr, nullptr, &size, canvas.dc, &from, 0, &blend, ULW_ALPHA);
    }
    std::wstring toolTip(BarAction action) const {
        switch (action) {
        case BarAction::Grip:
            return L"按住名称或手柄拖动 · 右键打开菜单";
        case BarAction::Source:
        case BarAction::SecondSource:
            return L"选择悬浮栏内容或调整显示方式";
        case BarAction::Primary:
        case BarAction::Weekly:
        case BarAction::SecondPrimary:
        case BarAction::SecondWeekly: {
            const auto &row = secondRow(action) && data.second ? *data.second : data.first;
            const auto &q = action == BarAction::Primary || action == BarAction::SecondPrimary
                                ? row.primary : row.weekly;
            const std::wstring provider = row.agy ? L"AGY" : L"Codex";
            if (!q.valid())
                return provider + L" · 暂无可用额度 · 点击查看详情";
            return provider + L" · " + windowName(q) + L" · 剩余 " + quotaPercent(100 - q.used) +
                   L"\n重置时间  " + timestamp(q.reset) + L"\n点击打开额度页";
        }
        case BarAction::Refresh:
            if (data.busy())
                return L"刷新中…";
            return data.second ? L"刷新 Codex 和 AGY" : L"立即刷新";
        case BarAction::Pin:
            return prefs.pinned ? L"取消置顶" : L"置顶";
        case BarAction::Compact:
            return prefs.compact ? L"展开悬浮栏" : L"精简模式";
        case BarAction::Hide:
            return L"隐藏悬浮栏";
        default:
            return {};
        }
    }
    void updateTips(bool create) {
        if (create) {
            tooltip = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, TOOLTIPS_CLASSW, nullptr,
                                      WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, 0, 0, 0, 0,
                                      hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);
            SendMessageW(tooltip, TTM_SETDELAYTIME, TTDT_INITIAL, 400);
        }
        if (!tooltip)
            return;
        SendMessageW(tooltip, TTM_SETMAXTIPWIDTH, 0, pixels(320));
        for (size_t i = 1; i < layout.targets.size(); ++i) {
            TOOLINFOW tool{};
            tool.cbSize = sizeof tool;
            tool.hwnd = hwnd;
            tool.uFlags = TTF_SUBCLASS;
            tool.uId = i;
            tool.lpszText = LPSTR_TEXTCALLBACKW;
            const auto &rect = layout.targets[i];
            tool.rect = {pixels(rect.X), pixels(rect.Y), pixels(rect.GetRight()), pixels(rect.GetBottom())};
            SendMessageW(tooltip, create ? TTM_ADDTOOLW : TTM_NEWTOOLRECTW, 0, reinterpret_cast<LPARAM>(&tool));
        }
    }
    void place(POINT pt, HWND centerOn = nullptr) {
        MONITORINFO info{};
        info.cbSize = sizeof info;
        // MonitorFromWindow uses the restored bounds even when the main window is minimized.
        const auto monitor = centerOn ? MonitorFromWindow(centerOn, MONITOR_DEFAULTTONEAREST)
                                      : MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        if (!GetMonitorInfoW(monitor, &info))
            return;
        const SIZE size{pixels(layout.width), pixels(layout.height)};
        const auto &area = info.rcWork;
        if (centerOn)
            pt = {(area.left + area.right - size.cx) / 2, area.top + pixels(8)};
        pt = clampBarPosition(pt, size, area);
        SetWindowPos(hwnd, nullptr, pt.x, pt.y, 0, 0, SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOSIZE);
    }
    void menu(POINT pt) {
        HMENU m = CreatePopupMenu();
        if (!m)
            return;
        auto item = [&](BarAction action, const wchar_t *name, UINT flags = 0) {
            AppendMenuW(m, MF_STRING | flags, static_cast<UINT_PTR>(action), name);
        };
        appendBarModes(m, prefs.mode);
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        item(BarAction::Primary, data.second ? L"打开 Codex 额度页" : L"打开额度页");
        if (data.second)
            item(BarAction::SecondPrimary, L"打开 AGY 额度页");
        item(BarAction::Refresh, data.second ? L"刷新 Codex 和 AGY" : L"立即刷新", data.busy() ? MF_GRAYED : 0);
        item(BarAction::Copy, L"复制用量报告");
        item(BarAction::Settings, L"打开设置");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        item(BarAction::Pin, L"始终置顶", prefs.pinned ? MF_CHECKED : 0);
        item(BarAction::Compact, L"精简模式", prefs.compact ? MF_CHECKED : 0);
        item(BarAction::Reset, L"恢复默认位置");
        item(BarAction::Hide, L"隐藏悬浮栏");
        const HWND previous = GetForegroundWindow();
        SetForegroundWindow(hwnd);
        const auto result = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
        DestroyMenu(m);
        PostMessageW(hwnd, WM_NULL, 0, 0);
        if (previous && GetForegroundWindow() == hwnd &&
            result != static_cast<int>(BarAction::Primary) && result != static_cast<int>(BarAction::SecondPrimary) &&
            result != static_cast<int>(BarAction::Settings))
            SetForegroundWindow(previous);
        if (result)
            notify(static_cast<BarAction>(result));
    }
    BarAction hit(LPARAM lp) const {
        return layout.hit(GET_X_LPARAM(lp) / scale, GET_Y_LPARAM(lp) / scale);
    }
    void activate(BarAction action) {
        if (action == BarAction::Source || action == BarAction::SecondSource) {
            const auto pos = position();
            menu({pos.x + pixels(layout[action].X), pos.y + pixels(layout[action].GetBottom())});
        } else if (action > BarAction::Grip)
            notify(action);
    }
    LRESULT handle(UINT msg, WPARAM wp, LPARAM lp) {
        switch (msg) {
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_SETCURSOR: {
            POINT pt{};
            GetCursorPos(&pt);
            ScreenToClient(hwnd, &pt);
            const auto target = layout.hit(pt.x / scale, pt.y / scale);
            SetCursor(LoadCursorW(nullptr, target <= BarAction::Grip || dragging ? IDC_SIZEALL : IDC_HAND));
            return TRUE;
        }
        case WM_NOTIFY: {
            auto hdr = reinterpret_cast<NMHDR *>(lp);
            if (hdr && hdr->hwndFrom == tooltip && hdr->code == TTN_GETDISPINFOW) {
                tip = toolTip(static_cast<BarAction>(hdr->idFrom));
                reinterpret_cast<NMTTDISPINFOW *>(lp)->lpszText = tip.data();
                return 0;
            }
            break;
        }
        case WM_LBUTTONDOWN:
            if (tooltip)
                SendMessageW(tooltip, TTM_POP, 0, 0);
            pressed = hover = hit(lp);
            origin = position();
            down = {GET_X_LPARAM(lp) + origin.x, GET_Y_LPARAM(lp) + origin.y};
            SetCapture(hwnd);
            paint();
            return 0;
        case WM_MOUSEMOVE: {
            if (GetCapture() == hwnd) {
                if (!(wp & MK_LBUTTON)) {
                    ReleaseCapture();
                    return 0;
                }
                POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                ClientToScreen(hwnd, &pt);
                const LONG dx = pt.x - down.x, dy = pt.y - down.y;
                if (!dragging && (std::abs(dx) >= pixels(4) || std::abs(dy) >= pixels(4))) {
                    dragging = true;
                    SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
                    if (tooltip)
                        SendMessageW(tooltip, TTM_POP, 0, 0);
                    hover = BarAction::None;
                    paint();
                }
                if (dragging) {
                    SetWindowPos(hwnd, nullptr, origin.x + dx, origin.y + dy, 0, 0,
                                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                    return 0;
                }
            }
            if (hover != hit(lp)) {
                hover = hit(lp);
                TRACKMOUSEEVENT track{sizeof track, TME_LEAVE, hwnd, 0};
                TrackMouseEvent(&track);
                paint();
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            hover = BarAction::None;
            paint();
            return 0;
        case WM_LBUTTONUP:
            if (GetCapture() == hwnd) {
                const auto clicked = !dragging && pressed == hit(lp) ? pressed : BarAction::None;
                ReleaseCapture(); // WM_CAPTURECHANGED commits a drag before further commands.
                activate(clicked);
            }
            return 0;
        case WM_CAPTURECHANGED:
            pressed = BarAction::None;
            if (dragging) {
                dragging = false;
                place(position());
                prefs.position = position();
                notify(BarAction::Moved);
            }
            paint();
            return 0;
        case WM_CONTEXTMENU:
            menu({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
            return 0;
        case WM_DPICHANGED: {
            scale = HIWORD(wp) / 96.f;
            auto rect = reinterpret_cast<RECT *>(lp);
            paint();
            if (!dragging)
                place({rect->left, rect->top});
            updateTips(false);
            return 0;
        }
        case WM_DISPLAYCHANGE:
        case WM_SETTINGCHANGE:
            if (!dragging && IsWindowVisible(hwnd))
                place(position());
            return 0;
        case WM_CLOSE:
            notify(BarAction::Hide);
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    static LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
        auto self = reinterpret_cast<FloatingBar *>(GetWindowLongPtrW(h, GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            self = static_cast<FloatingBar *>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
            self->hwnd = h;
            SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        return self ? self->handle(msg, wp, lp) : DefWindowProcW(h, msg, wp, lp);
    }
    bool create(HWND main) {
        WNDCLASSW cls{};
        cls.hInstance = GetModuleHandleW(nullptr);
        cls.lpfnWndProc = proc;
        cls.lpszClassName = L"CodexPulse.FloatingBar.1";
        cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        if (!RegisterClassW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
            return false;
        RECT parent{};
        GetWindowRect(main, &parent);
        const auto pt = prefs.position.value_or(POINT{parent.left, parent.top});
        // An independent top-level tool window survives hiding/minimizing the dashboard.
        hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, cls.lpszClassName,
                               L"Codex Pulse · 悬浮栏", WS_POPUP, pt.x, pt.y, 1, 1, nullptr, nullptr,
                               cls.hInstance, this);
        if (!hwnd)
            return false;
        scale = GetDpiForWindow(hwnd) / 96.f;
        updateTips(true);
        return true;
    }

  public:
    FloatingBar(BarSettings &settings, void (*callback)(BarAction)) : prefs(settings), notify(callback) {}
    bool visibleBounds(RECT &bounds) const {
        return hwnd && IsWindowVisible(hwnd) && GetWindowRect(hwnd, &bounds);
    }
    void destroy() {
        if (hwnd)
            DestroyWindow(hwnd);
        hwnd = tooltip = nullptr;
    }
    void recenter(HWND main) {
        place({}, main);
    }
    void bringToFront() {
        if (hwnd)
            SetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    bool update(HWND main, BarData next) {
        if (!prefs.visible) {
            if (hwnd && IsWindowVisible(hwnd)) {
                ShowWindow(hwnd, SW_HIDE);
                hover = pressed = BarAction::None;
            }
            return true;
        }
        data = std::move(next);
        const BarLayout updated(prefs.compact, data);
        const bool resized = layout.width != updated.width || layout.height != updated.height;
        layout = updated;
        if (!hwnd && !create(main))
            return false;
        const bool opening = !IsWindowVisible(hwnd);
        if (resized || opening) {
            hover = BarAction::None;
            updateTips(false);
            if (!dragging) {
                if (prefs.position)
                    place(*prefs.position);
                else
                    recenter(main);
            }
        }
        if (!paint())
            return false;
        const bool pinned = (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
        if (opening || prefs.pinned != pinned)
            SetWindowPos(hwnd, prefs.pinned ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        return true;
    }
};
} // namespace pulse::ui

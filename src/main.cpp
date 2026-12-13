#include "agy_usage.hpp"
#include "platform.hpp"
#include "tray_icon.hpp"
#include "floating_bar.hpp"
#include <commctrl.h>
#include <cwctype>
#include <shobjidl.h>
using namespace pulse;
using namespace pulse::ui;
using namespace Gdiplus;
namespace {
constexpr wchar_t CLASS_NAME[] = L"CodexPulse.Window.1";
constexpr wchar_t APP_VERSION[] = L"1.1.2";
constexpr UINT MSG_TRAY = WM_APP + 1, MSG_READY = WM_APP + 2, MSG_LAYOUT = WM_APP + 4, MSG_AGY_READY = WM_APP + 5;
constexpr UINT MSG_SHOW_BAR = WM_APP + 6;
constexpr UINT CODEX_TRAY_ID = 1, AGY_TRAY_ID = 2;
struct TrayItem {
    UINT id;
    bool added = false;
    HICON icon = nullptr;
    int size = 0;
    double usage = -2;
    bool light = false;
    std::wstring tooltip{};
};
TrayItem codexTray{CODEX_TRAY_ID}, agyTray{AGY_TRAY_ID};
struct AgyState {
    fs::path exe;
    Quota quota;
    std::wstring error;
    AgyResult pending;
    std::thread worker;
    std::atomic<bool> cancel{false};
    bool busy = false;
    time_t nextRefresh = 0;
};
AgyState agy;
constexpr int ID_OVERVIEW = 100, ID_AGY = 101, ID_SETTINGS = 102, ID_REFRESH = 103, ID_COPY = 104,
              ID_MORE = 105, ID_THEME = 110, ID_INTERVAL = 111, ID_ONLINE = 112, ID_TRAY = 113,
              ID_NOTIFY = 114, ID_HOME = 115, ID_AUTOSTART = 116, ID_RESET_HOME = 117,
              ID_CODEX_QUOTA = 119, ID_STATS = 120, ID_MODELS = 121, ID_SESSIONS = 122, ID_PREV = 123,
              ID_NEXT = 124, ID_MINIMIZE = 125, ID_MAXIMIZE = 126, ID_CLOSE = 127, ID_APPEARANCE = 128,
              ID_BAR = 129, ID_BAR_SETTING = 130, ID_BAR_MODE = 131, ID_TRAY_ICONS = 132;
constexpr int TAB_CODEX = 0, TAB_AGY = 1, TAB_SETTINGS = 2;
constexpr int NAV_IDS[3] = {ID_OVERVIEW, ID_AGY, ID_SETTINGS};
constexpr int CODEX_SUB_IDS[4] = {ID_CODEX_QUOTA, ID_STATS, ID_MODELS, ID_SESSIONS};

// Layout grid, in device-independent pixels.
constexpr int DEFAULT_WIDTH = 488, DEFAULT_HEIGHT = 600, MIN_WIDTH = 420, MIN_HEIGHT = 440;
constexpr int TITLE_HEIGHT = 48, NAV_TOP = 50, NAV_HEIGHT = 42, NAV_WIDTH = 84, BODY_TOP = 94;
constexpr int BOTTOM_PAD = 20, BAR_BUTTON = 96;
constexpr float PAD = 20, GAP = 14, LABEL_H = 26;
constexpr int SUMMARY_TOP = BODY_TOP + 10, SUMMARY_HEIGHT = 54;
constexpr int SUB_TOP = SUMMARY_TOP + SUMMARY_HEIGHT + 12, SUB_HEIGHT = 30, SUB_WIDTH = 56;
constexpr int QUOTA_TOP = SUB_TOP + SUB_HEIGHT + 14;
constexpr int QUOTA_HEIGHT = 240, RESET_ROW = 182, EMPTY_HEIGHT = 196;
constexpr int EXTRA_HEIGHT = 72, EXTRA_RESET_ROW = 14;
constexpr int TOKEN_HEIGHT = 112;
constexpr int LIST_ROW = 52, PAGER = 42;
constexpr int CHART_HEIGHT = 160, TODAY_HEIGHT = 140;
constexpr int SETTING_TOP = BODY_TOP + 16, SETTING_ROW = 37;
constexpr int PREFERENCES[] = {ID_THEME, ID_BAR_SETTING, ID_BAR_MODE, ID_INTERVAL,
                               ID_ONLINE, ID_NOTIFY, ID_TRAY_ICONS, ID_TRAY, ID_AUTOSTART};
constexpr int SETTING_COUNT = std::size(PREFERENCES);
constexpr int DIR_TOP = SETTING_TOP + SETTING_ROW * SETTING_COUNT + 12 + 26, DIR_HEIGHT = 64;
constexpr int CAPTION_BUTTON = 42, ACTION = 32;
// Codex sub-views: 0 = 额度, 1 = 趋势, 2 = 模型, 3 = 会话
int codexView = 0, activityPage = 0;
HWND tooltip = nullptr;
HFONT tooltipFont = nullptr;
std::wstring tooltipBuffer;
bool copied = false;
int hoveredControl = 0, themePick = -1;
HWND window = nullptr;
HINSTANCE instance = nullptr;
float dpiScale = 1;
int tab = TAB_CODEX, scrollY = 0, contentHeight = 0;
bool scrollHover = false, scrollDrag = false;
float dragOrigin = 0;
int dragScroll = 0;
Settings settings;
void onBarAction(BarAction action);
FloatingBar floatingBar(settings.bar, onBarAction);
bool demo = false, busy = false, closing = false, backdrop = false;
unsigned generation = 0;
std::thread worker;
std::atomic<bool> stopping{false};
std::mutex resultMutex;
UINT taskbarCreated = 0;
HICON windowIconLarge = nullptr, windowIconSmall = nullptr;
time_t countdownMinute = 0;
ULONG_PTR gdip = 0;
time_t nextRefresh = 0;
int failures = 0;
QuotaAlerts codexAlerts, agyAlerts;
struct Snapshot {
    Quota quota;
    Activity activity;
    std::string status = "正在读取用量…", account, identity, authSource;
    fs::path home;
    time_t refreshed = 0;
    bool cached = false, online = false;
    int retry = 0;
};
Snapshot snap, pending;
unsigned pendingGeneration = 0;

std::map<int, HWND> controls;
int px(float x) {
    return static_cast<int>(std::lround(x * dpiScale));
}
std::pair<float, float> sizeDip() {
    RECT r{};
    GetClientRect(window, &r);
    return {r.right / dpiScale, r.bottom / dpiScale};
}
int maxScroll() {
    return std::max(0, contentHeight - static_cast<int>(sizeDip().second));
}
DWORD windowsBuild() {
    using RtlGetVersionFn = LONG(WINAPI *)(OSVERSIONINFOW *);
    static const DWORD build = [] {
        OSVERSIONINFOW info{};
        info.dwOSVersionInfoSize = sizeof info;
        HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        auto fn = ntdll ? reinterpret_cast<RtlGetVersionFn>(
                              reinterpret_cast<void (*)()>(GetProcAddress(ntdll, "RtlGetVersion")))
                        : nullptr;
        return fn && fn(&info) == 0 ? info.dwBuildNumber : static_cast<DWORD>(0);
    }();
    return build;
}
DWORD personalize(const wchar_t *name, DWORD fallback) {
    DWORD value = fallback, n = sizeof value;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", name,
                 RRF_RT_REG_DWORD, nullptr, &value, &n);
    return value;
}
bool systemDark() {
    return personalize(L"AppsUseLightTheme", 1) == 0;
}
bool effectiveDark() {
    return settings.theme == 2 || (settings.theme == 0 && systemDark());
}
HMODULE uxtheme() {
    static HMODULE module = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    return module;
}
void applyNativeTheme(bool dark) {
    HMODULE ux = uxtheme();
    if (!ux)
        return;
    if (windowsBuild() >= 18362) {
        using SetPreferredAppMode = int(WINAPI *)(int);
        using FlushMenuThemes = void(WINAPI *)();
        auto setMode = reinterpret_cast<SetPreferredAppMode>(
            reinterpret_cast<void (*)()>(GetProcAddress(ux, MAKEINTRESOURCEA(135))));
        auto flush = reinterpret_cast<FlushMenuThemes>(
            reinterpret_cast<void (*)()>(GetProcAddress(ux, MAKEINTRESOURCEA(136))));
        if (setMode)
            setMode(dark ? 2 : 3);
        if (flush)
            flush();
    }
    if (tooltip) {
        using SetWindowThemeFn = HRESULT(WINAPI *)(HWND, LPCWSTR, LPCWSTR);
        auto setTheme = reinterpret_cast<SetWindowThemeFn>(
            reinterpret_cast<void (*)()>(GetProcAddress(ux, "SetWindowTheme")));
        if (setTheme)
            setTheme(tooltip, dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
    }
}
void applyBackdrop() {
    // Windows 11 22H2+ supports native Acrylic and hardware-antialiased rounded
    // corners. Windows 10 keeps a clean, artifact-free native frame.
    if (!window)
        return;
    const bool want = windowsBuild() >= 22621 && personalize(L"EnableTransparency", 1) != 0;
    bool ok = false;
    if (windowsBuild() >= 22621) {
        int type = want ? 3 : 1;
        ok = want && SUCCEEDED(DwmSetWindowAttribute(window, 38, &type, sizeof type));
        if (!ok && backdrop) {
            type = 1;
            DwmSetWindowAttribute(window, 38, &type, sizeof type);
        }
        MARGINS margins = ok ? MARGINS{-1, -1, -1, -1} : MARGINS{0, 0, 0, 0};
        DwmExtendFrameIntoClientArea(window, &margins);
    }
    backdrop = ok;
}
void invalidateAll() {
    if (window)
        RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
}
void updateColors() {
    const bool dark = effectiveDark();
    Palette p;
    p.dark = dark;
    if (dark) {
        p.base = Color(backdrop ? 219 : 255, 14, 19, 30);
        p.text = Color(240, 245, 255);
        p.secondary = Color(175, 188, 210);
        p.tertiary = Color(145, 159, 183);
        p.accent = Color(112, 165, 255);
        p.mint = Color(61, 221, 184);
        p.success = Color(82, 219, 167);
        p.warning = Color(255, 183, 76);
        p.critical = Color(255, 116, 124);
        p.glass = Color(backdrop ? 233 : 255, 26, 34, 50);
        p.rim = Color(20, 219, 232, 255);
        p.outline = Color(40, 0, 0, 0);
        p.shadow = Color(52, 0, 0, 0);
        p.track = Color(24, 202, 219, 255);
        p.thumb = Color(53, 65, 87);
        p.hover = Color(20, 200, 217, 255);
        p.pressed = Color(35, 200, 217, 255);
        p.separator = Color(31, 190, 211, 255);
        p.switchOff = Color(60, 202, 219, 255);
    } else {
        p.base = Color(backdrop ? 235 : 255, 243, 246, 252);
        p.text = Color(20, 33, 56);
        p.secondary = Color(75, 92, 119);
        p.tertiary = Color(98, 115, 142);
        p.accent = Color(42, 100, 236);
        p.mint = Color(0, 151, 130);
        p.success = Color(4, 124, 91);
        p.warning = Color(181, 95, 0);
        p.critical = Color(210, 45, 64);
        p.glass = Color(backdrop ? 235 : 255, 255, 255, 255);
        p.rim = Color(230, 255, 255, 255);
        p.outline = Color(21, 47, 73, 120);
        p.shadow = Color(20, 36, 61, 105);
        p.track = Color(18, 39, 70, 130);
        p.thumb = Color(255, 255, 255);
        p.hover = Color(14, 42, 84, 171);
        p.pressed = Color(24, 42, 84, 171);
        p.separator = Color(30, 54, 82, 125);
        p.switchOff = Color(55, 47, 72, 115);
    }
    colors = p;
    BOOL value = dark;
    DwmSetWindowAttribute(window, 20, &value, sizeof value);
    COLORREF border = dark ? RGB(44, 45, 52) : RGB(214, 216, 222);
    DwmSetWindowAttribute(window, 34, &border, sizeof border);
    applyNativeTheme(dark);
    invalidateAll();
}

// ---------------------------------------------------------------- drawing
void drawBackdrop(Graphics &g, float w, float h) {
    SolidBrush base(colors.base);
    g.FillRectangle(&base, -1.f, -1.f, w + 2, h + 2);
}
std::wstring sourceLabel() {
    if (demo)
        return L"演示数据 · 未连接账户";
    if (snap.quota.source == "online")
        return snap.cached ? L"在线缓存 · 刷新未成功" : L"在线额度 · ChatGPT";
    if (snap.quota.source == "local")
        return L"本地快照 · 可能已过期";
    return L"等待可用额度数据";
}
std::wstring statusLabel() {
    if (busy)
        return L"正在后台刷新…";
    return wide(snap.status);
}
std::wstring agyStatus() {
    if (!settings.online)
        return L"本地模式 · 已暂停 AGY 额度查询";
    if (!agy.error.empty())
        return agy.error + (agy.quota.usable() ? L" · 上次采样 " + timestamp(agy.quota.observed) : L"");
    if (agy.quota.usable())
        return L"采样 " + timestamp(agy.quota.observed);
    return L"正在读取 AGY 额度…";
}

// ---------------------------------------------------------------- pages
enum class Pass { Surface, Ink };
struct Badge {
    std::wstring label;
    Color tone;
};
struct SummaryMetric {
    std::wstring label;
    std::wstring value;
    Color tone;
};
struct ProviderHeader {
    std::wstring avatarText;
    std::wstring title;
    std::wstring subtitle;
    Badge badge;
};
void sectionLabel(Graphics &g, const std::wstring &title, float y, float w, const std::wstring &aside = {},
                  Color asideColor = Color()) {
    text(g, title, PAD + 4, y + 6, w * .45f, 18, TypeSize::heading, colors.secondary, Weight::Semibold);
    if (!aside.empty())
        text(g, aside, w * .35f, y + 6, w * .65f - PAD - 4, 18, TypeSize::caption, asideColor, Weight::Regular,
             StringAlignmentFar);
}
RectF quotaBounds(size_t index, float width, float top = QUOTA_TOP, size_t count = 2) {
    if (index >= 2)
        return RectF(PAD, top + QUOTA_HEIGHT + GAP + (index - 2) * (EXTRA_HEIGHT + GAP),
                     width - 2 * PAD, EXTRA_HEIGHT);
    if (count == 1)
        return RectF(PAD, top, width - 2 * PAD, QUOTA_HEIGHT);
    const float columnWidth = (width - 2 * PAD - GAP) / 2;
    return RectF(PAD + static_cast<float>(index) * (columnWidth + GAP), top, columnWidth, QUOTA_HEIGHT);
}
float groupHeight(const Quota &q) {
    if (q.windows.empty())
        return EMPTY_HEIGHT + GAP;
    const auto extras = q.windows.size() > 2 ? q.windows.size() - 2 : 0;
    return QUOTA_HEIGHT + GAP + extras * (EXTRA_HEIGHT + GAP);
}
float resetOffset(const RectF &r) {
    if (r.Height == EXTRA_HEIGHT)
        return EXTRA_RESET_ROW;
    return r.Width >= 352 ? 110 : RESET_ROW;
}
// The scale sweeps clockwise from lower left. Keep ticks separate from the
// continuous arc so fractional values are never rounded to a whole tick.
void drawDial(Graphics &g, const Window &q, float cx, float cy) {
    constexpr float start = 135, sweep = 270, radius = 60, stroke = 11;
    const double remaining = q.valid() ? 100. - q.used : -1;
    const float fraction = static_cast<float>(std::max(0., remaining) / 100.);
    const auto tone = quotaTone(q);
    const bool weekly = q.seconds == WEEK_WINDOW_SECONDS;
    const Color highlight = !q.valid() || q.used > 80 ? tone
                            : weekly ? Color(22, 207, 167) : Color(65, 170, 255);
    auto polar = [&](float t, float length) {
        const float a = (start + t * sweep) * 3.14159265f / 180;
        return PointF(cx + length * std::cos(a), cy + length * std::sin(a));
    };
    Pen ticks(colors.tertiary, 1.2f);
    ticks.SetLineCap(LineCapRound, LineCapRound, DashCapFlat);
    for (int i = 0; i <= 50; ++i) {
        const float t = i / 50.f;
        ticks.SetColor(t < fraction ? alpha(tone, 185) : alpha(colors.tertiary, 85));
        g.DrawLine(&ticks, polar(t, 70), polar(t, i % 5 == 0 ? 76.f : 73.f));
    }
    RectF ring(cx - radius, cy - radius, 2 * radius, 2 * radius);
    Pen rail(alpha(tone, colors.dark ? 43 : 27), stroke);
    rail.SetLineCap(LineCapRound, LineCapRound, DashCapFlat);
    g.DrawArc(&rail, ring, start, sweep);
    if (fraction > 0) {
        LinearGradientBrush gradient(PointF(cx - radius, cy + 35), PointF(cx + radius, cy - 50),
                                     tone, highlight);
        Pen arc(&gradient, stroke);
        arc.SetLineCap(LineCapRound, LineCapRound, DashCapFlat);
        g.DrawArc(&arc, ring, start, fraction * sweep);
        const auto tip = polar(fraction, radius);
        SolidBrush dot(Color(255, 255, 255));
        g.FillEllipse(&dot, tip.X - 2.8f, tip.Y - 2.8f, 5.6f, 5.6f);
    }
    auto digits = quotaPercent(remaining);
    const auto ink = q.valid() ? usageTone(q.used) : colors.tertiary;
    const std::wstring suffix = q.valid() ? L"%" : L"";
    if (q.valid())
        digits.pop_back();
    const auto weight = Weight::Semibold;
    const float font = std::min(TypeSize::quota, 78.f * TypeSize::quota /
                                std::max(1.f, measure(g, digits, TypeSize::quota, weight)));
    const float numberWidth = measure(g, digits, font, weight);
    const float unitWidth = measure(g, suffix, 18, weight);
    const float x = cx - (numberWidth + unitWidth + 2) / 2;
    text(g, digits, x, cy - 35, numberWidth + 3, 52, font, ink, weight);
    text(g, suffix, x + numberWidth + 2, cy - 15, unitWidth + 4, 26, 18, ink, weight);
    text(g, !q.valid() ? L"无数据" : remaining == 0 ? L"已用尽" : L"剩余",
         cx - 50, cy + 13, 100, 20, TypeSize::label, q.used > 80 ? tone : colors.secondary,
         Weight::Regular, StringAlignmentCenter);
    text(g, q.valid() ? L"已用 " + quotaPercent(q.used) : L"—", cx - 46, cy + 42, 92, 18,
         TypeSize::caption, colors.secondary, Weight::Regular, StringAlignmentCenter);
}
void drawReset(Graphics &g, const Window &q, const RectF &r, float x, float width, StringAlignment align) {
    const float row = r.Y + resetOffset(r);
    const auto wait = q.reset - std::time(nullptr);
    const auto label = !q.reset ? L"未提供重置时间" : wait > 0 ? duration(wait) + L"后重置" : L"等待刷新确认";
    text(g, label, x, row, width, 22, TypeSize::label, q.reset && wait <= 0 ? colors.warning : colors.text,
         Weight::Regular, align);
    if (q.reset)
        text(g, timestamp(q.reset), x, row + 22, width, 18, TypeSize::caption, colors.tertiary,
             Weight::Regular, align);
}
void drawQuota(Graphics &g, const Window &q, const RectF &r) {
    if (r.Height == EXTRA_HEIGHT) {
        const float x = r.X + 66, width = r.Width - 230;
        drawSmallRing(g, q, r.X + 34, r.Y + r.Height / 2);
        text(g, windowName(q), x, r.Y + 13, width, 22, TypeSize::body, colors.text, Weight::Semibold);
        const auto value = q.valid() ? L"剩余 " + quotaPercent(100 - q.used) + L"  ·  已用 " + quotaPercent(q.used)
                                     : L"暂无数据";
        text(g, value, x, r.Y + 37, width, 20, TypeSize::caption, q.used > 80 ? usageTone(q.used) : colors.secondary);
        drawReset(g, q, r, r.GetRight() - 162, 144, StringAlignmentFar);
        return;
    }
    const auto tone = quotaTone(q);
    const bool wideCard = r.Width >= 352;
    const float cx = r.X + r.Width * (wideCard ? .26f : .5f);
    const float mid = r.X + r.Width * (wideCard ? .72f : .5f);
    const float width = (wideCard ? r.Width * .48f : r.Width) - 24;
    const float titleY = r.Y + (wideCard ? 64 : 11);
    const auto title = windowName(q);
    const float labelWidth = std::min(width - 24, measure(g, title, TypeSize::body, Weight::Semibold));
    drawGlyph(g, q.seconds == WEEK_WINDOW_SECONDS ? Glyph::Calendar : Glyph::Clock,
              mid - (labelWidth + 22) / 2, titleY + 3, 16, tone);
    text(g, title, mid - (labelWidth - 22) / 2, titleY, labelWidth + 3, 22,
         TypeSize::body, colors.text, Weight::Semibold);
    drawDial(g, q, cx, r.Y + (wideCard ? 126 : 114));
    const float divider = r.Y + resetOffset(r) - 6;
    hairline(g, mid - width / 2 + 6, divider, mid + width / 2 - 6, divider, colors.separator);
    drawReset(g, q, r, mid - width / 2, width, StringAlignmentCenter);
}
void drawEmpty(Graphics &g, const RectF &r, const std::wstring &message) {
    const float cx = r.X + r.Width / 2;
    rounded(g, RectF(cx - 24, r.Y + 30, 48, 48), 24, alpha(colors.accent, 22));
    drawGlyph(g, Glyph::Cloud, cx - 13, r.Y + 41, 26, colors.accent);
    text(g, message, r.X + 20, r.Y + 88, r.Width - 40, 24, 15, colors.text,
         Weight::Semibold, StringAlignmentCenter);
    const auto hint = tab == TAB_AGY ? (agy.exe.empty() ? L"安装并登录 AGY CLI 后刷新" : agyStatus())
                                     : statusLabel();
    text(g, hint, r.X + 24, r.Y + 116, r.Width - 48, 48, TypeSize::label, colors.secondary,
         Weight::Regular, StringAlignmentCenter, true);
}
void drawProviderHeader(Graphics &g, const RectF &r, const ProviderHeader &header) {
    const float avatar = 42, ax = r.X, ay = r.Y + (r.Height - avatar) / 2;
    LinearGradientBrush fill(PointF(ax, ay), PointF(ax + avatar, ay + avatar),
                             tab == TAB_AGY ? Color(27, 198, 170) : Color(74, 158, 255),
                             tab == TAB_AGY ? Color(5, 121, 125) : Color(67, 70, 224));
    g.FillEllipse(&fill, ax, ay, avatar, avatar);
    if (tab == TAB_AGY)
        drawGlyph(g, Glyph::Sparkle, ax + 10, ay + 10, 22, Color(255, 255, 255));
    else if (!header.avatarText.empty())
        text(g, header.avatarText, ax, ay, avatar, avatar, TypeSize::avatar, Color(255, 255, 255),
             Weight::Semibold, StringAlignmentCenter);
    else
        drawGlyph(g, Glyph::User, ax + 10, ay + 10, 22, Color(255, 255, 255));
    const auto &badge = header.badge;
    const float labelWidth = measure(g, badge.label, TypeSize::caption, Weight::Semibold);
    RectF pill(r.GetRight() - (labelWidth + 28), r.Y + (r.Height - 24) / 2, labelWidth + 28, 24);
    rounded(g, pill, 12, alpha(badge.tone, colors.dark ? 44 : 28));
    {
        SolidBrush dot(badge.tone);
        g.FillEllipse(&dot, pill.X + 10, pill.Y + 9, 6.f, 6.f);
    }
    text(g, badge.label, pill.X + 20, pill.Y, labelWidth + 4, pill.Height, TypeSize::caption,
         badge.tone.GetValue() == colors.tertiary.GetValue() ? colors.secondary : badge.tone, Weight::Semibold);
    const float textX = ax + avatar + 12, textWidth = pill.X - textX - 10;
    text(g, header.title, textX, r.Y + 5, textWidth, 22, 15.f, colors.text, Weight::Semibold);
    text(g, header.subtitle.empty() ? sourceLabel() : header.subtitle, textX, r.Y + 29, textWidth, 18,
         TypeSize::caption, colors.secondary);
}
struct DailySeries {
    std::array<int64_t, 7> totals{};
    std::array<std::string, 7> days{};
    int64_t peak = 1, sum = 0;
    DailySeries() {
        const auto now = std::time(nullptr);
        for (int i = 0; i < 7; ++i) {
            auto tm = localTime(now);
            tm.tm_mday -= 6 - i;
            tm.tm_isdst = -1;
            days[i] = dateKey(std::mktime(&tm));
            auto it = snap.activity.daily.find(days[i]);
            totals[i] = it == snap.activity.daily.end() ? 0 : it->second.total;
            peak = std::max(peak, totals[i]);
            sum += totals[i];
        }
    }
};
void drawSummaryRow(Graphics &g, const RectF &r, const std::wstring &title,
                    const std::array<SummaryMetric, 3> &metrics) {
    drawGlyph(g, Glyph::Pulse, r.X + 18, r.Y + 15, 18, colors.accent);
    text(g, title, r.X + 44, r.Y + 12, r.Width * .45f, 22, TypeSize::body, colors.text, Weight::Semibold);
    if (tab == TAB_CODEX) {
        const DailySeries daily;
        text(g, L"近 7 天", r.GetRight() - 136, r.Y + 13, 54, 20, TypeSize::caption, colors.tertiary,
             Weight::Regular, StringAlignmentFar);
        for (int i = 0; i < 7; ++i) {
            const float height = std::max(2.f, daily.totals[i] * 18.f / daily.peak);
            rounded(g, RectF(r.GetRight() - 71 + i * 8, r.Y + 32 - height, 5, height), 2.5f,
                    !daily.totals[i] ? colors.track : i == 6 ? colors.accent : alpha(colors.accent, 110));
        }
    }
    const float column = r.Width / 3;
    for (size_t i = 0; i < metrics.size(); ++i) {
        const float x = r.X + i * column;
        if (i)
            hairline(g, x, r.Y + 50, x, r.GetBottom() - 20, colors.separator);
        text(g, metrics[i].label, x + 18, r.Y + 45, column - 22, 18, TypeSize::caption, colors.secondary);
        fittedText(g, metrics[i].value, x + 18, r.Y + 65, column - 24, 32, TypeSize::metric, metrics[i].tone);
    }
}
float drawQuotaSection(Graphics &g, float w, Pass pass, const Quota &quota, const std::wstring &emptyLabel,
                       const std::wstring &summaryTitle, const std::array<SummaryMetric, 3> &metrics) {
    const bool ink = pass == Pass::Ink;
    const float cw = w - 2 * PAD;
    if (quota.windows.empty()) {
        RectF r(PAD, QUOTA_TOP, cw, EMPTY_HEIGHT);
        ink ? drawEmpty(g, r, emptyLabel) : glassPanel(g, r);
    } else {
        for (size_t i = 0; i < quota.windows.size(); ++i) {
            const auto r = quotaBounds(i, w, QUOTA_TOP, quota.windows.size());
            if (!g.IsVisible(r))
                continue;
            if (ink) {
                const auto &q = quota.windows[i];
                GraphicsPath path;
                roundedPath(path, r, CARD_RADIUS);
                LinearGradientBrush tint(PointF(r.X, r.Y - 1), PointF(r.X, r.GetBottom()),
                                         alpha(quotaTone(q), colors.dark ? 23 : 15), alpha(quotaTone(q), 0));
                g.FillPath(&tint, &path);
                drawQuota(g, q, r);
            } else
                glassPanel(g, r);
        }
    }
    RectF summary(PAD, QUOTA_TOP + groupHeight(quota), cw, TOKEN_HEIGHT);
    ink ? drawSummaryRow(g, summary, summaryTitle, metrics) : glassPanel(g, summary);
    return summary.GetBottom() + BOTTOM_PAD;
}
int pageCapacity() {
    const float h = sizeDip().second;
    return std::max(1, static_cast<int>((h - QUOTA_TOP - BOTTOM_PAD - PAGER - 8) / LIST_ROW));
}
int activityItemCount() {
    return codexView == 2 ? static_cast<int>(snap.activity.models.size())
                          : static_cast<int>(snap.activity.recent.size());
}
int pageCount() {
    return std::max(1, (activityItemCount() + pageCapacity() - 1) / pageCapacity());
}
void drawChart(Graphics &g, const RectF &r) {
    const auto [totals, days, peak, sum] = DailySeries{};
    text(g, L"近 7 天", r.X + 14, r.Y + 10, r.Width * .5f, 18, TypeSize::label, colors.secondary);
    text(g, shortCount(sum), r.X + r.Width * .4f, r.Y + 10, r.Width * .6f - 14, 18, TypeSize::body, colors.text,
         Weight::Semibold, StringAlignmentFar);
    const float left = r.X + 10, column = (r.Width - 20) / 7;
    const float labelY = r.GetBottom() - 24, base = labelY - 4, top = r.Y + 52, maxHeight = base - top;
    const float barWidth = std::min(20.f, column * .42f);
    for (int i = 0; i < 7; ++i) {
        const float x = left + static_cast<float>(i) * column;
        const float height =
            totals[i] ? std::max(4.f, static_cast<float>(totals[i]) * maxHeight / static_cast<float>(peak)) : 3.f;
        RectF bar(x + (column - barWidth) / 2, base - height, barWidth, height);
        const float radius = std::min(6.f, std::min(barWidth / 2, height / 2));
        rounded(g, bar, radius,
                i == 6 && totals[i] ? colors.accent
                : totals[i]         ? alpha(colors.accent, colors.dark ? 88 : 68)
                                    : colors.track);
        if (totals[i])
            text(g, shortCount(totals[i]), x, bar.Y - 17, column, 15, 10.5f, i == 6 ? colors.text : colors.tertiary,
                 Weight::Regular, StringAlignmentCenter);
        text(g, i == 6 ? L"今天" : wide(days[i].substr(5)), x, labelY, column, 18, TypeSize::caption,
             i == 6 ? colors.text : colors.tertiary, i == 6 ? Weight::Semibold : Weight::Regular,
             StringAlignmentCenter);
    }
}
void drawToday(Graphics &g, const RectF &r) {
    struct Row {
        const wchar_t *name;
        int64_t value;
        bool child;
    };
    const Row rows[] = {{L"输入", snap.activity.today.input, false},
                        {L"缓存输入", snap.activity.today.cached, true},
                        {L"输出", snap.activity.today.output, false},
                        {L"推理输出", snap.activity.today.reasoning, true}};
    float y = r.Y + 6;
    for (const auto &row : rows) {
        const float indent = row.child ? 14.f : 0.f;
        if (row.child)
            hairline(g, r.X + 18, y + 6, r.X + 19, y + 18, colors.separator);
        text(g, row.name, r.X + 14 + indent, y, r.Width * .5f, 24, row.child ? TypeSize::label : TypeSize::body,
             row.child ? colors.secondary : colors.text);
        text(g, count(row.value), r.X + r.Width * .4f, y, r.Width * .6f - 14, 24,
             row.child ? TypeSize::label : TypeSize::body, row.child ? colors.secondary : colors.text,
             Weight::Regular, StringAlignmentFar);
        y += 24;
    }
    hairline(g, r.X + 14, y + 3, r.GetRight() - 14, y + 4, colors.separator);
    y += 7;
    text(g, L"合计", r.X + 14, y, r.Width * .5f, 26, TypeSize::body, colors.text, Weight::Semibold);
    text(g, count(snap.activity.today.total), r.X + r.Width * .4f, y, r.Width * .6f - 14, 26, TypeSize::body,
         colors.text, Weight::Semibold, StringAlignmentFar);
}
float drawTrend(Graphics &g, float w, float y, Pass pass) {
    const bool ink = pass == Pass::Ink;
    const float cw = w - 2 * PAD;
    RectF chart(PAD, y, cw, CHART_HEIGHT);
    ink ? drawChart(g, chart) : glassPanel(g, chart);
    y = chart.GetBottom() + 10;
    if (ink)
        sectionLabel(g, L"今天", y, w);
    y += 24;
    RectF today(PAD, y, cw, TODAY_HEIGHT);
    ink ? drawToday(g, today) : glassPanel(g, today);
    y = today.GetBottom() + 8;
    if (ink) {
        const auto summary = L"文件 " + std::to_wstring(snap.activity.files) + L"   ·   会话 " +
                             std::to_wstring(snap.activity.sessions);
        text(g, summary, PAD + 4, y, cw * .7f, 18, TypeSize::caption, colors.tertiary);
        if (snap.activity.partial || snap.activity.malformed) {
            const auto note = snap.activity.partial ? std::wstring(L"索引中")
                                                    : L"异常 " + std::to_wstring(snap.activity.malformed);
            text(g, note, PAD + cw * .5f, y, cw * .5f - 4, 18, TypeSize::caption, colors.warning, Weight::Regular,
                 StringAlignmentFar);
        }
    }
    return y + 18 + BOTTOM_PAD;
}
float drawList(Graphics &g, float w, float h, float y, Pass pass) {
    const bool ink = pass == Pass::Ink;
    const float cw = w - 2 * PAD;
    activityPage = std::clamp(activityPage, 0, pageCount() - 1);
    const int first = activityPage * pageCapacity(), last = std::min(activityItemCount(), first + pageCapacity());
    if (first >= last) {
        RectF empty(PAD, y, cw, 112);
        if (!ink)
            glassPanel(g, empty);
        else {
            drawGlyph(g, codexView == 2 ? Glyph::Models : Glyph::Session, w / 2 - 11, y + 30, 22, colors.tertiary);
            text(g, L"暂无记录", PAD, y + 60, cw, 22, TypeSize::label, colors.tertiary, Weight::Regular,
                 StringAlignmentCenter);
        }
        return h;
    }
    RectF card(PAD, y, cw, static_cast<float>(last - first) * LIST_ROW + 8);
    if (!ink) {
        glassPanel(g, card);
        for (int i = first + 1; i < last; ++i) {
            const float line = card.Y + 4 + static_cast<float>(i - first) * LIST_ROW;
            hairline(g, card.X + 14, line, card.GetRight() - 14, line + 1, colors.separator);
        }
        return h;
    }
    std::vector<std::pair<std::string, Tokens>> models(snap.activity.models.begin(), snap.activity.models.end());
    std::sort(models.begin(), models.end(), [](auto &a, auto &b) { return a.second.total > b.second.total; });
    int64_t modelSum = 0, modelPeak = 1;
    for (const auto &m : models) {
        modelSum += m.second.total;
        modelPeak = std::max(modelPeak, m.second.total);
    }
    const float x = card.X + 14, valueWidth = 104, nameWidth = cw - 28 - valueWidth - 8;
    for (int i = first; i < last; ++i) {
        const float ry = card.Y + 4 + static_cast<float>(i - first) * LIST_ROW;
        if (codexView == 2) {
            const auto &model = models[i];
            text(g, wide(model.first), x, ry + 8, nameWidth, 20, TypeSize::body, colors.text);
            RectF bar(x, ry + 34, nameWidth, 4);
            rounded(g, bar, 2, colors.track);
            if (model.second.total > 0)
                rounded(g,
                        RectF(bar.X, bar.Y,
                              std::max(4.f, bar.Width * static_cast<float>(model.second.total) /
                                                static_cast<float>(modelPeak)),
                              bar.Height),
                        2, colors.accent);
            text(g, shortCount(model.second.total), card.GetRight() - 14 - valueWidth, ry + 8, valueWidth, 20,
                 TypeSize::listValue, colors.text, Weight::Semibold, StringAlignmentFar);
            const double share = modelSum ? static_cast<double>(model.second.total) * 100 / modelSum : 0;
            text(g, percent(share, 1), card.GetRight() - 14 - valueWidth, ry + 28, valueWidth, 16, TypeSize::caption,
                 colors.tertiary, Weight::Regular, StringAlignmentFar);
        } else {
            const auto &item = snap.activity.recent[i];
            text(g, wide(item.model), x, ry + 8, nameWidth, 20, TypeSize::body, colors.text);
            text(g, timestamp(item.last) + L"  ·  " + wide(item.id.substr(0, 8)), x, ry + 28, nameWidth, 16,
                 TypeSize::caption, colors.tertiary);
            text(g, shortCount(item.total.total), card.GetRight() - 14 - valueWidth, ry + 16, valueWidth, 20,
                 TypeSize::listValue, colors.text, Weight::Semibold, StringAlignmentFar);
        }
    }
    if (pageCount() > 1)
        text(g, std::to_wstring(activityPage + 1) + L" / " + std::to_wstring(pageCount()), w / 2 - 40,
             h - BOTTOM_PAD - ACTION, 80, ACTION, TypeSize::caption, colors.secondary, Weight::Regular,
             StringAlignmentCenter);
    return h;
}
Badge codexBadge() {
    if (demo)
        return {L"演示", colors.accent};
    if (busy)
        return {L"同步中", colors.accent};
    if (snap.quota.limitReached)
        return {L"已达上限", colors.critical};
    if (snap.cached || snap.quota.source == "local")
        return {snap.quota.source == "local" ? L"本地快照" : L"缓存", colors.warning};
    if (snap.online)
        return {L"已连接", colors.success};
    return {L"未连接", colors.tertiary};
}
std::wstring emptyCodexLabel() {
    if (busy)
        return L"同步中";
    if (!settings.online)
        return L"离线模式";
    if (snap.authSource == "API Key 模式")
        return L"API Key";
    if (snap.account.empty())
        return L"未登录";
    return L"无额度数据";
}
float drawCodexPage(Graphics &g, float w, float h, Pass pass) {
    const bool ink = pass == Pass::Ink;
    const float cw = w - 2 * PAD;
    const auto account = wide(snap.account);
    std::wstring avatar;
    if (!account.empty() && std::iswalnum(account[0]))
        avatar.assign(1, static_cast<wchar_t>(std::towupper(account[0])));
    std::wstring plan = wide(snap.quota.plan);
    if (!plan.empty())
        plan[0] = static_cast<wchar_t>(std::towupper(plan[0]));
    std::wstring credits = snap.quota.unlimited ? L"∞ Credits"
                           : snap.quota.creditBalance.empty() ? L""
                                                              : wide(snap.quota.creditBalance) + L" Credits";
    std::wstring subtitle = plan.empty() ? credits : credits.empty() ? plan : plan + L"  ·  " + credits;
    RectF header(PAD, SUMMARY_TOP, cw, SUMMARY_HEIGHT);
    if (!ink) {
        segmentTrack(g, RectF(PAD, SUB_TOP, SUB_WIDTH * 4, SUB_HEIGHT), 10);
    } else {
        drawProviderHeader(g, header, {avatar, account.empty() ? L"Codex" : account, subtitle, codexBadge()});
        if (codexView == 0 && snap.quota.observed)
            text(g, L"更新于  " + timestamp(snap.quota.observed), PAD + SUB_WIDTH * 4 + 8, SUB_TOP,
                 cw - SUB_WIDTH * 4 - 12, SUB_HEIGHT, TypeSize::caption, colors.tertiary, Weight::Regular,
                 StringAlignmentFar);
    }
    if (codexView == 0) {
        const std::array<SummaryMetric, 3> metrics{
            {{L"今天", shortCount(snap.activity.today.total), colors.text},
             {L"近 7 天", shortCount(snap.activity.week.total), colors.text},
             {L"近 30 天", shortCount(snap.activity.month.total), colors.text}}};
        return drawQuotaSection(g, w, pass, snap.quota, emptyCodexLabel(), L"本机 Token", metrics);
    }
    return codexView == 1 ? drawTrend(g, w, QUOTA_TOP, pass) : drawList(g, w, h, QUOTA_TOP, pass);
}
Quota demoAgyQuota() {
    const time_t now = std::time(nullptr);
    Quota q;
    q.source = "agy";
    q.observed = now;
    Window a;
    a.name = "Gemini 5 小时额度";
    a.used = 18.5;
    a.seconds = FIVE_HOUR_WINDOW_SECONDS;
    a.reset = now + 9600;
    Window b;
    b.name = "Gemini 每周额度";
    b.used = 42.0;
    b.seconds = WEEK_WINDOW_SECONDS;
    b.reset = now + 312000;
    q.windows = {std::move(a), std::move(b)};
    return q;
}
const Quota &displayedAgyQuota(Quota &storage) {
    if (demo && agy.exe.empty() && agy.quota.windows.empty()) {
        storage = demoAgyQuota();
        return storage;
    }
    return agy.quota;
}
Badge agyBadge(const Quota &q) {
    if (demo && agy.exe.empty())
        return {L"演示", colors.accent};
    if (agy.exe.empty())
        return {L"未安装", colors.tertiary};
    if (!settings.online)
        return {L"已暂停", colors.tertiary};
    if (agy.busy && !q.usable())
        return {L"同步中", colors.accent};
    if (!agy.error.empty())
        return {agy.error == L"请先在 AGY 中登录" ? L"未登录" : L"异常", colors.warning};
    if (q.usable())
        return {L"已连接", colors.success};
    return {L"未连接", colors.tertiary};
}
float drawAgyPage(Graphics &g, float w, Pass pass) {
    const bool ink = pass == Pass::Ink;
    const float cw = w - 2 * PAD;
    Quota preview;
    const Quota &q = displayedAgyQuota(preview);
    const bool showQuota = (demo && agy.exe.empty()) || (!agy.exe.empty() && settings.online);
    const Quota emptyQuota{};
    const Quota &activeQuota = showQuota ? q : emptyQuota;
    const auto *fiveHour = lowestRemaining(activeQuota, FIVE_HOUR_WINDOW_SECONDS);
    const auto *lowest = lowestRemaining(activeQuota);
    std::wstring subtitle = demo && agy.exe.empty() ? L"AGY CLI  ·  本地查询"
                            : agy.exe.empty()       ? L"未检测到 agy.exe"
                            : !settings.online      ? L"本地模式"
                                                    : L"AGY CLI  ·  " + std::to_wstring(q.windows.size()) + L" 项额度";
    std::wstring emptyText = agy.exe.empty()    ? L"未检测到 AGY"
                             : !settings.online ? L"离线模式"
                             : agy.busy         ? L"同步中"
                             : !agy.error.empty() ? (agy.error == L"请先在 AGY 中登录" ? L"未登录" : L"无额度数据")
                                                  : L"无额度数据";
    RectF header(PAD, SUMMARY_TOP, cw, SUMMARY_HEIGHT);
    if (ink) {
        drawProviderHeader(g, header, {L"A", L"AGY", subtitle, agyBadge(q)});
        text(g, L"额度", PAD + 4, SUB_TOP, w * .45f, SUB_HEIGHT, TypeSize::heading, colors.secondary,
             Weight::Semibold);
        if (activeQuota.observed)
            text(g, L"更新于  " + timestamp(activeQuota.observed), w * .45f, SUB_TOP, w * .55f - PAD - 4, SUB_HEIGHT,
                 TypeSize::caption, colors.tertiary, Weight::Regular, StringAlignmentFar);
    }
    const auto fiveText = fiveHour ? percent(std::clamp(100. - fiveHour->used, 0., 100.), 1) : L"—";
    const auto lowText = lowest ? percent(std::clamp(100. - lowest->used, 0., 100.), 1) : L"—";
    const Color fiveTone = fiveHour ? usageTone(fiveHour->used) : colors.tertiary;
    const Color lowTone = lowest ? usageTone(lowest->used) : colors.tertiary;
    const std::array<SummaryMetric, 3> metrics{
        {{L"5 小时剩余", fiveText, fiveTone},
         {L"最低剩余", lowText, lowTone},
         {L"额度窗口", std::to_wstring(activeQuota.windows.size()), colors.text}}};
    return drawQuotaSection(g, w, pass, activeQuota, emptyText, L"额度摘要", metrics);
}
bool autostart() {
    return demo ? settings.autostart : autostartRegistered();
}
std::wstring themeLabel() {
    return settings.theme == 0 ? L"跟随系统" : settings.theme == 1 ? L"浅色" : L"深色";
}
float drawSettings(Graphics &g, float w, Pass pass) {
    const bool ink = pass == Pass::Ink;
    const float cw = w - 2 * PAD;
    RectF rows(PAD, SETTING_TOP, cw, SETTING_ROW * SETTING_COUNT);
    if (!ink) {
        glassPanel(g, rows);
        for (int i = 1; i < SETTING_COUNT; ++i) {
            const float line = rows.Y + static_cast<float>(i * SETTING_ROW);
            hairline(g, rows.X + 54, line, rows.GetRight() - 14, line + 1, colors.separator);
        }
    }
    if (ink)
        sectionLabel(g, L"数据目录", DIR_TOP - LABEL_H, w);
    RectF dir(PAD, DIR_TOP, cw, DIR_HEIGHT);
    if (!ink)
        glassPanel(g, dir);
    else {
        const auto home = !settings.home.empty() ? fs::path(settings.home)
                          : demo ? fs::path(L"%USERPROFILE%\\.codex") : defaultHome();
        const float width = cw - 28 - 2 * ACTION - 14;
        text(g, home.wstring(), dir.X + 14, dir.Y + 13, width, 18, TypeSize::label, colors.text, Weight::Regular,
             StringAlignmentNear, false, StringTrimmingEllipsisPath);
        text(g, demo ? L"演示数据" : wide(snap.authSource.empty() ? "未连接" : snap.authSource), dir.X + 14,
             dir.Y + 34, width, 16, TypeSize::caption, colors.tertiary, Weight::Regular, StringAlignmentNear, false,
             StringTrimmingEllipsisPath);
    }
    const float y = dir.GetBottom() + 14;
    if (ink)
        text(g, std::wstring(L"Codex Pulse ") + APP_VERSION, PAD, y, cw, 18, TypeSize::caption, colors.tertiary,
             Weight::Regular, StringAlignmentCenter);
    return y + 18 + BOTTOM_PAD;
}
float drawPage(Graphics &g, float w, float h, Pass pass) {
    auto state = g.Save();
    g.SetClip(RectF(0, BODY_TOP, w, std::max(1.f, h - BODY_TOP)), CombineModeIntersect);
    g.TranslateTransform(0, static_cast<float>(-scrollY));
    const float end = tab == TAB_CODEX ? drawCodexPage(g, w, h, pass)
                      : tab == TAB_AGY ? drawAgyPage(g, w, pass)
                                       : drawSettings(g, w, pass);
    g.Restore(state);
    return end;
}
void drawSurfaces(Graphics &g, float w, float h) {
    drawBackdrop(g, w, h);
    hairline(g, PAD, NAV_TOP + NAV_HEIGHT, w - PAD, NAV_TOP + NAV_HEIGHT, colors.separator);
    hairline(g, w - 3 * CAPTION_BUTTON - 5, 16, w - 3 * CAPTION_BUTTON - 5, 32, colors.separator);
    drawPage(g, w, h, Pass::Surface);
}
void drawHeader(Graphics &g, float w) {
    brandMark(g, PAD, 12, 24);
    text(g, L"Codex Pulse", PAD + 33, 0, w - 320, TITLE_HEIGHT, TypeSize::title, colors.text, Weight::Semibold);
}
bool scrollThumb(RectF &thumb) {
    const int limit = maxScroll();
    if (limit <= 0)
        return false;
    const auto [w, h] = sizeDip();
    const float track = h - BODY_TOP - 12;
    const float size = std::max(32.f, track * (h - BODY_TOP) / std::max(1.f, contentHeight - float(BODY_TOP)));
    const float width = scrollHover || scrollDrag ? 6.f : 4.f;
    thumb = RectF(w - 6 - width, BODY_TOP + 4 + (track - size) * scrollY / limit, width, size);
    return true;
}
void drawScrollbar(Graphics &g) {
    RectF thumb;
    if (scrollThumb(thumb))
        rounded(g, thumb, thumb.Width / 2, alpha(colors.text, scrollHover || scrollDrag ? 120 : 60));
}
void prepare(Graphics &g) {
    g.Clear(Color(0, 0, 0, 0));
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    g.ScaleTransform(dpiScale, dpiScale);
}
// ---------------------------------------------------------------- controls
int navIndex(int id) {
    for (int i = 0; i < 3; ++i)
        if (NAV_IDS[i] == id)
            return i;
    return -1;
}
int codexSubIndex(int id) {
    for (int i = 0; i < 4; ++i)
        if (CODEX_SUB_IDS[i] == id)
            return i;
    return -1;
}
void setText(int id, const std::wstring &s) {
    auto it = controls.find(id);
    if (it == controls.end())
        return;
    wchar_t current[256]{};
    GetWindowTextW(it->second, current, 256);
    if (s != current)
        SetWindowTextW(it->second, s.c_str());
}
std::wstring barModeLabel() {
    return settings.bar.mode == BarMode::Both ? L"Codex + AGY"
         : settings.bar.mode == BarMode::Agy ? L"AGY" : L"Codex";
}
std::wstring alertLabel() {
    return settings.notify ? L"剩余 " + std::to_wstring(settings.alertRemaining) + L"% 时" : L"已关闭";
}
bool hasBackgroundTarget() {
    return settings.showTrayIcons || settings.bar.visible;
}
const wchar_t *minimizeLabel() {
    return settings.showTrayIcons ? L"最小化到托盘" : settings.bar.visible ? L"最小化到悬浮栏" : L"最小化方式";
}
void updateControlText() {
    setText(ID_THEME, L"外观：" + themeLabel());
    setText(ID_INTERVAL, L"刷新频率：" + std::to_wstring(settings.interval / 60) + L" 分钟");
    setText(ID_ONLINE, settings.online ? L"在线额度：开" : L"在线额度：关");
    setText(ID_TRAY_ICONS, settings.showTrayIcons ? L"显示托盘图标：开" : L"显示托盘图标：关");
    setText(ID_TRAY, hasBackgroundTarget() ? std::wstring(minimizeLabel()) + (settings.tray ? L"：开" : L"：关")
                                          : L"最小化方式：保留在任务栏");
    EnableWindow(controls.at(ID_TRAY), hasBackgroundTarget());
    setText(ID_CLOSE, settings.showTrayIcons ? L"收起到托盘"
                      : settings.bar.visible ? L"收起到悬浮栏" : L"最小化到任务栏");
    setText(ID_NOTIFY, L"低额度提醒：" + alertLabel());
    setText(ID_BAR, settings.bar.visible ? L"隐藏桌面悬浮栏  Ctrl+M" : L"显示桌面悬浮栏  Ctrl+M");
    setText(ID_BAR_SETTING, settings.bar.visible ? L"桌面悬浮栏：开" : L"桌面悬浮栏：关");
    setText(ID_BAR_MODE, L"悬浮栏内容：" + barModeLabel());
    setText(ID_AUTOSTART, autostart() ? L"开机启动：开" : L"开机启动：关");
    setText(ID_REFRESH, busy ? L"正在刷新…" : L"刷新   F5");
    setText(ID_APPEARANCE, effectiveDark() ? L"浅色模式" : L"深色模式");
}
bool iconControl(int id) {
    return id == ID_BAR || id == ID_REFRESH || id == ID_COPY || id == ID_MORE || id == ID_APPEARANCE || id == ID_HOME ||
           id == ID_RESET_HOME || id == ID_PREV || id == ID_NEXT ||
           (id >= ID_MINIMIZE && id <= ID_CLOSE);
}
std::wstring controlTip(int id) {
    wchar_t label[256]{};
    auto it = controls.find(id);
    if (it != controls.end())
        GetWindowTextW(it->second, label, 256);
    std::wstring result = label;
    if (id == ID_OVERVIEW)
        result += L" · Ctrl+1";
    if (id == ID_AGY)
        result += L" · Ctrl+2";
    if (id == ID_SETTINGS)
        result += L" · Ctrl+3";
    if (id == ID_COPY)
        result += L" · Ctrl+C";
    if (id == ID_TRAY_ICONS)
        result += L"\n同时控制 Codex 和 AGY 的托盘图标，不影响桌面悬浮栏。";
    return result;
}
float themeSegmentLeft(float width) {
    return width - 14 - 90;
}
LRESULT CALLBACK buttonProc(HWND h, UINT message, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    const int id = GetDlgCtrlID(h);
    if (message == WM_MOUSEMOVE && hoveredControl != id) {
        const int previous = hoveredControl;
        hoveredControl = id;
        TRACKMOUSEEVENT track{sizeof track, TME_LEAVE, h, 0};
        TrackMouseEvent(&track);
        InvalidateRect(h, nullptr, FALSE);
        if (previous && controls.count(previous))
            InvalidateRect(controls[previous], nullptr, FALSE);
    }
    if (message == WM_MOUSELEAVE) {
        if (hoveredControl == id)
            hoveredControl = 0;
        InvalidateRect(h, nullptr, FALSE);
    }
    if (message == WM_LBUTTONDOWN && id == ID_THEME) {
        RECT client{};
        GetClientRect(h, &client);
        const float x = GET_X_LPARAM(lp) / dpiScale, left = themeSegmentLeft(client.right / dpiScale);
        themePick = x >= left ? std::clamp(static_cast<int>((x - left) / 30), 0, 2) : -1;
    }
    if (message == WM_SETCURSOR && IsWindowEnabled(h)) {
        SetCursor(LoadCursorW(nullptr, IDC_HAND));
        return TRUE;
    }
    if (message == WM_NCDESTROY)
        RemoveWindowSubclass(h, buttonProc, 1);
    return DefSubclassProc(h, message, wp, lp);
}
void updateTooltipFont() {
    if (!tooltip)
        return;
    HFONT next =
        CreateFontW(-px(TypeSize::body), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                    OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, uiFont.c_str());
    if (next) {
        SendMessageW(tooltip, WM_SETFONT, reinterpret_cast<WPARAM>(next), TRUE);
        if (tooltipFont)
            DeleteObject(tooltipFont);
        tooltipFont = next;
    }
    SendMessageW(tooltip, TTM_SETMAXTIPWIDTH, 0, px(340));
}
void initTooltips() {
    INITCOMMONCONTROLSEX init{sizeof init, ICC_WIN95_CLASSES};
    InitCommonControlsEx(&init);
    tooltip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
                              WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, CW_USEDEFAULT, CW_USEDEFAULT,
                              CW_USEDEFAULT, CW_USEDEFAULT, window, nullptr, instance, nullptr);
    if (!tooltip)
        return;
    updateTooltipFont();
    SendMessageW(tooltip, TTM_SETDELAYTIME, TTDT_INITIAL, 500);
    SendMessageW(tooltip, TTM_SETDELAYTIME, TTDT_AUTOPOP, 6000);
    for (auto [id, button] : controls) {
        TOOLINFOW tool{};
        tool.cbSize = sizeof tool;
        tool.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
        tool.hwnd = window;
        tool.uId = reinterpret_cast<UINT_PTR>(button);
        tool.lpszText = LPSTR_TEXTCALLBACKW;
        SendMessageW(tooltip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
        SetWindowSubclass(button, buttonProc, 1, 0);
    }
}
void layout() {
    if (!window || controls.empty())
        return;
    auto [w, h] = sizeDip();
    if (tab == TAB_CODEX && codexView >= 2)
        activityPage = std::clamp(activityPage, 0, pageCount() - 1);
    scrollY = std::clamp(scrollY, 0, maxScroll());
    HDWP positions = BeginDeferWindowPos(static_cast<int>(controls.size()));
    auto move = [&](int id, float x, float y, float width, float height, bool visible = true) {
        auto ctl = controls.at(id);
        RECT before{};
        GetWindowRect(ctl, &before);
        MapWindowPoints(nullptr, window, reinterpret_cast<POINT *>(&before), 2);
        const int nx = px(x), ny = px(y), nw = px(width), nh = px(height);
        const bool moved = before.left != nx || before.top != ny || before.right - before.left != nw ||
                           before.bottom - before.top != nh;
        const bool shown = (GetWindowLongPtrW(ctl, GWL_STYLE) & WS_VISIBLE) != 0;
        if (!moved && shown == visible)
            return;
        UINT flags = SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOCOPYBITS;
        if (shown != visible)
            flags |= visible ? SWP_SHOWWINDOW : SWP_HIDEWINDOW;
        if (!moved)
            flags |= SWP_NOMOVE | SWP_NOSIZE;
        if (positions)
            positions = DeferWindowPos(positions, ctl, nullptr, nx, ny, nw, nh, flags);
        else
            SetWindowPos(ctl, nullptr, nx, ny, nw, nh, flags);
    };
    move(ID_CLOSE, w - CAPTION_BUTTON, 0, CAPTION_BUTTON, TITLE_HEIGHT);
    move(ID_MAXIMIZE, w - 2 * CAPTION_BUTTON, 0, CAPTION_BUTTON, TITLE_HEIGHT);
    move(ID_MINIMIZE, w - 3 * CAPTION_BUTTON, 0, CAPTION_BUTTON, TITLE_HEIGHT);
    float actionX = w - 3 * CAPTION_BUTTON - 6 - ACTION;
    for (int id : {ID_MORE, ID_REFRESH, ID_COPY, ID_APPEARANCE}) {
        move(id, actionX, (TITLE_HEIGHT - ACTION) / 2.f, ACTION, ACTION);
        actionX -= ACTION + 2;
    }
    for (int i = 0; i < 3; ++i)
        move(NAV_IDS[i], PAD + static_cast<float>(i) * NAV_WIDTH, NAV_TOP, NAV_WIDTH, NAV_HEIGHT);
    move(ID_BAR, w - PAD - BAR_BUTTON, NAV_TOP + 3, BAR_BUTTON, 30);
    auto inView = [&](float y, float height) { return y >= BODY_TOP && y + height <= h; };
    const float subY = static_cast<float>(SUB_TOP - scrollY);
    for (int i = 0; i < 4; ++i)
        move(CODEX_SUB_IDS[i], PAD + static_cast<float>(i * SUB_WIDTH), subY, SUB_WIDTH, SUB_HEIGHT,
             tab == TAB_CODEX && inView(subY, SUB_HEIGHT));
    for (int row = 0; row < SETTING_COUNT; ++row) {
        const float y = static_cast<float>(SETTING_TOP + row * SETTING_ROW - scrollY);
        move(PREFERENCES[row], PAD, y, w - 2 * PAD, SETTING_ROW, tab == TAB_SETTINGS && inView(y, SETTING_ROW));
    }
    const float folderY = static_cast<float>(DIR_TOP - scrollY) + (DIR_HEIGHT - ACTION) / 2.f;
    const bool folderVisible = tab == TAB_SETTINGS && inView(folderY, ACTION);
    move(ID_RESET_HOME, w - PAD - 10 - ACTION, folderY, ACTION, ACTION, folderVisible);
    move(ID_HOME, w - PAD - 10 - 2 * ACTION - 4, folderY, ACTION, ACTION, folderVisible);
    const bool paging = tab == TAB_CODEX && codexView >= 2 && pageCount() > 1;
    move(ID_PREV, w / 2 - 44 - ACTION, h - BOTTOM_PAD - ACTION, ACTION, ACTION, paging);
    move(ID_NEXT, w / 2 + 44, h - BOTTOM_PAD - ACTION, ACTION, ACTION, paging);
    EnableWindow(controls[ID_PREV], activityPage > 0);
    EnableWindow(controls[ID_NEXT], activityPage + 1 < pageCount());
    if (positions)
        EndDeferWindowPos(positions);
}
void invalidateBody() {
    auto [w, h] = sizeDip();
    RECT r{0, px(BODY_TOP), px(w), px(h)};
    if (r.bottom > r.top)
        InvalidateRect(window, &r, FALSE);
}
void invalidateScrollbar() {
    auto [w, h] = sizeDip();
    RECT r{px(w - 18), px(BODY_TOP), px(w), px(h)};
    InvalidateRect(window, &r, FALSE);
}
void scrollTo(int y) {
    const int next = std::clamp(y, 0, maxScroll());
    if (next == scrollY)
        return;
    scrollY = next;
    layout();
    invalidateBody();
}
void invalidateStatus() {
    auto [w, h] = sizeDip();
    if (tab == TAB_CODEX || tab == TAB_AGY) {
        RECT summary{px(PAD), px(std::max(float(BODY_TOP), float(SUMMARY_TOP - scrollY))), px(w - PAD),
                     px(std::min(h, float(SUMMARY_TOP + SUMMARY_HEIGHT - scrollY)))};
        if (summary.bottom > summary.top)
            InvalidateRect(window, &summary, FALSE);
    }
}
BarRow barRow(bool isAgy) {
    BarRow data;
    data.agy = isAgy;
    data.busy = data.agy ? agy.busy : busy;
    Quota preview;
    const auto &q = data.agy ? displayedAgyQuota(preview) : snap.quota;
    const auto badge = data.agy ? agyBadge(q) : codexBadge();
    data.status = badge.label;
    data.statusTone = badge.tone;
    if (data.agy && !demo && (!settings.online || agy.exe.empty()))
        return data;
    if (auto primary = primaryQuota(q)) {
        data.primary = *primary;
        if (const auto *weekly = lowestRemaining(q, WEEK_WINDOW_SECONDS); weekly && weekly != primary)
            data.weekly = *weekly;
    }
    if (!demo && ((data.agy && !agy.error.empty() && q.usable()) ||
                  (!data.agy && (snap.cached || q.source == "local")))) {
        data.status = !data.agy && q.source == "local" ? L"本地快照" : L"上次采样";
        data.statusTone = colors.warning;
    } else if (!demo && data.busy && !data.primary.valid()) {
        data.status = L"刷新中";
        data.statusTone = colors.accent;
    } else if (!demo && settings.bar.compact &&
               ((data.primary.reset && data.primary.reset <= std::time(nullptr)) ||
                (data.weekly.reset && data.weekly.reset <= std::time(nullptr)))) {
        data.status = L"待刷新";
        data.statusTone = colors.warning;
    } else if (!demo && data.primary.valid() && !q.limitReached)
        data.status.clear();
    return data;
}
BarData currentBarData() {
    const auto mode = settings.bar.mode;
    BarData data{barRow(mode == BarMode::Agy), std::nullopt};
    if (mode == BarMode::Both) {
        data.second = barRow(true);
        // Keep weekly-only results in the weekly column when the other service has a short window.
        if (data.first.primary.seconds != data.second->primary.seconds) {
            for (auto row : {&data.first, &*data.second}) {
                if (row->primary.seconds == WEEK_WINDOW_SECONDS)
                    std::swap(row->primary, row->weekly);
            }
        }
    }
    return data;
}
bool canHideDashboard() {
    // Use actual registration state: Explorer can be unavailable during sign-in.
    return settings.bar.visible || codexTray.added || agyTray.added;
}
void keepDashboardReachable() {
    if (!closing && !canHideDashboard() && !IsWindowVisible(window))
        ShowWindow(window, SW_SHOWMINNOACTIVE);
}
void updateBar() {
    if (closing)
        return;
    if (!floatingBar.update(window, settings.bar.visible ? currentBarData() : BarData{})) {
        settings.bar.visible = false;
        floatingBar.destroy();
        keepDashboardReachable();
        updateControlText();
        invalidateAll();
        MessageBoxW(window, L"暂时无法显示悬浮栏，请稍后重试。", L"Codex Pulse", MB_ICONWARNING);
    }
}
void updateCountdowns(time_t now) {
    const time_t minute = now / 60;
    if (countdownMinute == minute)
        return;
    countdownMinute = minute;
    if (settings.bar.visible)
        updateBar();
    const bool showingQuota = (tab == TAB_CODEX && codexView == 0) || tab == TAB_AGY;
    if (!showingQuota || !IsWindowVisible(window) || IsIconic(window))
        return;
    auto [w, h] = sizeDip();
    Quota preview;
    const Quota &quota = tab == TAB_CODEX ? snap.quota : displayedAgyQuota(preview);
    for (size_t i = 0; i < quota.windows.size(); ++i) {
        if (!quota.windows[i].reset)
            continue;
        const auto bounds = quotaBounds(i, w, QUOTA_TOP, quota.windows.size());
        const float top = bounds.Y + resetOffset(bounds) - scrollY;
        RECT r{px(bounds.X), px(std::max(static_cast<float>(BODY_TOP), top)), px(bounds.GetRight()),
               px(std::min(h, top + 23))};
        if (r.bottom > r.top)
            InvalidateRect(window, &r, FALSE);
    }
}
void paint() {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(window, &ps);
    RECT cr{};
    GetClientRect(window, &cr);
    Canvas canvas(dc, std::max(1L, cr.right), std::max(1L, cr.bottom));
    if (cr.right <= 0 || cr.bottom <= 0 || !canvas.ok()) {
        EndPaint(window, &ps);
        return;
    }
    bool changed = false;
    {
        Bitmap image(cr.right, cr.bottom, cr.right * 4, PixelFormat32bppPARGB, static_cast<BYTE *>(canvas.bits));
        Graphics g(&image);
        prepare(g);
        auto [w, h] = sizeDip();
        drawSurfaces(g, w, h);
        drawHeader(g, w);
        const int end = static_cast<int>(std::ceil(drawPage(g, w, h, Pass::Ink)));
        changed = end != contentHeight;
        contentHeight = end;
        drawScrollbar(g);
    }
    GdiFlush();
    BitBlt(dc, ps.rcPaint.left, ps.rcPaint.top, ps.rcPaint.right - ps.rcPaint.left,
           ps.rcPaint.bottom - ps.rcPaint.top, canvas.dc, ps.rcPaint.left, ps.rcPaint.top, SRCCOPY);
    EndPaint(window, &ps);
    if (changed)
        PostMessageW(window, MSG_LAYOUT, 0, 0);
}
void toggleSwitch(Graphics &g, float x, float y, bool on) {
    RectF track(x, y, 40, 24);
    rounded(g, track, 12, on ? colors.accent : colors.switchOff);
    const float knob = on ? x + 18 : x + 2;
    rounded(g, RectF(knob - .5f, y + 2.5f, 21, 21), 10.5f, Color(colors.dark ? 80 : 36, 0, 0, 0));
    rounded(g, RectF(knob, y + 2, 20, 20), 10, Color(255, 255, 255));
}
Glyph buttonGlyph(int id) {
    switch (id) {
    case ID_MINIMIZE:
        return Glyph::Minimize;
    case ID_MAXIMIZE:
        return IsZoomed(window) ? Glyph::Restore : Glyph::Maximize;
    case ID_CLOSE:
        return Glyph::Close;
    case ID_REFRESH:
        return Glyph::Refresh;
    case ID_COPY:
        return copied ? Glyph::Check : Glyph::Copy;
    case ID_MORE:
        return Glyph::More;
    case ID_APPEARANCE:
        return effectiveDark() ? Glyph::Sun : Glyph::Moon;
    case ID_THEME:
        return settings.theme == 0 ? Glyph::Auto : settings.theme == 1 ? Glyph::Sun : Glyph::Moon;
    case ID_INTERVAL:
        return Glyph::Clock;
    case ID_ONLINE:
        return Glyph::Cloud;
    case ID_TRAY_ICONS:
        return Glyph::TrayIcons;
    case ID_TRAY:
        return Glyph::Tray;
    case ID_NOTIFY:
        return Glyph::Bell;
    case ID_BAR:
    case ID_BAR_SETTING:
        return Glyph::Floating;
    case ID_BAR_MODE:
        return Glyph::Grid;
    case ID_AUTOSTART:
        return Glyph::Power;
    case ID_HOME:
        return Glyph::Folder;
    case ID_RESET_HOME:
        return Glyph::Reset;
    case ID_PREV:
        return Glyph::Left;
    case ID_NEXT:
        return Glyph::Right;
    default:
        return Glyph::Info;
    }
}
void drawSettingRow(Graphics &g, int id, float w, float h, bool hovered, bool pressed) {
    if (pressed || hovered)
        rounded(g, RectF(4, 3, w - 8, h - 6), 10, pressed ? colors.pressed : colors.hover);
    RectF badge(14, (h - 28) / 2, 28, 28);
    rounded(g, badge, 8, alpha(colors.accent, colors.dark ? 44 : 24));
    drawGlyph(g, buttonGlyph(id), badge.X + 6, badge.Y + 6, 16, colors.accent);
    const wchar_t *label = id == ID_THEME      ? L"外观"
                           : id == ID_INTERVAL ? L"刷新频率"
                           : id == ID_ONLINE   ? L"在线额度"
                           : id == ID_TRAY_ICONS ? L"显示托盘图标"
                           : id == ID_TRAY     ? minimizeLabel()
                           : id == ID_NOTIFY   ? L"低额度提醒"
                           : id == ID_BAR_SETTING ? L"桌面悬浮栏"
                           : id == ID_BAR_MODE    ? L"悬浮栏内容"
                                               : L"开机启动";
    text(g, label, 54, 0, w - 54 - 150, h, TypeSize::body, colors.text);
    if (id == ID_THEME) {
        RectF seg(themeSegmentLeft(w), (h - 26) / 2, 90, 26);
        rounded(g, seg, 8, colors.track);
        const Glyph glyphs[] = {Glyph::Auto, Glyph::Sun, Glyph::Moon};
        for (int i = 0; i < 3; ++i) {
            RectF cell(seg.X + static_cast<float>(i) * 30, seg.Y, 30, 26);
            const bool active = settings.theme == i;
            if (active)
                glassPanel(g, RectF(cell.X + 2, cell.Y + 2, cell.Width - 4, cell.Height - 4), 6, colors.thumb,
                           !colors.dark);
            drawGlyph(g, glyphs[i], cell.X + 8, cell.Y + 6, 14, active ? colors.text : colors.secondary);
        }
    } else if (id == ID_TRAY && !hasBackgroundTarget()) {
        text(g, L"保留在任务栏", w - 154, 0, 140, h, TypeSize::body, colors.tertiary, Weight::Regular,
             StringAlignmentFar);
    } else if (id == ID_INTERVAL || id == ID_NOTIFY || id == ID_BAR_MODE) {
        const auto value = id == ID_NOTIFY ? alertLabel() : id == ID_BAR_MODE ? barModeLabel()
                                        : std::to_wstring(settings.interval / 60) + L" 分钟";
        text(g, value, w - 34 - 115, 0, 115, h, TypeSize::body, colors.secondary, Weight::Regular,
             StringAlignmentFar);
        drawGlyph(g, id == ID_INTERVAL ? Glyph::Right : Glyph::Down, w - 28, (h - 14) / 2, 14, colors.tertiary);
    } else {
        const bool on = id == ID_ONLINE ? settings.online : id == ID_TRAY ? settings.tray
                        : id == ID_TRAY_ICONS ? settings.showTrayIcons
                        : id == ID_BAR_SETTING ? settings.bar.visible : autostart();
        toggleSwitch(g, w - 14 - 40, (h - 24) / 2, on);
    }
}
void drawButton(const DRAWITEMSTRUCT *d) {
    const int pixelWidth = d->rcItem.right - d->rcItem.left, pixelHeight = d->rcItem.bottom - d->rcItem.top;
    if (pixelWidth <= 0 || pixelHeight <= 0)
        return;
    Canvas canvas(d->hDC, pixelWidth, pixelHeight);
    if (!canvas.ok())
        return;
    const int id = static_cast<int>(d->CtlID);
    const bool pressed = (d->itemState & ODS_SELECTED) != 0, disabled = (d->itemState & ODS_DISABLED) != 0;
    const bool focusVisible = (d->itemState & ODS_FOCUS) && !(d->itemState & ODS_NOFOCUSRECT);
    const bool hovered = hoveredControl == id && !disabled;
    {
        Bitmap image(pixelWidth, pixelHeight, pixelWidth * 4, PixelFormat32bppPARGB, static_cast<BYTE *>(canvas.bits));
        Graphics g(&image);
        prepare(g);
        RECT position{};
        GetWindowRect(d->hwndItem, &position);
        MapWindowPoints(nullptr, window, reinterpret_cast<POINT *>(&position), 2);
        {
            auto [W, H] = sizeDip();
            auto state = g.Save();
            g.TranslateTransform(-position.left / dpiScale, -position.top / dpiScale);
            drawSurfaces(g, W, H);
            g.Restore(state);
        }
        const float w = pixelWidth / dpiScale, h = pixelHeight / dpiScale;
        const int nav = navIndex(id);
        const int sub = codexSubIndex(id);
        const bool settingRow = std::find(std::begin(PREFERENCES), std::end(PREFERENCES), id) != std::end(PREFERENCES);
        if (nav >= 0) {
            static const wchar_t *labels[] = {L"Codex", L"AGY", L"设置"};
            static const Glyph icons[] = {Glyph::Terminal, Glyph::Sparkle, Glyph::Sliders};
            const bool active = nav == tab;
            const auto tone = active ? colors.accent : hovered ? colors.text : colors.secondary;
            if (hovered || pressed)
                rounded(g, RectF(1, 2, w - 2, h - 7), 9, pressed ? colors.pressed : colors.hover);
            if (active)
                rounded(g, RectF(6, h - 3, w - 12, 3), 1.5f, colors.accent);
            const auto weight = active ? Weight::Semibold : Weight::Regular;
            const float dx = (w - 24 - measure(g, labels[nav], TypeSize::navigation, weight)) / 2;
            drawGlyph(g, icons[nav], dx, (h - 20) / 2, 18, tone);
            text(g, labels[nav], dx + 24, 0, w - dx - 24, h - 2, TypeSize::navigation, tone, weight);
        } else if (id == ID_BAR) {
            const bool on = settings.bar.visible;
            const auto tone = on ? Color(255, 255, 255) : colors.accent;
            const auto fill = on ? Color(43, 99, 231) : alpha(colors.accent, colors.dark ? 36 : 23);
            RectF button(0, 0, w, h);
            rounded(g, button, 10, fill);
            if (hovered || pressed)
                rounded(g, button, 10, alpha(tone, pressed ? 50 : 26));
            drawGlyph(g, Glyph::Floating, 12, (h - 17) / 2, 17, tone);
            text(g, L"悬浮栏", 30, 0, w - 38, h, TypeSize::label, tone, Weight::Semibold, StringAlignmentCenter);
        } else if (sub >= 0) {
            const bool active = sub == codexView;
            RectF thumb(3, 3, w - 6, h - 6);
            if (active)
                glassPanel(g, thumb, 8, colors.thumb, !colors.dark);
            else if (hovered || pressed)
                rounded(g, thumb, 8, pressed ? colors.pressed : colors.hover);
            static const wchar_t *labels[] = {L"额度", L"趋势", L"模型", L"会话"};
            text(g, labels[sub], 0, 0, w, h, TypeSize::label,
                 active ? colors.accent : hovered ? colors.text : colors.secondary,
                 active ? Weight::Semibold : Weight::Regular, StringAlignmentCenter);
        } else if (settingRow) {
            drawSettingRow(g, id, w, h, hovered, pressed);
        } else if (id >= ID_MINIMIZE && id <= ID_CLOSE) {
            const bool close = id == ID_CLOSE;
            if (hovered || pressed) {
                SolidBrush fill(close ? Color(pressed ? 200 : 245, 232, 17, 35) : pressed ? colors.pressed
                                                                                          : colors.hover);
                g.FillRectangle(&fill, -1.f, -1.f, w + 2, h + 2);
            }
            drawGlyph(g, buttonGlyph(id), (w - 12) / 2, (h - 12) / 2, 12,
                      close && (hovered || pressed) ? Color(255, 255, 255) : colors.text);
        } else {
            if (pressed || hovered)
                rounded(g, RectF(0, 0, w, h), 8, pressed ? colors.pressed : colors.hover);
            Color tone = disabled || (id == ID_REFRESH && busy) ? colors.tertiary
                         : hovered                              ? colors.text
                                                                : colors.secondary;
            if (id == ID_COPY && copied)
                tone = colors.success;
            drawGlyph(g, buttonGlyph(id), (w - 16) / 2, (h - 16) / 2, 16, tone);
        }
        if (focusVisible) {
            GraphicsPath ring;
            roundedPath(ring, RectF(1, 1, w - 2, h - 2), settingRow ? 10.f : 7.f);
            Pen pen(colors.accent, 1.5f);
            g.DrawPath(&pen, &ring);
        }
    }
    GdiFlush();
    BitBlt(d->hDC, d->rcItem.left, d->rcItem.top, pixelWidth, pixelHeight, canvas.dc, 0, 0, SRCCOPY);
}
void showWindow() {
    ShowWindow(window, SW_RESTORE);
    SetForegroundWindow(window);
    invalidateAll();
}
void updateWindowIcons() {
    const UINT dpi = static_cast<UINT>(std::lround(dpiScale * 96));
    auto load = [&](int metric) {
        int pixels = GetSystemMetricsForDpi(metric, dpi);
        return reinterpret_cast<HICON>(
            LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON, pixels, pixels, LR_DEFAULTCOLOR));
    };
    HICON small = load(SM_CXSMICON), large = load(SM_CXICON);
    if (small) {
        SendMessageW(window, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(small));
        if (windowIconSmall)
            DestroyIcon(windowIconSmall);
        windowIconSmall = small;
    }
    if (large) {
        SendMessageW(window, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(large));
        if (windowIconLarge)
            DestroyIcon(windowIconLarge);
        windowIconLarge = large;
    }
}
void removeTrayItem(TrayItem &item) {
    if (item.added) {
        NOTIFYICONDATAW n{};
        n.cbSize = sizeof n;
        n.hWnd = window;
        n.uID = item.id;
        Shell_NotifyIconW(NIM_DELETE, &n);
        item.added = false;
    }
    if (item.icon) {
        DestroyIcon(item.icon);
        item.icon = nullptr;
    }
}
void updateTrayItem(TrayItem &item, int iconSize, bool lightTaskbar, const Quota &quota) {
    const bool isAgy = item.id == AGY_TRAY_ID;
    const Window *limiting = primaryQuota(quota);
    double usage = limiting ? limiting->used : -1;
    std::wstring tip = usage < 0 ? L"剩余额度：暂无数据" : L"剩余额度：" + percent(100 - usage, 1);
    tip += L"\n下次重置：" + (limiting && limiting->reset ? timestamp(limiting->reset) : L"未提供");
    if (isAgy) {
        tip = L"AGY · " + tip;
        if (!settings.online || !agy.error.empty()) {
            usage = -1;
            tip = L"AGY · " + agyStatus();
            if (settings.online && limiting)
                tip += L"\n上次剩余：" + percent(100 - limiting->used, 1) +
                       (limiting->reset ? L" · 重置：" + timestamp(limiting->reset) : L"");
        }
    }
    tip.resize(std::min<size_t>(tip.size(), 127));
    const bool iconChanged = !item.icon || iconSize != item.size || usage != item.usage ||
                             lightTaskbar != item.light;
    HICON next = item.icon;
    if (iconChanged)
        next = isAgy ? createAgyTrayIcon(iconSize, usage, lightTaskbar)
                     : createTrayIcon(iconSize, usage, lightTaskbar);
    if (!next)
        return;
    NOTIFYICONDATAW n{};
    n.cbSize = sizeof n;
    n.hWnd = window;
    n.uID = item.id;
    n.uCallbackMessage = MSG_TRAY;
    n.hIcon = next;
    wcsncpy_s(n.szTip, tip.c_str(), _TRUNCATE);
    constexpr UINT allFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    bool added = !item.added;
    if (added)
        n.uFlags = allFlags;
    else
        n.uFlags = (iconChanged ? NIF_ICON : 0) | (tip != item.tooltip ? NIF_TIP | NIF_SHOWTIP : 0);
    if (n.uFlags) {
        item.added = Shell_NotifyIconW(added ? NIM_ADD : NIM_MODIFY, &n) != FALSE;
        if (!item.added && !added) {
            n.uFlags = allFlags;
            item.added = Shell_NotifyIconW(NIM_ADD, &n) != FALSE;
            added = item.added;
        }
    }
    if (item.added) {
        if (added) {
            n.uVersion = NOTIFYICON_VERSION_4;
            Shell_NotifyIconW(NIM_SETVERSION, &n);
        }
        if (iconChanged) {
            if (item.icon)
                DestroyIcon(item.icon);
            item.icon = next;
            item.size = iconSize;
            item.usage = usage;
            item.light = lightTaskbar;
        }
        item.tooltip = std::move(tip);
    } else if (iconChanged)
        DestroyIcon(next);
}
bool codexAvailable() {
    if (demo || snap.activity.files || !snap.identity.empty())
        return true;
    std::error_code error;
    const auto home = settings.home.empty() ? defaultHome() : fs::path(settings.home);
    return fs::is_regular_file(home / L"auth.json", error) ||
           fs::is_directory(home / L"sessions", error) ||
           fs::is_directory(home / L"archived_sessions", error) ||
           !findOnPath(L"codex.exe").empty() || !findOnPath(L"codex.cmd").empty();
}
void refreshTrayIcons() {
    if (!settings.showTrayIcons) {
        removeTrayItem(codexTray);
        removeTrayItem(agyTray);
        return;
    }
    HWND taskbar = FindWindowW(L"Shell_TrayWnd", nullptr);
    const UINT dpi = taskbar ? GetDpiForWindow(taskbar) : GetDpiForSystem();
    const int size = std::clamp(GetSystemMetricsForDpi(SM_CXSMICON, dpi ? dpi : 96), 16, 64);
    const bool light = taskbarUsesLightTheme();
    if (agy.exe.empty() || codexAvailable())
        updateTrayItem(codexTray, size, light, snap.quota);
    else
        removeTrayItem(codexTray);
    if (!agy.exe.empty())
        updateTrayItem(agyTray, size, light, agy.quota);
    else
        removeTrayItem(agyTray);
}
void updateTray() {
    if (closing)
        return;
    const bool hadAccess = canHideDashboard();
    updateBar();
    refreshTrayIcons();
    if (hadAccess)
        keepDashboardReachable();
}
// Shell balloons require a registered icon. When the user has removed both icons, keep
// quota reminders independent of Explorer and combine simultaneous alerts in one tip.
constexpr UINT_PTR QUOTA_TIP_TIMER = 3;
HWND quotaTip = nullptr;
std::wstring quotaTipText;
void dismissQuotaTip() {
    KillTimer(window, QUOTA_TIP_TIMER);
    if (quotaTip)
        DestroyWindow(quotaTip);
    quotaTip = nullptr;
    quotaTipText.clear();
}
void showQuotaTip(const wchar_t *title, const std::wstring &body) {
    if (!quotaTip)
        quotaTip = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, TOOLTIPS_CLASSW,
                                   nullptr, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX | TTS_CLOSE,
                                   0, 0, 0, 0, nullptr, nullptr, instance, nullptr);
    if (!quotaTip)
        return;
    TOOLINFOW tool{};
    tool.cbSize = sizeof tool;
    tool.hwnd = window;
    tool.uFlags = TTF_TRACK | TTF_ABSOLUTE;
    tool.uId = 1;
    const bool append = !quotaTipText.empty();
    if (append)
        quotaTipText += L"\n";
    quotaTipText += std::wstring(title) + L" · " + body;
    tool.lpszText = quotaTipText.data();
    SendMessageW(quotaTip, TTM_SETMAXTIPWIDTH, 0, px(340));
    SendMessageW(quotaTip, TTM_SETTITLEW, TTI_WARNING, reinterpret_cast<LPARAM>(L"Codex Pulse"));
    SendMessageW(quotaTip, append ? TTM_UPDATETIPTEXTW : TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
    RECT anchor{};
    const bool nearBar = floatingBar.visibleBounds(anchor);
    MONITORINFO monitor{};
    monitor.cbSize = sizeof monitor;
    GetMonitorInfoW(nearBar ? MonitorFromRect(&anchor, MONITOR_DEFAULTTONEAREST)
                            : MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor);
    const auto &area = monitor.rcWork;
    const auto size = SendMessageW(quotaTip, TTM_GETBUBBLESIZE, 0, reinterpret_cast<LPARAM>(&tool));
    const LONG w = LOWORD(size), h = HIWORD(size);
    POINT pos{area.right - w - px(16), area.bottom - h - px(16)};
    if (nearBar)
        pos = {(anchor.left + anchor.right - w) / 2, anchor.bottom + h <= area.bottom
                                                          ? anchor.bottom : anchor.top - h};
    pos = clampBarPosition(pos, {w, h}, area);
    SendMessageW(quotaTip, TTM_TRACKPOSITION, 0, MAKELPARAM(pos.x, pos.y));
    SendMessageW(quotaTip, TTM_TRACKACTIVATE, TRUE, reinterpret_cast<LPARAM>(&tool));
    SetTimer(window, QUOTA_TIP_TIMER, 8000, nullptr);
}
void notifyLowQuota(const TrayItem &item, QuotaAlerts &alerts, const Quota &quota, const std::string &account) {
    if (!settings.notify || demo)
        return;
    const auto lows = alerts.collect(quota, account, settings.alertRemaining, std::time(nullptr));
    if (lows.empty())
        return;
    const auto &urgent = *lows.front();
    std::wstring body = windowName(urgent) + L"剩余 " + quotaPercent(100 - urgent.used);
    if (urgent.reset)
        body += L"，" + timestamp(urgent.reset) + L" 重置";
    if (lows.size() > 1)
        body += L"\n另有 " + std::to_wstring(lows.size() - 1) + L" 项额度也已达到提醒阈值";
    const auto title = item.id == AGY_TRAY_ID ? L"AGY 额度提醒" : L"Codex 额度提醒";
    if (!item.added) {
        showQuotaTip(title, body);
        return;
    }
    NOTIFYICONDATAW n{};
    n.cbSize = sizeof n;
    n.hWnd = window;
    n.uID = item.id;
    n.uFlags = NIF_INFO;
    wcsncpy_s(n.szInfoTitle, title, _TRUNCATE);
    wcsncpy_s(n.szInfo, body.c_str(), _TRUNCATE);
    n.dwInfoFlags = NIIF_INFO;
    Shell_NotifyIconW(NIM_MODIFY, &n);
}
void hideWindow() {
    ShowWindow(window, canHideDashboard() ? SW_HIDE : SW_SHOWMINNOACTIVE);
}
void save() {
    if (demo)
        return;
    if (!saveSettings(settings))
        MessageBoxW(window, L"无法保存设置。请检查本地应用数据目录的写入权限。", L"Codex Pulse",
                    MB_ICONWARNING);
}
Snapshot demoSnapshot() {
    Snapshot s;
    s.status = "演示模式：所有数字均为示例";
    s.account = "de***@example.com";
    s.authSource = "演示模式（不读取真实账户）";
    s.refreshed = std::time(nullptr);
    s.home = defaultHome();
    s.online = true;
    s.quota = parseQuota(parse(
        R"({"plan_type":"plus","rate_limit":{"primary_window":{"used_percent":34,"limit_window_seconds":18000},"secondary_window":{"used_percent":62,"limit_window_seconds":604800}},"credits":{"has_credits":true,"balance":"24.50"}})"));
    s.quota.windows[0].reset = s.refreshed + 7320;
    s.quota.windows[1].reset = s.refreshed + 246600;
    s.activity.today = {186400, 142800, 43800, 17600, 230200};
    s.activity.week = {58000000, 35000000, 7120000, 2000000, 65120000};
    s.activity.month = {182970000, 130000000, 20330000, 8000000, 203300000};
    s.activity.sessions = 24;
    s.activity.files = 31;
    std::array<int64_t, 7> values{8450000, 15780000, 6900000, 18150000, 7450000, 8159800, 230200};
    for (int i = 0; i < 7; i++) {
        auto tm = localTime(s.refreshed);
        tm.tm_mday -= 6 - i;
        tm.tm_isdst = -1;
        Tokens t;
        t.total = values[i];
        s.activity.daily[dateKey(std::mktime(&tm))] = t;
    }
    s.activity.models["gpt-5.3-codex"].total = 150000000;
    s.activity.models["gpt-5.2-codex"].total = 53300000;
    for (int i = 0; i < 12; i++) {
        Session x;
        x.id = "019a91f2-13b8-4c10-92f2-abcdef123456";
        x.model = i % 2 ? "gpt-5.2-codex" : "gpt-5.3-codex";
        x.last = s.refreshed - i * 2400;
        x.total.total = 230200 + (i % 6) * 37900;
        s.activity.recent.push_back(x);
    }
    return s;
}
void refreshAgy() {
    if (demo || closing || agy.busy)
        return;
    if (agy.worker.joinable())
        agy.worker.join();
    auto exe = findAgy();
    if (exe != agy.exe) {
        agy.exe = std::move(exe);
        agy.quota = {};
        agy.error.clear();
        invalidateBody();
    }
    agy.nextRefresh = std::time(nullptr) + settings.interval;
    if (agy.exe.empty() || !settings.online) {
        updateTray();
        return;
    }
    agy.cancel = false;
    agy.busy = true;
    agy.worker = std::thread([exe = agy.exe, target = window] {
        try {
            agy.pending = fetchAgyUsage(exe, agy.cancel);
        } catch (...) {
            agy.pending = {{}, L"无法读取 AGY 额度"};
        }
        if (!stopping.load())
            PostMessageW(target, MSG_AGY_READY, 0, 0);
    });
    updateTray();
}
void refresh(bool includeAgy = true) {
    if (includeAgy)
        refreshAgy();
    if (busy || closing) {
        updateBar();
        return;
    }
    if (demo) {
        snap = demoSnapshot();
        agy.quota = demoAgyQuota();
        nextRefresh = std::time(nullptr) + settings.interval;
        updateTray();
        invalidateStatus();
        InvalidateRect(window, nullptr, FALSE);
        return;
    }
    if (worker.joinable())
        worker.join();
    busy = true;
    updateControlText();
    updateBar();
    invalidateStatus();
    auto config = settings;
    auto prior = snap;
    unsigned gen = generation;
    HWND target = window;
    worker = std::thread([config, prior, gen, target] {
        Snapshot out;
        out.home = config.home.empty() ? defaultHome() : fs::path(config.home);
        out.refreshed = std::time(nullptr);
        try {
            static Scanner scanner;
            static fs::path scannedHome;
            if (out.home != scannedHome) {
                scanner.clear();
                scannedHome = out.home;
            }
            out.activity = scanner.scan(out.home);
            Auth auth = readAuth(out.home);
            out.identity = auth.identity;
            out.account = auth.label;
            out.authSource = auth.kind == "chatgpt"   ? auth.location
                             : auth.kind == "api-key" ? "API Key 模式"
                                                      : "未发现支持的凭据";
            if (config.online && auth.kind == "chatgpt" && !stopping.load()) {
                HttpResult result;
                if (prior.activity.partial && prior.online && !prior.cached &&
                    prior.identity == auth.identity &&
                    std::time(nullptr) - prior.quota.observed < config.interval) {
                    result.ok = true;
                    result.quota = prior.quota;
                } else
                    result = fetchUsage(auth);
                out.retry = result.retryAfter;
                if (result.ok) {
                    out.quota = std::move(result.quota);
                    out.online = true;
                    out.status = "额度已同步 · " + utf8(timestamp(out.refreshed, false));
                } else {
                    out.status = result.error;
                    if (prior.identity == auth.identity && !auth.identity.empty() &&
                        prior.quota.source == "online") {
                        out.quota = prior.quota;
                        out.cached = true;
                        out.online = true;
                    }
                }
            } else if (!config.online)
                out.status = "本地模式 · 不发送网络请求";
            else if (auth.kind == "api-key")
                out.status = "API Key 模式 · 仅显示本机 Token，订阅额度不适用";
            else if (auth.kind == "invalid")
                out.status = "auth.json 无法读取或格式有误，请在 Codex 中重新登录";
            else if (auth.kind == "unsupported")
                out.status = "此登录存储暂不支持直接读取 · 可使用本地统计";
            else
                out.status = "未发现登录信息 · 请在 Codex 登录，或到设置选择目录";
            if (out.quota.windows.empty() && out.activity.localQuota.usable()) {
                out.quota = out.activity.localQuota;
                out.cached = true;
            }
            if (out.activity.partial)
                out.status += " · 日志分批扫描中";
            if (out.activity.inaccessible)
                out.status += " · 部分目录或文件不可读";
            if (!auth.token.empty())
                SecureZeroMemory(auth.token.data(), auth.token.size());
        } catch (...) {
            out.status = "本轮读取未完成，请检查目录权限后重试";
            out.cached = true;
        }
        if (stopping.load())
            return;
        {
            std::lock_guard<std::mutex> lock(resultMutex);
            pending = std::move(out);
            pendingGeneration = gen;
        }
        PostMessageW(target, MSG_READY, 0, 0);
    });
}
std::wstring report() {
    std::wostringstream out;
    out << L"Codex Pulse " << APP_VERSION << L"\r\n"
        << (demo ? L"演示数据\r\n" : L"") << sourceLabel() << L"\r\n"
        << L"状态：" << wide(snap.status) << L"\r\n"
        << L"额度采样：" << timestamp(snap.quota.observed) << L"\r\n";
    for (const auto &q : snap.quota.windows)
        out << windowName(q) << L"：已用 " << percent(q.used) << L"，剩余 "
            << percent(q.valid() ? 100 - q.used : -1) << L"，重置 " << timestamp(q.reset) << L"\r\n";
    if (!agy.exe.empty()) {
        out << L"\r\nAGY 额度 · " << agyStatus() << L"\r\n";
        if (settings.online)
            for (const auto &q : agy.quota.windows)
                out << windowName(q) << L"：剩余 " << percent(100 - q.used, 1) << L"，重置 "
                    << timestamp(q.reset) << L"\r\n";
    }
    out << L"\r\n本机 Token（当前目录，按本地日历日）\r\n今日总计：" << count(snap.activity.today.total)
        << L"\r\n输入：" << count(snap.activity.today.input) << L"，其中缓存："
        << count(snap.activity.today.cached) << L"\r\n输出：" << count(snap.activity.today.output)
        << L"，其中推理：" << count(snap.activity.today.reasoning) << L"\r\n近 7 天："
        << count(snap.activity.week.total) << L"\r\n近 30 天：" << count(snap.activity.month.total)
        << L"\r\n会话数：" << snap.activity.sessions << L"\r\n文件数：" << snap.activity.files
        << L"\r\n异常记录：" << snap.activity.malformed << L"\r\n扫描完整性："
        << (snap.activity.partial ? L"分批扫描中" : L"本轮完成") << L"\r\n\r\n模型分布（近 30 天）：\r\n";
    for (auto &[m, t] : snap.activity.models)
        out << wide(m) << L"：" << count(t.total) << L"\r\n";
    out << L"\r\n缓存输入及推理输出已包含在父项内，不重复相加。\r\n本机日志不代表全账户用量，Token "
           L"不等于费用。\r\n";
    return out.str();
}
void copyReport() {
    auto value = report();
    if (!OpenClipboard(window)) {
        MessageBoxW(window, L"剪贴板正被占用，请稍后重试。", L"Codex Pulse", MB_ICONINFORMATION);
        return;
    }
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, (value.size() + 1) * sizeof(wchar_t));
    if (mem) {
        void *ptr = GlobalLock(mem);
        if (ptr) {
            memcpy(ptr, value.c_str(), (value.size() + 1) * sizeof(wchar_t));
            GlobalUnlock(mem);
            EmptyClipboard();
            if (!SetClipboardData(CF_UNICODETEXT, mem))
                GlobalFree(mem);
        } else
            GlobalFree(mem);
    }
    CloseClipboard();
    copied = true;
    setText(ID_COPY, L"已复制");
    InvalidateRect(controls[ID_COPY], nullptr, FALSE);
    SetTimer(window, 2, 1800, nullptr);
}
void chooseHome() {
    IFileOpenDialog *dialog = nullptr;
    if (SUCCEEDED(
            CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
        DWORD options;
        dialog->GetOptions(&options);
        dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
        dialog->SetTitle(L"选择 Codex 数据目录");
        if (SUCCEEDED(dialog->Show(window))) {
            IShellItem *item = nullptr;
            if (SUCCEEDED(dialog->GetResult(&item))) {
                PWSTR path = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                    settings.home = path;
                    CoTaskMemFree(path);
                    ++generation;
                    snap = Snapshot{};
                    save();
                    refresh();
                }
                item->Release();
            }
        }
        dialog->Release();
    }
}
void toggleAutostart() {
    const bool enabled = !autostart();
    const auto result = setAutostartEnabled(enabled);
    if (result == ERROR_SUCCESS) {
        settings.autostart = enabled;
        settings.autostartInitialized = true;
    } else
        MessageBoxW(window, L"无法保存开机启动设置。", L"Codex Pulse", MB_ICONWARNING);
}
void initializeAutostart() {
    if (demo)
        return;
    const bool firstRun = !settings.autostartInitialized;
    const auto result = syncAutostart(settings);
    if (firstRun)
        save();
    updateControlText();
    if (result != ERROR_SUCCESS)
        MessageBoxW(window, L"无法启用开机启动。可在设置中重新开启。", L"Codex Pulse", MB_ICONWARNING);
}
void selectTab(int next) {
    tab = next;
    scrollY = 0;
    contentHeight = 0;
    layout();
    updateControlText();
    invalidateAll();
}
void openAgyOverview() {
    selectTab(TAB_AGY);
    showWindow();
    UpdateWindow(window);
}
void showDetails() {
    auto message = statusLabel() + L"\n\n" + sourceLabel() + L"\n采样：" + timestamp(snap.quota.observed) +
                   L"\n本地日志：" + std::to_wstring(snap.activity.files) + L"\n异常记录：" +
                   std::to_wstring(snap.activity.malformed) + L"\n凭据：" + wide(snap.authSource);
    if (!agy.exe.empty())
        message += L"\n\nAGY：" + agyStatus();
    MessageBoxW(window, message.c_str(), L"连接详情", MB_OK | MB_ICONINFORMATION);
}
void showAbout() {
    const auto message = std::wstring(L"Codex Pulse ") + APP_VERSION +
                         L"\n\nCodex 额度来自 chatgpt.com，AGY 额度来自本机 agy 命令。\n无遥测，不上传会话内容。"
                         L"\n独立工具，与 OpenAI 无隶属关系。";
    MessageBoxW(window, message.c_str(), L"关于", MB_OK | MB_ICONINFORMATION);
}
void applyBarSettings() {
    updateBar();
    keepDashboardReachable();
    save();
    updateControlText();
    invalidateAll();
}
void setBarVisible(bool visible, int provider = -1) {
    settings.bar.visible = visible;
    if (visible && settings.bar.mode != BarMode::Both && (provider == TAB_CODEX || provider == TAB_AGY))
        settings.bar.mode = provider == TAB_AGY ? BarMode::Agy : BarMode::Codex;
    applyBarSettings();
}
void onBarAction(BarAction action) {
    if (closing)
        return;
    auto &bar = settings.bar;
    switch (action) {
    case BarAction::Primary:
    case BarAction::Weekly:
    case BarAction::SecondPrimary:
    case BarAction::SecondWeekly:
        if (bar.mode == BarMode::Agy || secondRow(action)) {
            openAgyOverview();
            return;
        }
        codexView = 0;
        selectTab(TAB_CODEX);
        showWindow();
        return;
    case BarAction::Copy:
        copyReport();
        return;
    case BarAction::Settings:
        selectTab(TAB_SETTINGS);
        showWindow();
        return;
    case BarAction::Refresh:
        if (bar.mode == BarMode::Agy && !demo)
            refreshAgy();
        else
            refresh(bar.mode == BarMode::Both);
        return;
    case BarAction::Pin:
        bar.pinned = !bar.pinned;
        break;
    case BarAction::Compact:
        bar.compact = !bar.compact;
        break;
    case BarAction::Reset:
        bar.position.reset();
        floatingBar.recenter(window);
        break;
    case BarAction::Codex:
    case BarAction::Agy:
    case BarAction::Both:
        bar.mode = action == BarAction::Both ? BarMode::Both
                 : action == BarAction::Agy ? BarMode::Agy : BarMode::Codex;
        break;
    case BarAction::Hide:
        bar.visible = false;
        break;
    case BarAction::Moved:
        save();
        return;
    default:
        return;
    }
    applyBarSettings();
}
void windowMenu() {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, 1, L"打开 Codex 用量网页");
    AppendMenuW(m, MF_STRING, 2, L"连接详情");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, 3, L"关于 Codex Pulse");
    AppendMenuW(m, MF_STRING, 4, L"退出\tCtrl+Q");
    RECT anchor{};
    GetWindowRect(controls[ID_MORE], &anchor);
    const int result = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTALIGN | TPM_TOPALIGN, anchor.right,
                                      anchor.bottom + px(4), 0, window, nullptr);
    DestroyMenu(m);
    switch (result) {
    case 1:
        ShellExecuteW(window, L"open", L"https://chatgpt.com/codex/settings/usage", nullptr, nullptr, SW_SHOWNORMAL);
        break;
    case 2:
        showDetails();
        break;
    case 3:
        showAbout();
        break;
    case 4:
        DestroyWindow(window);
        break;
    }
}
void menu(bool agyMenu) {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, 1, agyMenu ? L"打开 AGY 额度" : L"打开用量窗口");
    AppendMenuW(m, MF_STRING | ((agyMenu ? agy.busy : busy) ? MF_GRAYED : 0), 2, L"立即刷新");
    AppendMenuW(m, MF_STRING, 3, L"复制用量报告");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    if (!agyMenu)
        AppendMenuW(m, MF_STRING, 4, L"打开 Codex 用量网页");
    AppendMenuW(m, MF_STRING | (settings.bar.visible ? MF_CHECKED : 0), 7, L"桌面悬浮栏");
    AppendMenuW(m, MF_STRING, 5, L"设置");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, 6, L"退出 Codex Pulse");
    POINT p;
    GetCursorPos(&p);
    SetForegroundWindow(window);
    int result = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, window, nullptr);
    DestroyMenu(m);
    PostMessageW(window, WM_NULL, 0, 0);
    switch (result) {
    case 1:
        if (agyMenu)
            openAgyOverview();
        else
            showWindow();
        break;
    case 2:
        if (agyMenu)
            refreshAgy();
        else
            refresh();
        break;
    case 3:
        copyReport();
        break;
    case 4:
        ShellExecuteW(window, L"open", L"https://chatgpt.com/codex/settings/usage", nullptr, nullptr,
                      SW_SHOWNORMAL);
        break;
    case 5:
        selectTab(TAB_SETTINGS);
        showWindow();
        break;
    case 6:
        DestroyWindow(window);
        break;
    case 7:
        setBarVisible(!settings.bar.visible, agyMenu ? TAB_AGY : TAB_CODEX);
        break;
    }
}
void chooseBarMode() {
    HMENU menu = CreatePopupMenu();
    if (!menu)
        return;
    appendBarModes(menu, settings.bar.mode);
    RECT r{};
    GetWindowRect(controls[ID_BAR_MODE], &r);
    const auto selected = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTALIGN | TPM_TOPALIGN,
                                         r.right - px(12), r.bottom, 0, window, nullptr);
    DestroyMenu(menu);
    if (selected)
        onBarAction(static_cast<BarAction>(selected));
}
bool chooseAlertLevel() {
    HMENU menu = CreatePopupMenu();
    if (!menu)
        return false;
    for (int level : ALERT_LEVELS) {
        const auto label = L"剩余 " + std::to_wstring(level) + L"% 时提醒";
        const bool selected = settings.notify && settings.alertRemaining == level;
        AppendMenuW(menu, MF_STRING | (selected ? MF_CHECKED : 0), level, label.c_str());
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (!settings.notify ? MF_CHECKED : 0), 1, L"关闭提醒");
    RECT r{};
    GetWindowRect(controls[ID_NOTIFY], &r);
    const int selected = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTALIGN | TPM_TOPALIGN,
                                        r.right - px(12), r.bottom, 0, window, nullptr);
    DestroyMenu(menu);
    if (!selected)
        return false;
    settings.notify = selected != 1;
    if (settings.notify)
        settings.alertRemaining = selected;
    return true;
}
void command(int id) {
    if (id == ID_MINIMIZE || id == ID_MAXIMIZE || id == ID_CLOSE) {
        if (id == ID_CLOSE)
            SendMessageW(window, WM_CLOSE, 0, 0);
        else
            SendMessageW(window, WM_SYSCOMMAND,
                         id == ID_MINIMIZE  ? SC_MINIMIZE
                         : IsZoomed(window) ? SC_RESTORE
                                            : SC_MAXIMIZE,
                         0);
        return;
    }
    if (const int idx = navIndex(id); idx >= 0) {
        selectTab(idx);
        return;
    }
    if (const int sub = codexSubIndex(id); sub >= 0) {
        tab = TAB_CODEX;
        codexView = sub;
        activityPage = 0;
        scrollY = 0;
        contentHeight = 0;
        layout();
        invalidateAll();
        return;
    }
    if (id == ID_PREV || id == ID_NEXT) {
        activityPage = std::clamp(activityPage + (id == ID_NEXT ? 1 : -1), 0, pageCount() - 1);
        layout();
        invalidateAll();
        return;
    }
    switch (id) {
    case ID_REFRESH:
        refresh();
        return;
    case ID_COPY:
        copyReport();
        return;
    case ID_MORE:
        windowMenu();
        return;
    case ID_BAR:
    case ID_BAR_SETTING:
        setBarVisible(!settings.bar.visible, tab);
        return;
    case ID_BAR_MODE:
        chooseBarMode();
        return;
    case ID_APPEARANCE:
        settings.theme = effectiveDark() ? 1 : 2;
        updateColors();
        updateBar();
        break;
    case ID_THEME:
        settings.theme = themePick >= 0 ? themePick : (settings.theme + 1) % 3;
        themePick = -1;
        updateColors();
        updateBar();
        break;
    case ID_INTERVAL: {
        const int choices[] = {60, 120, 300, 900};
        for (int i = 0; i < 4; i++)
            if (settings.interval == choices[i]) {
                settings.interval = choices[(i + 1) % 4];
                break;
            }
        agy.nextRefresh = nextRefresh = std::time(nullptr) + settings.interval;
        break;
    }
    case ID_ONLINE:
        settings.online = !settings.online;
        if (!settings.online)
            agy.cancel = true;
        agy.nextRefresh = 0;
        updateTray();
        ++generation;
        snap = Snapshot{};
        refresh();
        break;
    case ID_TRAY:
        if (hasBackgroundTarget())
            settings.tray = !settings.tray;
        break;
    case ID_TRAY_ICONS:
        settings.showTrayIcons = !settings.showTrayIcons;
        updateTray();
        break;
    case ID_NOTIFY:
        if (!chooseAlertLevel())
            return;
        if (!settings.notify)
            dismissQuotaTip();
        break;
    case ID_HOME:
        chooseHome();
        break;
    case ID_RESET_HOME:
        settings.home.clear();
        ++generation;
        snap = Snapshot{};
        refresh();
        break;
    case ID_AUTOSTART:
        if (demo)
            settings.autostart = !settings.autostart;
        else
            toggleAutostart();
        break;
    }
    save();
    updateControlText();
    layout();
    invalidateAll();
}
LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == taskbarCreated && taskbarCreated) {
        codexTray.added = agyTray.added = false;
        updateTray();
        keepDashboardReachable();
        return 0;
    }
    switch (msg) {
    case WM_NCCALCSIZE:
        if (wp) {
            auto params = reinterpret_cast<NCCALCSIZE_PARAMS *>(lp);
            if (IsZoomed(h)) {
                MONITORINFO monitor{};
                monitor.cbSize = sizeof monitor;
                if (GetMonitorInfoW(MonitorFromRect(&params->rgrc[0], MONITOR_DEFAULTTONEAREST), &monitor))
                    params->rgrc[0] = monitor.rcWork;
            }
        }
        return 0;
    case WM_NCLBUTTONDBLCLK:
        if (wp == HTCAPTION) {
            command(ID_MAXIMIZE);
            return 0;
        }
        break;
    case WM_NCHITTEST: {
        POINT screen{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        RECT bounds{};
        GetWindowRect(h, &bounds);
        const int x = screen.x - bounds.left, y = screen.y - bounds.top;
        const int width = bounds.right - bounds.left, height = bounds.bottom - bounds.top;
        if (!IsZoomed(h)) {
            const UINT dpi = GetDpiForWindow(h);
            const int edge = std::max(px(6), GetSystemMetricsForDpi(SM_CXSIZEFRAME, dpi) +
                                                 GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi));
            bool left = x < edge, right = x >= width - edge;
            bool top = y < edge, bottom = y >= height - edge;
            if (top && left)
                return HTTOPLEFT;
            if (top && right)
                return HTTOPRIGHT;
            if (bottom && left)
                return HTBOTTOMLEFT;
            if (bottom && right)
                return HTBOTTOMRIGHT;
            if (left)
                return HTLEFT;
            if (right)
                return HTRIGHT;
            if (top)
                return HTTOP;
            if (bottom)
                return HTBOTTOM;
        }
        for (auto [id, control] : controls) {
            (void)id;
            RECT area{};
            GetWindowRect(control, &area);
            if (IsWindowVisible(control) && PtInRect(&area, screen))
                return HTCLIENT;
        }
        POINT client = screen;
        ScreenToClient(h, &client);
        return client.y < px(TITLE_HEIGHT) ? HTCAPTION : HTCLIENT;
    }
    case WM_CREATE: {
        window = h;
        taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
        const std::pair<int, const wchar_t *> defs[] = {{ID_OVERVIEW, L"Codex"},
                                                        {ID_AGY, L"AGY"},
                                                        {ID_SETTINGS, L"设置"},
                                                        {ID_BAR, L""},
                                                        {ID_APPEARANCE, L""},
                                                        {ID_COPY, L"复制报告"},
                                                        {ID_REFRESH, L"刷新   F5"},
                                                        {ID_MORE, L"更多"},
                                                        {ID_MINIMIZE, L"最小化"},
                                                        {ID_MAXIMIZE, L"最大化"},
                                                        {ID_CLOSE, L"收起到托盘"},
                                                        {ID_CODEX_QUOTA, L"额度"},
                                                        {ID_STATS, L"趋势"},
                                                        {ID_MODELS, L"模型"},
                                                        {ID_SESSIONS, L"会话"},
                                                        {ID_THEME, L""},
                                                        {ID_BAR_SETTING, L""},
                                                        {ID_BAR_MODE, L""},
                                                        {ID_INTERVAL, L""},
                                                        {ID_ONLINE, L""},
                                                        {ID_NOTIFY, L""},
                                                        {ID_TRAY_ICONS, L""},
                                                        {ID_TRAY, L""},
                                                        {ID_AUTOSTART, L""},
                                                        {ID_HOME, L"选择目录"},
                                                        {ID_RESET_HOME, L"恢复自动检测"},
                                                        {ID_PREV, L"上一页"},
                                                        {ID_NEXT, L"下一页"}};
        for (auto [id, name] : defs)
            controls[id] = CreateWindowExW(
                0, L"BUTTON", name, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 1, 1, h,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance, nullptr);
        initTooltips();
        applyBackdrop();
        updateColors();
        updateControlText();
        SetTimer(h, 1, 1000, nullptr);
        return 0;
    }
    case WM_NOTIFY: {
        auto hdr = reinterpret_cast<NMHDR *>(lp);
        if (hdr && hdr->hwndFrom == tooltip && hdr->code == TTN_GETDISPINFOW) {
            auto info = reinterpret_cast<NMTTDISPINFOW *>(lp);
            const int id = GetDlgCtrlID(reinterpret_cast<HWND>(hdr->idFrom));
            tooltipBuffer = iconControl(id) || id == ID_TRAY_ICONS ? controlTip(id) : std::wstring();
            info->lpszText = tooltipBuffer.data();
            return 0;
        }
        break;
    }
    case WM_PAINT:
        paint();
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_DRAWITEM:
        drawButton(reinterpret_cast<DRAWITEMSTRUCT *>(lp));
        return TRUE;
    case WM_COMMAND:
        command(LOWORD(wp));
        return 0;
    case WM_SIZE:
        setText(ID_MAXIMIZE, IsZoomed(h) ? L"还原" : L"最大化");
        if (controls.count(ID_MAXIMIZE))
            InvalidateRect(controls[ID_MAXIMIZE], nullptr, FALSE);
        if (wp == SIZE_MINIMIZED && settings.tray && canHideDashboard())
            ShowWindow(h, SW_HIDE);
        else {
            layout();
            invalidateAll();
        }
        return 0;
    case WM_GETMINMAXINFO: {
        auto mm = reinterpret_cast<MINMAXINFO *>(lp);
        mm->ptMinTrackSize = {px(MIN_WIDTH), px(MIN_HEIGHT)};
        MONITORINFO monitor{};
        monitor.cbSize = sizeof monitor;
        if (GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &monitor)) {
            mm->ptMaxPosition = {monitor.rcWork.left - monitor.rcMonitor.left,
                                 monitor.rcWork.top - monitor.rcMonitor.top};
            mm->ptMaxSize = {monitor.rcWork.right - monitor.rcWork.left,
                             monitor.rcWork.bottom - monitor.rcWork.top};
        }
        return 0;
    }
    case WM_DPICHANGED: {
        dpiScale = HIWORD(wp) / 96.f;
        auto r = reinterpret_cast<RECT *>(lp);
        SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        updateWindowIcons();
        updateTray();
        updateTooltipFont();
        layout();
        invalidateAll();
        return 0;
    }
    case WM_DISPLAYCHANGE:
        updateTray();
        return 0;
    case WM_DWMCOMPOSITIONCHANGED:
    case WM_SETTINGCHANGE:
    case WM_THEMECHANGED:
        applyBackdrop();
        updateColors();
        updateControlText();
        updateWindowIcons();
        updateTray();
        return 0;
    case WM_MOUSEWHEEL:
        scrollTo(scrollY - GET_WHEEL_DELTA_WPARAM(wp) * 56 / WHEEL_DELTA);
        return 0;
    case WM_VSCROLL: {
        const int page = std::max(40, static_cast<int>(sizeDip().second) - BODY_TOP - 40);
        int pos = scrollY;
        switch (LOWORD(wp)) {
        case SB_LINEUP:
            pos -= 40;
            break;
        case SB_LINEDOWN:
            pos += 40;
            break;
        case SB_PAGEUP:
            pos -= page;
            break;
        case SB_PAGEDOWN:
            pos += page;
            break;
        case SB_TOP:
            pos = 0;
            break;
        case SB_BOTTOM:
            pos = maxScroll();
            break;
        }
        scrollTo(pos);
        return 0;
    }
    case WM_LBUTTONDOWN: {
        const float x = GET_X_LPARAM(lp) / dpiScale, y = GET_Y_LPARAM(lp) / dpiScale;
        RectF thumb;
        if (scrollThumb(thumb) && x >= sizeDip().first - 18 && y >= BODY_TOP) {
            if (y < thumb.Y || y > thumb.GetBottom()) {
                SendMessageW(h, WM_VSCROLL, y < thumb.Y ? SB_PAGEUP : SB_PAGEDOWN, 0);
            } else {
                scrollDrag = true;
                dragOrigin = y;
                dragScroll = scrollY;
                SetCapture(h);
                invalidateScrollbar();
            }
            return 0;
        }
        break;
    }
    case WM_MOUSEMOVE: {
        const float x = GET_X_LPARAM(lp) / dpiScale, y = GET_Y_LPARAM(lp) / dpiScale;
        if (scrollDrag) {
            RectF thumb;
            if (scrollThumb(thumb)) {
                const float travel = sizeDip().second - BODY_TOP - 12 - thumb.Height;
                if (travel > 0)
                    scrollTo(dragScroll + static_cast<int>((y - dragOrigin) * maxScroll() / travel));
            }
            return 0;
        }
        const bool hover = maxScroll() > 0 && x >= sizeDip().first - 18 && y >= BODY_TOP;
        if (hover != scrollHover) {
            scrollHover = hover;
            invalidateScrollbar();
            if (hover) {
                TRACKMOUSEEVENT track{sizeof track, TME_LEAVE, h, 0};
                TrackMouseEvent(&track);
            }
        }
        break;
    }
    case WM_MOUSELEAVE:
        if (scrollHover) {
            scrollHover = false;
            invalidateScrollbar();
        }
        break;
    case WM_LBUTTONUP:
        if (scrollDrag)
            ReleaseCapture();
        break;
    case WM_CAPTURECHANGED:
        if (scrollDrag) {
            scrollDrag = false;
            invalidateScrollbar();
        }
        break;
    case WM_KEYDOWN:
        if (wp == VK_F5)
            refresh();
        if (wp == VK_ESCAPE)
            hideWindow();
        return 0;
    case MSG_TRAY: {
        if (!settings.showTrayIcons)
            return 0;
        UINT event = LOWORD(lp);
        const bool isAgy = HIWORD(lp) == AGY_TRAY_ID || (wp == AGY_TRAY_ID && HIWORD(lp) == 0);
        if (event == WM_LBUTTONDBLCLK || event == NIN_SELECT || event == NIN_KEYSELECT ||
            (isAgy && event == WM_LBUTTONUP)) {
            if (isAgy)
                openAgyOverview();
            else
                showWindow();
        } else if (event == WM_CONTEXTMENU || event == WM_RBUTTONUP)
            menu(isAgy);
        return 0;
    }
    case MSG_AGY_READY: {
        if (agy.worker.joinable())
            agy.worker.join();
        agy.busy = false;
        const bool fresh = !agy.cancel.load() && settings.online && agy.pending.error.empty() &&
                           agy.pending.quota.usable();
        if (!agy.cancel.load() && settings.online) {
            if (agy.pending.quota.usable())
                agy.quota = std::move(agy.pending.quota);
            agy.error = std::move(agy.pending.error);
            const int backoff = agy.error == L"请先在 AGY 中登录" ? 900 : 300;
            agy.nextRefresh = std::time(nullptr) +
                              (agy.error.empty() ? settings.interval : std::max(settings.interval, backoff));
        }
        updateTray();
        if (fresh)
            notifyLowQuota(agyTray, agyAlerts, agy.quota, utf8(agy.exe.wstring()));
        invalidateBody();
        return 0;
    }
    case MSG_READY: {
        busy = false;
        if (worker.joinable())
            worker.join();
        {
            std::lock_guard<std::mutex> lock(resultMutex);
            if (pendingGeneration == generation)
                snap = std::move(pending);
            else {
                refresh();
                return 0;
            }
        }
        failures = (!snap.online || snap.cached) && settings.online ? std::min(failures + 1, 4) : 0;
        int wait = std::max(settings.interval, snap.retry);
        if (failures)
            wait = std::max(wait, std::min(900, settings.interval * (1 << failures)));
        if (snap.activity.partial)
            wait = std::min(wait, 10);
        nextRefresh = std::time(nullptr) + wait;
        updateControlText();
        updateTray();
        layout();
        InvalidateRect(h, nullptr, FALSE);
        if (!snap.cached && snap.online)
            notifyLowQuota(codexTray, codexAlerts, snap.quota, snap.identity);
        return 0;
    }
    case MSG_LAYOUT:
        layout();
        return 0;
    case MSG_SHOW_BAR:
        if (wp && settings.bar.mode != BarMode::Both) {
            settings.bar.mode = BarMode::Both;
            setBarVisible(true);
        } else if (!settings.bar.visible)
            setBarVisible(true);
        floatingBar.bringToFront();
        return 0;
    case WM_TIMER:
        if (wp == QUOTA_TIP_TIMER) {
            dismissQuotaTip();
        } else if (wp == 2) {
            copied = false;
            setText(ID_COPY, L"复制报告");
            InvalidateRect(controls[ID_COPY], nullptr, FALSE);
            KillTimer(h, 2);
        } else {
            const auto now = std::time(nullptr);
            if (!busy && now >= nextRefresh)
                refresh(false);
            if (!agy.busy && now >= agy.nextRefresh)
                refreshAgy();
            updateCountdowns(std::time(nullptr));
        }
        return 0;
    case WM_POWERBROADCAST:
        if (wp == PBT_APMRESUMEAUTOMATIC)
            agy.nextRefresh = nextRefresh = std::time(nullptr) + 2;
        return TRUE;
    case WM_CLOSE:
        hideWindow();
        return 0;
    case WM_ENDSESSION:
        if (wp)
            DestroyWindow(h);
        return 0;
    case WM_QUERYENDSESSION:
        return TRUE;
    case WM_DESTROY: {
        closing = true;
        stopping = true;
        KillTimer(h, 1);
        KillTimer(h, 2);
        dismissQuotaTip();
        floatingBar.destroy();
        agy.cancel = true;
        removeTrayItem(codexTray);
        removeTrayItem(agyTray);
        if (tooltip) {
            DestroyWindow(tooltip);
            tooltip = nullptr;
        }
        if (tooltipFont) {
            DeleteObject(tooltipFont);
            tooltipFont = nullptr;
        }
        PostQuitMessage(0);
        return 0;
    }
    }
    return DefWindowProcW(h, msg, wp, lp);
}
} // namespace
int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    instance = inst;
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool startTray = false, startBar = false, showBoth = false;
    for (int i = 1; i < argc; i++) {
        if (std::wstring(argv[i]) == L"--demo")
            demo = true;
        if (std::wstring(argv[i]) == L"--tray")
            startTray = true;
        if (std::wstring(argv[i]) == L"--widget")
            startBar = true;
        if (std::wstring(argv[i]) == L"--widget=both")
            showBoth = startBar = true;
    }
    LocalFree(argv);
    auto mutexName = demo ? L"Local\\CodexPulse.Demo.1" : L"Local\\CodexPulse.1";
    HANDLE mutex = CreateMutexW(nullptr, FALSE, mutexName);
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(CLASS_NAME, demo ? L"Codex Pulse · 演示" : L"Codex Pulse");
        if (existing && startBar)
            PostMessageW(existing, MSG_SHOW_BAR, showBoth, 0);
        else if (existing && !startTray) {
            ShowWindow(existing, SW_RESTORE);
            SetForegroundWindow(existing);
        }
        CloseHandle(mutex);
        return 0;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    dpiScale = GetDpiForSystem() / 96.f;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    GdiplusStartupInput startup;
    if (GdiplusStartup(&gdip, &startup, nullptr) != Ok)
        return 2;
    chooseFont();
    settings = demo ? Settings{} : loadSettings();
    WNDCLASSEXW cls{};
    cls.cbSize = sizeof cls;
    cls.hInstance = inst;
    cls.lpfnWndProc = proc;
    cls.lpszClassName = CLASS_NAME;
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    cls.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    cls.hIconSm = cls.hIcon;
    cls.style = CS_DBLCLKS;
    if (!RegisterClassExW(&cls))
        return 3;
    RECT desktop{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &desktop, 0);
    int width = px(DEFAULT_WIDTH),
        height = std::min(px(DEFAULT_HEIGHT), static_cast<int>(desktop.bottom - desktop.top - 32));
    window = CreateWindowExW(WS_EX_APPWINDOW, CLASS_NAME, demo ? L"Codex Pulse · 演示" : L"Codex Pulse",
                             WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, desktop.right - width - 24,
                             desktop.bottom - height - 16, width, height, nullptr, nullptr, inst, nullptr);
    if (!window)
        return 4;
    int corner = 2; // Native Windows 11 rounded corners; ignored on Windows 10.
    DwmSetWindowAttribute(window, 33, &corner, sizeof corner);
    SetWindowPos(window, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    updateWindowIcons();
    if (!demo)
        agy.exe = findAgy();
    if (showBoth && settings.bar.mode != BarMode::Both) {
        settings.bar.mode = BarMode::Both;
        settings.bar.visible = true;
        save();
        updateControlText();
    }
    updateTray();
    if (startBar && !settings.bar.visible)
        setBarVisible(true);
    if ((!startTray && !startBar) || (startBar && !settings.bar.visible)) {
        ShowWindow(window, SW_SHOW);
        UpdateWindow(window);
    } else
        keepDashboardReachable();
    layout();
    initializeAutostart();
    refresh();
    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (message.message == WM_KEYDOWN) {
            if (message.wParam == VK_NEXT || message.wParam == VK_PRIOR) {
                SendMessageW(window, WM_VSCROLL, message.wParam == VK_NEXT ? SB_PAGEDOWN : SB_PAGEUP, 0);
                continue;
            }
            if (message.wParam == VK_F5) {
                refresh();
                continue;
            }
            if (message.wParam == VK_ESCAPE) {
                hideWindow();
                continue;
            }
            if (GetKeyState(VK_CONTROL) & 0x8000) {
                if (message.wParam == 'C') {
                    copyReport();
                    continue;
                }
                if (message.wParam >= '1' && message.wParam <= '3') {
                    command(NAV_IDS[message.wParam - '1']);
                    continue;
                }
                if (message.wParam == 'M') {
                    if (!(message.lParam & (1L << 30)))
                        command(ID_BAR);
                    continue;
                }
                if (message.wParam == 'Q') {
                    DestroyWindow(window);
                    continue;
                }
            }
        }
        if (!IsDialogMessageW(window, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    stopping = true;
    if (worker.joinable())
        worker.join();
    agy.cancel = true;
    if (agy.worker.joinable())
        agy.worker.join();
    if (windowIconSmall)
        DestroyIcon(windowIconSmall);
    if (windowIconLarge)
        DestroyIcon(windowIconLarge);
    GdiplusShutdown(gdip);
    CoUninitialize();
    if (mutex)
        CloseHandle(mutex);
    return 0;
}

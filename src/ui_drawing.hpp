#pragma once
#include "ui_icons.hpp"

namespace pulse::ui {
using namespace Gdiplus;
constexpr float CARD_RADIUS = 18;
struct Palette {
    bool dark = false;
    Color base, text, secondary, tertiary, accent, mint, success, warning, critical;
    Color glass, rim, outline, shadow, track, thumb, hover, pressed, separator, switchOff;
};
inline Palette colors;
namespace TypeSize {
constexpr float caption = 12.f, body = 13.5f, heading = 13.f, title = 15.f, navigation = 14.f;
constexpr float quota = 38.f, metric = 22.f, listValue = 14.f, label = 13.f, avatar = 17.f;
} // namespace TypeSize
inline std::wstring uiFont = L"Segoe UI";
inline std::wstring emphasisFont;
inline std::wstring hanFont;
inline void chooseFont() {
    // Use the system's Latin and Simplified Chinese UI faces where available.
    for (auto name : {L"Segoe UI", L"Microsoft YaHei UI", L"Microsoft YaHei", L"Noto Sans CJK SC",
                      L"Arial", L"DejaVu Sans"}) {
        FontFamily family(name);
        if (family.IsAvailable()) {
            uiFont = name;
            break;
        }
    }
    emphasisFont.clear();
    FontFamily semibold(L"Segoe UI Semibold");
    if (uiFont == L"Segoe UI" && semibold.IsAvailable())
        emphasisFont = L"Segoe UI Semibold";
    FontFamily yahei(L"Microsoft YaHei UI");
    if (yahei.IsAvailable())
        hanFont = L"Microsoft YaHei UI";
}
struct TextFace {
    const wchar_t *family;
    INT style;
    bool chinese = false;
};
inline TextFace textFace(const std::wstring &s, bool emphasis = false) {
    if (!hanFont.empty() &&
        std::any_of(s.begin(), s.end(), [](wchar_t c) { return c >= 0x4e00 && c <= 0x9fff; }))
        return {hanFont.c_str(), emphasis ? FontStyleBold : FontStyleRegular, true};
    return {(emphasis && !emphasisFont.empty() ? emphasisFont : uiFont).c_str(), FontStyleRegular};
}

inline Color alpha(const Color &c, int a) {
    return Color(static_cast<BYTE>(std::clamp(a, 0, 255)), c.GetR(), c.GetG(), c.GetB());
}
inline Color usageTone(double used) {
    return used > 90 ? colors.critical : used > 80 ? colors.warning : colors.text;
}
inline Color quotaTone(const Window &q) {
    if (!q.valid())
        return colors.tertiary;
    if (q.used > 80)
        return usageTone(q.used);
    return q.seconds == WEEK_WINDOW_SECONDS ? colors.mint : colors.accent;
}
inline std::wstring quotaPercent(double value) {
    if (value > 0 && value < .1 - 1e-9)
        return L"<0.1%";
    if (value > 99.9 + 1e-9 && value < 100)
        return L">99.9%";
    return percent(value, std::abs(value - std::round(value)) < .0001 ? 0 : 1);
}

inline void roundedPath(GraphicsPath &p, const RectF &r, float radius) {
    float d = std::min({radius * 2, r.Width, r.Height});
    if (d <= 0) {
        p.AddRectangle(r);
        return;
    }
    p.AddArc(r.X, r.Y, d, d, 180, 90);
    p.AddArc(r.GetRight() - d, r.Y, d, d, 270, 90);
    p.AddArc(r.GetRight() - d, r.GetBottom() - d, d, d, 0, 90);
    p.AddArc(r.X, r.GetBottom() - d, d, d, 90, 90);
    p.CloseFigure();
}
inline void rounded(Graphics &g, RectF r, float radius, Color color) {
    if (r.Width <= 0 || r.Height <= 0 || !color.GetA())
        return;
    SolidBrush brush(color);
    if (radius <= 0) {
        g.FillRectangle(&brush, r);
        return;
    }
    GraphicsPath p;
    roundedPath(p, r, radius);
    g.FillPath(&brush, &p);
}
inline void hairline(Graphics &g, float x1, float y1, float x2, float y2, Color color) {
    // Snap after all DPI/scroll transforms: separators remain one opaque
    // physical pixel rather than a blurry 1.25/1.5-pixel stroke.
    PointF points[]{{x1, y1}, {x2, y2}};
    g.TransformPoints(CoordinateSpaceDevice, CoordinateSpaceWorld, points, 2);
    auto state = g.Save();
    g.ResetTransform();
    g.SetSmoothingMode(SmoothingModeNone);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    const int x = static_cast<int>(std::lround(points[0].X));
    const int y = static_cast<int>(std::lround(points[0].Y));
    const int right = static_cast<int>(std::lround(points[1].X));
    const int bottom = static_cast<int>(std::lround(points[1].Y));
    SolidBrush brush(color);
    g.FillRectangle(&brush, x, y, std::max(1, right - x), std::max(1, bottom - y));
    g.Restore(state);
}
// Neutral translucent frosted panel with clean specular rim and soft elevation.
inline void glassPanel(Graphics &g, const RectF &r, float radius, Color fill, bool shadow = true) {
    if (r.Width <= 0 || r.Height <= 0)
        return;
    GraphicsPath path;
    roundedPath(path, r, radius);
    if (shadow && colors.shadow.GetA()) {
        auto state = g.Save();
        g.SetClip(&path, CombineModeExclude);
        for (int i = 3; i >= 1; --i) {
            const float spread = static_cast<float>(i);
            RectF s(r.X - spread * .4f, r.Y + spread * .45f, r.Width + spread * .8f, r.Height + spread * .7f);
            rounded(g, s, radius + spread * .4f, alpha(colors.shadow, colors.shadow.GetA() * (4 - i) / 7));
        }
        g.Restore(state);
    }
    SolidBrush brush(fill);
    g.FillPath(&brush, &path);
    if (colors.outline.GetA()) {
        GraphicsPath outer;
        roundedPath(outer, RectF(r.X - .5f, r.Y - .5f, r.Width + 1, r.Height + 1), radius + .5f);
        Pen pen(colors.outline, 1.f);
        g.DrawPath(&pen, &outer);
    }
    if (colors.rim.GetA()) {
        GraphicsPath inner;
        roundedPath(inner, RectF(r.X + .5f, r.Y + .5f, r.Width - 1, r.Height - 1), std::max(0.f, radius - .5f));
        Pen rim(colors.rim, 1.f);
        g.DrawPath(&rim, &inner);
    }
}
inline void glassPanel(Graphics &g, const RectF &r, float radius = CARD_RADIUS) {
    glassPanel(g, r, radius, colors.glass);
}
inline void segmentTrack(Graphics &g, const RectF &r, float radius) {
    rounded(g, r, radius, colors.track);
    GraphicsPath inner;
    roundedPath(inner, RectF(r.X + .5f, r.Y + .5f, r.Width - 1, r.Height - 1), radius - .5f);
    Pen pen(alpha(colors.separator, colors.separator.GetA() / 2), 1.f);
    g.DrawPath(&pen, &inner);
}
enum class Weight { Regular, Semibold };
inline void text(Graphics &g, const std::wstring &s, float x, float y, float w, float h, float fontSize, Color c,
                 Weight weight = Weight::Regular, StringAlignment align = StringAlignmentNear, bool wrap = false,
                 StringTrimming trimming = StringTrimmingEllipsisCharacter) {
    if (s.empty() || w <= 0 || h <= 0)
        return;
    const auto face = textFace(s, weight == Weight::Semibold);
    Font f(face.family, fontSize, face.style, UnitPixel);
    StringFormat fmt(StringFormat::GenericTypographic());
    fmt.SetFormatFlags(wrap ? StringFormatFlagsLineLimit : StringFormatFlagsNoWrap);
    fmt.SetAlignment(align);
    fmt.SetLineAlignment(StringAlignmentCenter);
    fmt.SetTrimming(wrap ? StringTrimmingEllipsisWord : trimming);
    SolidBrush b(c);
    // Avoid grayscale grid fitting for dense YaHei glyphs. Use ClearType on opaque surfaces.
    const auto hint = g.GetTextRenderingHint();
    if (face.chinese)
        g.SetTextRenderingHint(colors.base.GetA() == 255 ? TextRenderingHintClearTypeGridFit
                                                        : TextRenderingHintAntiAlias);
    g.DrawString(s.c_str(), -1, &f, RectF(x, y, w, h), &fmt, &b);
    if (face.chinese)
        g.SetTextRenderingHint(hint);
}
inline float measure(Graphics &g, const std::wstring &s, float fontSize, Weight weight = Weight::Regular) {
    if (s.empty())
        return 0;
    const auto face = textFace(s, weight == Weight::Semibold);
    Font f(face.family, fontSize, face.style, UnitPixel);
    StringFormat fmt(StringFormat::GenericTypographic());
    fmt.SetFormatFlags(StringFormatFlagsNoWrap | StringFormatFlagsMeasureTrailingSpaces);
    RectF bounds;
    g.MeasureString(s.c_str(), -1, &f, PointF(0, 0), &fmt, &bounds);
    return bounds.Width;
}
inline void fittedText(Graphics &g, const std::wstring &value, float x, float y, float w, float h, float fontSize,
                       Color c, Weight weight = Weight::Semibold) {
    const float width = measure(g, value, fontSize, weight);
    if (width > w - 2)
        fontSize *= std::max(.5f, (w - 2) / width);
    text(g, value, x, y, w, h, fontSize, c, weight, StringAlignmentNear, false, StringTrimmingNone);
}
inline std::wstring periodLabel(const Window &q) {
    if (q.seconds == WEEK_WINDOW_SECONDS)
        return L"7d";
    if (q.seconds > 0 && q.seconds % 3600 == 0 && q.seconds < 100 * 3600)
        return std::to_wstring(q.seconds / 3600) + L"h";
    return q.valid() ? L"余" : L"—";
}
inline void drawSmallRing(Graphics &g, const Window &q, float cx, float cy) {
    const Color tone = quotaTone(q);
    RectF ring(cx - 15, cy - 15, 30, 30);
    Pen rail(alpha(tone, colors.dark ? 53 : 35), 3.4f);
    g.DrawEllipse(&rail, ring);
    if (q.valid() && q.used < 100) {
        Pen arc(tone, 3.4f);
        arc.SetLineCap(LineCapRound, LineCapRound, DashCapFlat);
        g.DrawArc(&arc, ring, -90.f, static_cast<float>((100 - q.used) * 3.6));
    }
    text(g, periodLabel(q), cx - 13, cy - 10, 26, 20, 11, tone, Weight::Semibold, StringAlignmentCenter);
}

inline void brandMark(Graphics &g, float x, float y, float s) {
    GraphicsPath tile;
    roundedPath(tile, RectF(x, y, s, s), s * .30f);
    LinearGradientBrush wash(PointF(x, y), PointF(x + s, y + s), Color(65, 180, 255), Color(55, 63, 234));
    g.FillPath(&wash, &tile);
    Pen pen(Color(255, 255, 255, 255), s * .095f);
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    pen.SetLineJoin(LineJoinRound);
    PointF line[] = {{x + s * .16f, y + s * .54f}, {x + s * .34f, y + s * .54f}, {x + s * .45f, y + s * .28f},
                     {x + s * .58f, y + s * .74f}, {x + s * .68f, y + s * .46f}, {x + s * .84f, y + s * .46f}};
    g.DrawLines(&pen, line, 6);
}

// A 32-bit premultiplied DIB keeps per-pixel alpha intact for DWM composition.
struct Canvas {
    HDC dc = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ previous = nullptr;
    void *bits = nullptr;
    Canvas(HDC reference, int width, int height) {
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof info.bmiHeader;
        info.bmiHeader.biWidth = width;
        info.bmiHeader.biHeight = -height;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        bitmap = CreateDIBSection(reference, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        dc = CreateCompatibleDC(reference);
        if (bitmap && dc)
            previous = SelectObject(dc, bitmap);
    }
    ~Canvas() {
        if (dc) {
            if (previous)
                SelectObject(dc, previous);
            DeleteDC(dc);
        }
        if (bitmap)
            DeleteObject(bitmap);
    }
    Canvas(const Canvas &) = delete;
    Canvas &operator=(const Canvas &) = delete;
    bool ok() const {
        return dc && bitmap && bits;
    }
};

} // namespace pulse::ui

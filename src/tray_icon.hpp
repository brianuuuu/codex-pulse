#pragma once
#include "platform.hpp"

namespace pulse {
inline bool taskbarUsesLightTheme() {
    // Windows can use different modes for apps and the taskbar. Older Windows
    // versions without this setting have a dark taskbar.
    DWORD value = 0, bytes = sizeof value;
    return RegGetValueW(HKEY_CURRENT_USER,
                        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                        L"SystemUsesLightTheme", RRF_RT_REG_DWORD, nullptr, &value, &bytes) == ERROR_SUCCESS &&
           value != 0;
}

inline Gdiplus::Color trayQuotaColor(double usage, bool lightTaskbar) {
    using Gdiplus::Color;
    // The darker variants remain legible against a light taskbar.
    if (std::isfinite(usage) && usage > 90)
        return lightTaskbar ? Color(196, 43, 28) : Color(255, 69, 58);
    if (std::isfinite(usage) && usage > 80)
        return lightTaskbar ? Color(157, 88, 0) : Color(255, 159, 10);
    return lightTaskbar ? Color(32, 32, 32) : Color(255, 255, 255);
}

// Native-size vertical progress track. Bottom-up fill represents the selected
// quota. Three vertical dots distinguish unknown from empty.
inline void drawTrayIcon(Gdiplus::Graphics &g, int size, double usage, bool lightTaskbar) {
    using namespace Gdiplus;
    g.Clear(Color(0, 0, 0, 0));
    // A native-size tray glyph needs opaque, grid-aligned strokes. Only the
    // fractional progress row uses transparency; the outline never does.
    g.SetSmoothingMode(SmoothingModeNone);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    const float scale = size / 16.f;
    const int stroke = std::max(1, static_cast<int>(std::lround(scale)));
    // Keep the full height for progress resolution, but widen the track to
    // roughly 5:8 so the fill remains legible at native 16/20px tray sizes.
    const int margin = static_cast<int>(std::lround(size * .1875f));
    const int radius = std::max(1, static_cast<int>(std::lround(scale * 1.5f)));
    auto roundedPath = [](GraphicsPath &path, RectF r, float radius) {
        const float d = std::min({radius * 2, r.Width, r.Height});
        if (d <= 0) {
            path.AddRectangle(r);
            return;
        }
        path.AddArc(r.X, r.Y, d, d, 180, 90);
        path.AddArc(r.GetRight() - d, r.Y, d, d, 270, 90);
        path.AddArc(r.GetRight() - d, r.GetBottom() - d, d, d, 0, 90);
        path.AddArc(r.X, r.GetBottom() - d, d, d, 90, 90);
        path.CloseFigure();
    };
    GraphicsPath track(FillModeAlternate);
    roundedPath(track, RectF(margin, 0, size - 2 * margin, size), static_cast<float>(radius));
    roundedPath(track, RectF(margin + stroke, stroke, size - 2 * (margin + stroke), size - 2 * stroke),
                static_cast<float>(std::max(0, radius - stroke)));
    const bool available = std::isfinite(usage) && usage >= 0;
    const Color tone = trayQuotaColor(usage, lightTaskbar);
    SolidBrush ink(tone);
    g.FillPath(&ink, &track);
    const int inset = stroke + std::max(1, static_cast<int>(std::lround(scale * .5f)));
    const Rect inner(margin + inset, inset, size - 2 * (margin + inset), size - 2 * inset);
    if (!available) {
        const int dot = std::max(1, static_cast<int>(std::lround(scale))), gap = dot;
        const int start = (size - 3 * dot - 2 * gap) / 2;
        for (int i = 0; i < 3; ++i)
            g.FillRectangle(&ink, (size - dot) / 2, start + i * (dot + gap), dot, dot);
    } else {
        // A rectangular fill keeps visible area proportional even at very low
        // remaining quota. Preserve fractional percentages without a 1px floor.
        const double height = inner.Height * (100 - std::clamp(usage, 0.0, 100.0)) / 100;
        const int whole = static_cast<int>(std::floor(height));
        if (whole > 0)
            g.FillRectangle(&ink, inner.X, inner.GetBottom() - whole, inner.Width, whole);
        const int alpha = static_cast<int>(std::lround((height - whole) * 255));
        if (alpha > 0 && whole < inner.Height) {
            SolidBrush edge(Color(static_cast<BYTE>(alpha), tone.GetR(), tone.GetG(), tone.GetB()));
            g.FillRectangle(&edge, inner.X, inner.GetBottom() - whole - 1, inner.Width, 1);
        }
    }
}
inline HICON createTrayIcon(int size, double usage, bool lightTaskbar) {
    Gdiplus::Bitmap bitmap(size, size, PixelFormat32bppARGB);
    Gdiplus::Graphics g(&bitmap);
    drawTrayIcon(g, size, usage, lightTaskbar);
    HICON icon = nullptr;
    bitmap.GetHICON(&icon);
    return icon;
}
inline void drawAgyTrayIcon(Gdiplus::Graphics &g, int size, double usage, bool lightTaskbar) {
    using namespace Gdiplus;
    g.Clear(Color(0, 0, 0, 0));
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    const float scale = size / 16.f;
    const RectF bounds(2.5f * scale, 2.5f * scale, 11.f * scale, 11.f * scale);
    const float stroke = 2.5f * scale;
    const auto tone = trayQuotaColor(usage, lightTaskbar);
    const bool available = std::isfinite(usage) && usage >= 0;
    const double remaining = available ? 100 - std::clamp(usage, 0.0, 100.0) : 0;
    if (remaining < 100) {
        // Retain the circular silhouette at zero remaining; dots in the
        // center distinguish unavailable data from an exhausted quota.
        const auto trackTone = remaining == 0 && available ? tone : trayQuotaColor(-1, lightTaskbar);
        Pen track(Color(remaining == 0 && available ? 200 : 112,
                        trackTone.GetR(), trackTone.GetG(), trackTone.GetB()), stroke);
        g.DrawEllipse(&track, bounds);
    }
    Pen progress(tone, stroke);
    if (remaining == 100)
        g.DrawEllipse(&progress, bounds);
    else if (remaining > 0)
        g.DrawArc(&progress, bounds, -90.f, static_cast<float>(remaining * 3.6));
    else if (!available) {
        SolidBrush dots(tone);
        for (float x : {4.75f, 7.25f, 9.75f})
            g.FillEllipse(&dots, x * scale, 7.25f * scale, 1.5f * scale, 1.5f * scale);
    }
}
inline HICON createAgyTrayIcon(int size, double usage, bool lightTaskbar) {
    Gdiplus::Bitmap bitmap(size, size, PixelFormat32bppARGB);
    Gdiplus::Graphics g(&bitmap);
    drawAgyTrayIcon(g, size, usage, lightTaskbar);
    HICON icon = nullptr;
    bitmap.GetHICON(&icon);
    return icon;
}
} // namespace pulse

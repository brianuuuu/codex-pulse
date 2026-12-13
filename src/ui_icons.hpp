#pragma once
#include "platform.hpp"
namespace pulse {
enum class Glyph {
    Grid,
    Chart,
    Sliders,
    Refresh,
    Copy,
    More,
    Sun,
    Moon,
    Auto,
    Clock,
    Cloud,
    TrayIcons,
    Tray,
    Bell,
    Power,
    Folder,
    Reset,
    Check,
    Info,
    User,
    Star,
    Coins,
    History,
    Session,
    Warning,
    Left,
    Right,
    Models,
    Terminal,
    Sparkle,
    Calendar,
    Pulse,
    Floating,
    Pin,
    Collapse,
    Expand,
    Down,
    Minimize,
    Maximize,
    Restore,
    Close
};
inline void drawGlyph(Gdiplus::Graphics &g, Glyph icon, float x, float y, float size, Gdiplus::Color color) {
    using namespace Gdiplus;
    auto state = g.Save();
    g.TranslateTransform(x, y);
    g.ScaleTransform(size / 24.f, size / 24.f);
    Pen p(color, 1.75f);
    p.SetStartCap(LineCapRound);
    p.SetEndCap(LineCapRound);
    p.SetLineJoin(LineJoinRound);
    SolidBrush ink(color);
    auto line = [&](float a, float b, float c, float d) { g.DrawLine(&p, a, b, c, d); };
    auto rect = [&](float a, float b, float c, float d) { g.DrawRectangle(&p, a, b, c, d); };
    auto ellipse = [&](float a, float b, float c, float d) { g.DrawEllipse(&p, a, b, c, d); };
    switch (icon) {
    case Glyph::Terminal:
        g.DrawArc(&p, 2.f, 4.f, 6.f, 6.f, 180.f, 90.f);
        g.DrawArc(&p, 16.f, 4.f, 6.f, 6.f, 270.f, 90.f);
        g.DrawArc(&p, 16.f, 14.f, 6.f, 6.f, 0.f, 90.f);
        g.DrawArc(&p, 2.f, 14.f, 6.f, 6.f, 90.f, 90.f);
        line(5, 4, 19, 4);
        line(5, 20, 19, 20);
        line(2, 7, 2, 17);
        line(22, 7, 22, 17);
        line(7, 9, 10, 12);
        line(10, 12, 7, 15);
        line(13, 15, 17, 15);
        break;
    case Glyph::Sparkle: {
        GraphicsPath path;
        path.AddBezier(10.f, 3.f, 11.5f, 10.f, 12.f, 11.f, 19.f, 12.5f);
        path.AddBezier(19.f, 12.5f, 12.f, 14.f, 11.5f, 15.f, 10.f, 22.f);
        path.AddBezier(10.f, 22.f, 8.5f, 15.f, 8.f, 14.f, 1.f, 12.5f);
        path.AddBezier(1.f, 12.5f, 8.f, 11.f, 8.5f, 10.f, 10.f, 3.f);
        g.DrawPath(&p, &path);
        line(19, 2, 19, 8);
        line(16, 5, 22, 5);
        break;
    }
    case Glyph::Calendar:
        rect(3, 5, 18, 16);
        line(3, 10, 21, 10);
        line(8, 3, 8, 7);
        line(16, 3, 16, 7);
        line(8, 15, 12, 15);
        break;
    case Glyph::Pulse: {
        PointF points[] = {{1, 13}, {6, 13}, {10, 4}, {14, 20}, {18, 11}, {23, 11}};
        g.DrawLines(&p, points, 6);
        break;
    }
    case Glyph::Floating:
        line(21, 10, 21, 4);
        line(21, 4, 3, 4);
        line(3, 4, 3, 18);
        line(3, 18, 7, 18);
        rect(10, 13, 12, 7);
        break;
    case Glyph::Pin: {
        PointF points[] = {{5, 3}, {19, 3}, {16, 5}, {16, 11}, {20, 15}, {4, 15}, {8, 11}, {8, 5}};
        g.DrawPolygon(&p, points, 8);
        line(12, 15, 12, 22);
        break;
    }
    case Glyph::Collapse:
    case Glyph::Expand: {
        float left = icon == Glyph::Collapse ? 4.f : 9.f;
        line(left, 6, 13 - left, 12);
        line(left, 18, 13 - left, 12);
        line(24 - left, 6, 11 + left, 12);
        line(24 - left, 18, 11 + left, 12);
        break;
    }
    case Glyph::Down:
        line(6, 9, 12, 15);
        line(12, 15, 18, 9);
        break;
    case Glyph::Minimize:
        line(5, 12, 19, 12);
        break;
    case Glyph::Maximize:
        rect(5, 5, 14, 14);
        break;
    case Glyph::Restore:
        rect(4, 8, 12, 12);
        line(8, 4, 20, 4);
        line(20, 4, 20, 16);
        break;
    case Glyph::Close:
        line(6, 6, 18, 18);
        line(18, 6, 6, 18);
        break;
    case Glyph::Grid:
        for (float yy : {4.f, 14.f})
            for (float xx : {4.f, 14.f})
                rect(xx, yy, 6, 6);
        break;
    case Glyph::Chart:
        line(4, 4, 4, 20);
        line(4, 20, 21, 20);
        line(9, 15, 9, 10);
        line(14, 15, 14, 5);
        line(19, 15, 19, 8);
        break;
    case Glyph::Sliders:
        line(4, 6, 20, 6);
        line(4, 12, 20, 12);
        line(4, 18, 20, 18);
        ellipse(7, 4, 4, 4);
        ellipse(14, 10, 4, 4);
        ellipse(5, 16, 4, 4);
        break;
    case Glyph::Refresh:
        g.DrawArc(&p, 4.f, 4.f, 16.f, 16.f, 40.f, 280.f);
        line(19, 3, 19, 8);
        line(19, 8, 14, 8);
        break;
    case Glyph::Copy:
        rect(8, 8, 12, 13);
        line(16, 4, 4, 4);
        line(4, 4, 4, 16);
        break;
    case Glyph::More:
        for (float xx : {5.f, 12.f, 19.f})
            g.FillEllipse(&ink, xx - 1.2f, 10.8f, 2.4f, 2.4f);
        break;
    case Glyph::Sun:
        ellipse(8, 8, 8, 8);
        for (int i = 0; i < 8; ++i) {
            float a = i * 3.14159265f / 4;
            line(12 + 7 * std::cos(a), 12 + 7 * std::sin(a), 12 + 10 * std::cos(a), 12 + 10 * std::sin(a));
        }
        break;
    case Glyph::Moon: {
        GraphicsPath path;
        path.AddArc(3.5f, 3.5f, 17.f, 17.f, 20.f, 250.f);
        path.AddBezier(12.f, 3.5f, 8.8f, 9.2f, 12.6f, 16.4f, 20.f, 14.9f);
        path.CloseFigure();
        g.DrawPath(&p, &path);
        break;
    }
    case Glyph::Auto:
        ellipse(4, 4, 16, 16);
        g.FillPie(&ink, 4.f, 4.f, 16.f, 16.f, 90.f, 180.f);
        break;
    case Glyph::Clock:
        ellipse(3, 3, 18, 18);
        line(12, 7, 12, 12);
        line(12, 12, 16, 14);
        break;
    case Glyph::History:
        g.DrawArc(&p, 4.f, 4.f, 16.f, 16.f, 210.f, 305.f);
        line(3, 4, 3, 9);
        line(3, 9, 8, 9);
        line(12, 7, 12, 12);
        line(12, 12, 15, 14);
        break;
    case Glyph::Cloud: {
        GraphicsPath path;
        path.AddBezier(7.f, 18.f, 1.f, 18.f, 1.f, 10.f, 7.f, 10.f);
        path.AddBezier(7.f, 10.f, 8.f, 1.f, 19.f, 4.f, 18.f, 11.f);
        path.AddBezier(18.f, 11.f, 24.f, 11.f, 23.f, 18.f, 18.f, 18.f);
        path.AddLine(18.f, 18.f, 7.f, 18.f);
        g.DrawPath(&p, &path);
        break;
    }
    case Glyph::TrayIcons:
        rect(2, 5, 20, 14);
        line(5, 13, 8, 10);
        line(8, 10, 11, 13);
        ellipse(14, 10, 4, 4);
        break;
    case Glyph::Tray:
        line(3, 14, 3, 20);
        line(3, 20, 21, 20);
        line(21, 20, 21, 14);
        line(12, 3, 12, 14);
        line(8, 10, 12, 14);
        line(12, 14, 16, 10);
        break;
    case Glyph::Bell: {
        GraphicsPath path;
        path.AddBezier(6.f, 16.f, 8.f, 13.f, 4.f, 5.f, 12.f, 5.f);
        path.AddBezier(12.f, 5.f, 20.f, 5.f, 16.f, 13.f, 18.f, 16.f);
        path.AddLine(18.f, 16.f, 6.f, 16.f);
        g.DrawPath(&p, &path);
        line(12, 3, 12, 5);
        g.DrawArc(&p, 9.f, 17.f, 6.f, 4.f, 0.f, 180.f);
        break;
    }
    case Glyph::Power:
        g.DrawArc(&p, 4.f, 4.f, 16.f, 16.f, 310.f, 280.f);
        line(12, 2, 12, 11);
        break;
    case Glyph::Folder: {
        PointF points[] = {{3, 7}, {3, 20}, {21, 20}, {21, 7}, {13, 7}, {10, 4}, {3, 4}, {3, 7}};
        g.DrawLines(&p, points, 8);
        break;
    }
    case Glyph::Reset:
        line(7, 4, 3, 8);
        line(3, 8, 7, 12);
        line(3, 8, 14, 8);
        g.DrawArc(&p, 10.f, 8.f, 10.f, 10.f, 270.f, 180.f);
        line(15, 18, 9, 18);
        break;
    case Glyph::Check:
        line(5, 12, 10, 17);
        line(10, 17, 20, 6);
        break;
    case Glyph::Info:
        ellipse(3, 3, 18, 18);
        line(12, 11, 12, 17);
        g.FillEllipse(&ink, 11.f, 6.f, 2.f, 2.f);
        break;
    case Glyph::User:
        ellipse(8, 3, 8, 8);
        g.DrawArc(&p, 4.f, 14.f, 16.f, 12.f, 180.f, 180.f);
        break;
    case Glyph::Star: {
        PointF points[10];
        for (int i = 0; i < 10; ++i) {
            float a = -3.14159265f / 2 + i * 3.14159265f / 5, r = i % 2 ? 4.5f : 10.f;
            points[i] = {12 + r * std::cos(a), 12 + r * std::sin(a)};
        }
        g.DrawPolygon(&p, points, 10);
        break;
    }
    case Glyph::Coins:
        ellipse(3, 4, 15, 6);
        g.DrawArc(&p, 3.f, 8.f, 15.f, 6.f, 0.f, 180.f);
        line(3, 7, 3, 11);
        line(18, 7, 18, 11);
        g.DrawArc(&p, 6.f, 13.f, 15.f, 6.f, 0.f, 180.f);
        line(21, 12, 21, 16);
        break;
    case Glyph::Session:
        rect(3, 4, 18, 13);
        line(7, 17, 7, 21);
        line(7, 21, 12, 17);
        line(7, 9, 17, 9);
        line(7, 13, 14, 13);
        break;
    case Glyph::Warning: {
        PointF points[] = {{12, 3}, {22, 21}, {2, 21}};
        g.DrawPolygon(&p, points, 3);
        line(12, 9, 12, 14);
        g.FillEllipse(&ink, 11.f, 17.f, 2.f, 2.f);
        break;
    }
    case Glyph::Left:
        line(15, 5, 8, 12);
        line(8, 12, 15, 19);
        break;
    case Glyph::Right:
        line(9, 5, 16, 12);
        line(16, 12, 9, 19);
        break;
    case Glyph::Models:
        rect(6, 6, 12, 12);
        rect(10, 10, 4, 4);
        for (float i : {8.f, 12.f, 16.f}) {
            line(i, 3, i, 6);
            line(i, 18, i, 21);
            line(3, i, 6, i);
            line(18, i, 21, i);
        }
        break;
    }
    g.Restore(state);
}
} // namespace pulse

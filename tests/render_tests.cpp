// Reuse the production drawing functions; this console test never starts the application entry point.
#include "../src/main.cpp"
#include <iostream>
int main() {
    ULONG_PTR token;
    GdiplusStartupInput init;
    if (GdiplusStartup(&token, &init, nullptr) != Ok)
        return 2;
    int checks = 0;
    auto check = [&](bool v, const char *name) {
        ++checks;
        if (!v) {
            std::cerr << "FAIL: " << name << '\n';
            ExitProcess(1);
        }
    };
    check(shortCount(203300000) == L"203.3 M", "large totals use compact precision");
    check(shortCount(65120000) == L"65.12 M", "retain useful precision below 100M");
    check(shortCount(1234000000) == L"1.23 B", "billions avoid overflowing card");
    check(shortCount(999999999) == L"1.00 B", "rounding promotes suffix");
    check(percent(37.6, 1) == L"37.6%", "tooltip keeps fractional percentages");
    check(percent(37.6) == L"38%", "existing page percentage formatting stays unchanged");
    CLSID png;
    CLSIDFromString(L"{557cf406-1a04-11d3-9a73-0000f81ef32e}", &png);
    for (float scale : {1.f, 1.25f, 1.5f, 2.f}) {
        for (bool vertical : {false, true}) {
            Bitmap bitmap(64, 64, PixelFormat32bppARGB);
            {
                Graphics g(&bitmap);
                g.Clear(Color(0, 0, 0, 0));
                g.ScaleTransform(scale, scale);
                g.TranslateTransform(0, -3);
                hairline(g, 4, 5.2f, vertical ? 4 : 24, vertical ? 25.2f : 5.2f,
                         Color(229, 229, 229));
            }
            bool opaque = true;
            int minx = 64, miny = 64, maxx = -1, maxy = -1;
            for (int y = 0; y < 64; ++y)
                for (int x = 0; x < 64; ++x) {
                    Color c;
                    bitmap.GetPixel(x, y, &c);
                    opaque &= c.GetA() == 0 || c.GetA() == 255;
                    if (c.GetA()) {
                        minx = std::min(minx, x); maxx = std::max(maxx, x);
                        miny = std::min(miny, y); maxy = std::max(maxy, y);
                    }
                }
            check(opaque && maxx >= minx && maxy >= miny,
                  "transformed separators have visible opaque pixels without blurry edges");
            check(vertical ? maxx == minx : maxy == miny,
                  "separators remain one physical pixel after fractional DPI and scrolling");
        }
    }
    auto luminance = [](Color color) {
        auto linear = [](BYTE channel) {
            const double v = channel / 255.;
            return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4);
        };
        return .2126 * linear(color.GetR()) + .7152 * linear(color.GetG()) + .0722 * linear(color.GetB());
    };
    for (bool lightTaskbar : {false, true}) {
        for (int size : {16, 20, 24, 32, 48, 64}) {
            int previousInk = size * size * 255 + 1, emptyInk = 0, unknownInk = 0;
            for (int used : {0, 25, 50, 52, 75, 80, 81, 90, 91, 99, 100, -1}) {
                Bitmap bitmap(size, size, PixelFormat32bppARGB);
                {
                    Graphics g(&bitmap);
                    drawTrayIcon(g, size, used, lightTaskbar);
                }
                int visible = 0, opaque = 0, alpha = 0, minx = size, maxx = -1, miny = size, maxy = -1;
                bool correctColor = true;
                const Color expected = used > 90   ? (lightTaskbar ? Color(196, 43, 28) : Color(255, 69, 58))
                                       : used > 80 ? (lightTaskbar ? Color(157, 88, 0) : Color(255, 159, 10))
                                                   : (lightTaskbar ? Color(32, 32, 32) : Color(255, 255, 255));
                const double foreground = luminance(expected);
                const double background = luminance(lightTaskbar ? Color(243, 243, 243) : Color(32, 32, 32));
                check((std::max(foreground, background) + .05) / (std::min(foreground, background) + .05) >= 3,
                      "normal, warning, critical and unknown colors contrast with the taskbar");
                for (int y = 0; y < size; ++y)
                    for (int x = 0; x < size; ++x) {
                        Color c;
                        bitmap.GetPixel(x, y, &c);
                        alpha += c.GetA();
                        if (c.GetA() > 240)
                            correctColor &= std::abs(int(c.GetR()) - int(expected.GetR())) <= 2 &&
                                            std::abs(int(c.GetG()) - int(expected.GetG())) <= 2 &&
                                            std::abs(int(c.GetB()) - int(expected.GetB())) <= 2;
                        if (c.GetA() > 240)
                            ++opaque;
                        if (c.GetA() > 127) {
                            ++visible;
                            minx = std::min(minx, x);
                            maxx = std::max(maxx, x);
                            miny = std::min(miny, y);
                            maxy = std::max(maxy, y);
                        }
                    }
                check(correctColor && opaque > 0, "outline and fill use the remaining-quota threshold color");
                check(visible >= size * 1.5, "empty rounded progress bar outline remains readable");
                check(opaque < size * size * .7, "rounded progress bar has no solid colored tile");
                check(maxy - miny + 1 >= size * .9 && maxx - minx + 1 >= size * .55 &&
                          maxx - minx + 1 <= size * .7,
                      "progress bar keeps full height and a readable vertical silhouette");
                check(minx >= 0 && maxx < size && miny >= 0 && maxy < size,
                      "rounded progress bar stays inside icon");
                if (used >= 0) {
                    // Subpixel rounded arcs can shift up to one opaque pixel of coverage.
                    check(alpha <= previousInk + 255, "remaining charge decreases within raster tolerance");
                    previousInk = alpha;
                    if (used == 100)
                        emptyInk = alpha;
                } else
                    unknownInk = alpha;
                auto name = std::wstring(lightTaskbar ? L"dist/tray-light-" : L"dist/tray-dark-") +
                            std::to_wstring(size) + L"-" + std::to_wstring(used) + L".png";
                check(bitmap.Save(name.c_str(), &png, nullptr) == Ok, "save actual tray raster");
            }
            check(unknownInk > emptyInk, "unavailable data differs from zero remaining quota");
            auto sample = [&](double used, bool topHalfOnly = false) {
                Bitmap bitmap(size, size, PixelFormat32bppARGB);
                {
                    Graphics g(&bitmap);
                    drawTrayIcon(g, size, used, lightTaskbar);
                }
                int alpha = 0;
                bool binaryAlpha = true;
                for (int y = 0; y < (topHalfOnly ? size / 2 : size); ++y)
                    for (int x = 0; x < size; ++x) {
                        Color color;
                        bitmap.GetPixel(x, y, &color);
                        alpha += color.GetA();
                        binaryAlpha &= color.GetA() == 0 || color.GetA() == 255;
                    }
                return std::make_pair(alpha, binaryAlpha);
            };
            const auto empty = sample(100), full = sample(0);
            check(empty.second && full.second, "outline and full fill have no blurry translucent edges");
            check(full.first > empty.first, "progress track has usable interior pixels");
            check(sample(75, true).first == sample(100, true).first,
                  "remaining quota fills from the bottom, leaving the upper half empty at 25 percent");
            for (double remaining : {.1, .5, 1., 9.9, 10., 19.9, 20., 25., 37.5, 50., 62.3, 75., 99.9}) {
                const double drawn = static_cast<double>(sample(100 - remaining).first - empty.first) /
                                     (full.first - empty.first);
                check(std::abs(drawn - remaining / 100) < .001,
                      "visible progress area matches exact remaining quota within 0.1 percentage point");
            }
        }
    }
    for (bool lightTaskbar : {false, true}) {
        for (int size : {16, 20, 24, 32, 48, 64}) {
            auto sampleRing = [&](double used, float x, float y) {
                Bitmap bitmap(size, size, PixelFormat32bppARGB);
                {
                    Graphics g(&bitmap);
                    drawAgyTrayIcon(g, size, used, lightTaskbar);
                }
                Color color;
                bitmap.GetPixel(static_cast<int>(x * size / 16), static_cast<int>(y * size / 16), &color);
                return color;
            };
            check(sampleRing(0, 3, 8).GetA() > 240 && sampleRing(0, 13, 8).GetA() > 240 &&
                      sampleRing(0, 8, 8).GetA() == 0,
                  "AGY full quota is a hollow ring");
            check(sampleRing(75, 12, 4).GetA() > 240 && sampleRing(75, 4, 4).GetA() < 160 &&
                      sampleRing(75, 4, 4).GetA() > 0,
                  "AGY quarter quota fills only the clockwise upper-right arc");
            const auto emptyRing = sampleRing(100, 13, 8);
            check(emptyRing.GetA() > 150 && emptyRing.GetR() > emptyRing.GetG() &&
                      sampleRing(100, 8, 8).GetA() == 0 && sampleRing(-1, 8, 8).GetA() > 0,
                  "AGY empty quota is a red outline and unavailable quota has center dots");
        }
    }
    // Exercise the minute-only refresh policy without waiting for real wall-clock boundaries.
    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSW cls{};
    cls.lpfnWndProc = proc;
    cls.style = CS_DBLCLKS;
    cls.hInstance = inst;
    cls.lpszClassName = L"PulseRenderProbe";
    RegisterClassW(&cls);
    instance = inst;
    demo = true;
    chooseFont();
    // Measure the actual selected fonts: mixed scripts, dates and numbers must
    // fit their existing rows at normal and scaled DPI without truncation.
    struct TypeSample {
        const wchar_t *value;
        float size, width, height;
        bool emphasis;
    };
    const TypeSample samples[] = {
        {L"Codex Pulse", TypeSize::title, 200, 28, true},
        {L"账户额度", TypeSize::heading, 160, 24, true},
        {L"本机 Token", TypeSize::heading, 160, 24, true},
        {L"5 小时额度", TypeSize::body, 180, 20, false},
        {L"重置 11-16 18:30", TypeSize::caption, 192, 18, false},
        {L"100", TypeSize::quota, 90, 52, true},
        {L"203.3 M", TypeSize::metric, 128, 32, true},
        {L"gpt-5.1-codex", TypeSize::body, 192, 32, false},
        {L"输入 / Input", TypeSize::body, 160, 28, false},
        {L"8.45 M", TypeSize::caption, 55, 20, false},
    };
    for (int dpi : {96, 120, 144, 192}) {
        Bitmap bitmap(800, 200, PixelFormat32bppARGB);
        Graphics g(&bitmap);
        g.ScaleTransform(dpi / 96.f, dpi / 96.f);
        for (const auto &sample : samples) {
            const auto face = textFace(sample.value, sample.emphasis);
            Font font(face.family, sample.size, face.style, UnitPixel);
            check(font.GetLastStatus() == Ok, "selected text face supports the requested weight");
            StringFormat format;
            format.SetFormatFlags(StringFormatFlagsNoWrap);
            RectF bounds;
            INT characters = 0, lines = 0;
            check(g.MeasureString(sample.value, -1, &font, RectF(0, 0, sample.width, sample.height),
                                  &format, &bounds, &characters, &lines) == Ok &&
                      characters == static_cast<INT>(wcslen(sample.value)) && lines == 1 &&
                      bounds.Width <= sample.width && bounds.Height <= sample.height,
                  "Chinese, English and numeric text fits without clipping at each DPI");
        }
    }
    settings = Settings{};
    settings.theme = 1;
    snap = demoSnapshot();
    window = CreateWindowW(cls.lpszClassName, L"probe", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, 20, 20,
                           DEFAULT_WIDTH, DEFAULT_HEIGHT, nullptr, nullptr, inst, nullptr);
    KillTimer(window, 1);
    ShowWindow(window, SW_SHOW);
    UpdateWindow(window);
    {
        RECT initialOuter{};
        GetWindowRect(window, &initialOuter);
        POINT initialOrigin{0, 0};
        ClientToScreen(window, &initialOrigin);
        check(initialOrigin.x == initialOuter.left && initialOrigin.y == initialOuter.top,
              "frameless client area starts immediately on creation without a native title bar");
    }
    demo = true;
    tab = 0;
    scrollY = 0;
    dpiScale = 1;
    snap = demoSnapshot();
    countdownMinute = 0;
    ValidateRect(window, nullptr);
    updateCountdowns(1200);
    RECT dirty{};
    check(GetUpdateRect(window, &dirty, FALSE) && dirty.top >= QUOTA_TOP + RESET_ROW &&
              dirty.bottom <= QUOTA_TOP + RESET_ROW + 36,
          "countdown invalidates only reset rows");
    check(dirty.left <= px(quotaBounds(0, sizeDip().first).X) &&
              dirty.right >= px(quotaBounds(1, sizeDip().first).GetRight()),
          "countdown repaint covers the full width of the unboxed quota text");
    ValidateRect(window, nullptr);
    for (time_t now = 1201; now < 1260; ++now)
        updateCountdowns(now);
    check(!GetUpdateRect(window, nullptr, FALSE), "59 idle timer ticks do not repaint the window");
    updateCountdowns(1260);
    check(GetUpdateRect(window, nullptr, FALSE), "next minute updates countdown");
    ValidateRect(window, nullptr);
    codexView = 1;
    updateCountdowns(1320);
    check(!GetUpdateRect(window, nullptr, FALSE), "details view is not repainted by countdown");
    codexView = 0;
    tab = TAB_CODEX;
    snap = demoSnapshot();
    auto savePreview = [&](const std::wstring &path) {
        RECT client{};
        GetClientRect(window, &client);
        HDC screen = GetDC(window), memory = CreateCompatibleDC(screen);
        HBITMAP dib = CreateCompatibleBitmap(screen, client.right, client.bottom);
        auto old = SelectObject(memory, dib);
        BitBlt(memory, 0, 0, client.right, client.bottom, screen, 0, 0, SRCCOPY);
        {
            Bitmap capture(dib, nullptr);
            check(capture.Save(path.c_str(), &png, nullptr) == Ok, "save production window preview");
        }
        SelectObject(memory, old);
        DeleteObject(dib);
        DeleteDC(memory);
        ReleaseDC(window, screen);
    };
    for (int dpi : {96, 120, 144}) {
        float scale = dpi / 96.f;
        RECT area{30, 30, 30 + static_cast<int>(DEFAULT_WIDTH * scale),
                  30 + static_cast<int>(DEFAULT_HEIGHT * scale)};
        // In-process pointer is valid; do not send this pointer-bearing message across processes.
        SendMessageW(window, WM_DPICHANGED, MAKELONG(dpi, dpi), reinterpret_cast<LPARAM>(&area));
        RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
        check(std::abs(dpiScale - scale) < .001f, "DPI change updates logical scaling");
        savePreview(L"dist/preview-overview-dpi-" + std::to_wstring(dpi) + L".png");
    }
    check((GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_LAYERED) == 0, "window stays fully opaque");
    check(tooltip && SendMessageW(tooltip, TTM_GETTOOLCOUNT, 0, 0) == static_cast<LRESULT>(controls.size()),
          "every icon has a tooltip");
    check(tooltipFont && SendMessageW(tooltip, WM_GETFONT, 0, 0) == reinterpret_cast<LRESULT>(tooltipFont),
          "tooltip uses the selected Unicode UI font");
    check(!controlTip(ID_THEME).empty() && !controlTip(ID_COPY).empty(), "icon labels remain accessible");
    const bool priorStartup = autostartRegistered();
    initializeAutostart();
    check(!settings.autostartInitialized && autostartRegistered() == priorStartup,
          "demo launch never registers startup");
    check(autostart(), "demo reflects the default enabled startup option");
    command(ID_AUTOSTART);
    check(!autostart() && autostartRegistered() == priorStartup,
          "demo startup toggle changes only the preview");
    command(ID_AUTOSTART);
    command(ID_OVERVIEW);
    command(ID_SESSIONS);
    check(pageCount() > 1, "long session history uses pages");
    command(ID_NEXT);
    check(activityPage == 1, "next page changes session page");
    command(ID_PREV);
    check(activityPage == 0, "previous page returns to first page");
    command(ID_CODEX_QUOTA);
    const float pageWidth = sizeDip().first;
    for (int page : {ID_OVERVIEW, ID_AGY, ID_SETTINGS}) {
        command(page);
        RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
        layout();
        auto [width, height] = sizeDip();
        check(std::abs(width - pageWidth) < .01f, "tabs keep the same content width");
        check(contentHeight <= height, "primary view fits without scrolling");
        check(maxScroll() == 0, "primary view hides the scrollbar");
        savePreview(L"dist/preview-page-" + std::to_wstring(page) + L".png");
    }
    command(ID_STATS);
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    layout();
    check(contentHeight <= sizeDip().second, "codex trend view fits without scrolling");
    savePreview(L"dist/preview-codex-trend.png");
    command(ID_CODEX_QUOTA);
    // Empty and single-quota accounts must keep the summary and activity accessible.
    for (size_t quotas : {size_t(0), size_t(1)}) {
        command(ID_OVERVIEW);
        snap = demoSnapshot();
        snap.quota.windows.resize(quotas);
        snap.status = "当前账户尚未提供订阅额度，请登录后刷新；本机 Token 仍可查看。";
        RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
        layout();
        check(contentHeight <= sizeDip().second, "empty and single-quota overview fits");
        check(maxScroll() == 0, "empty and single-quota overview needs no scrollbar");
        savePreview(L"dist/preview-quota-count-" + std::to_wstring(quotas) + L".png");
    }
    snap = demoSnapshot();
    snap.quota.limitReached = true;
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    layout();
    check(contentHeight <= sizeDip().second, "quota limit badge keeps overview within window");
    snap = demoSnapshot();
    command(ID_APPEARANCE);
    check(effectiveDark(), "title-bar theme toggle switches to dark mode");
    command(ID_OVERVIEW);
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    savePreview(L"dist/preview-dark.png");
    command(ID_AGY);
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    savePreview(L"dist/preview-agy-dark.png");
    command(ID_APPEARANCE);
    check(!effectiveDark(), "title-bar theme toggle switches back to light mode");
    command(ID_OVERVIEW);
    snap.quota.windows.push_back({"代码审查", 84.3, WEEK_WINDOW_SECONDS, std::time(nullptr) + 93200});
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    const auto extra = quotaBounds(2, pageWidth, QUOTA_TOP, 3);
    check(extra.GetBottom() < sizeDip().second && extra.Width == pageWidth - 2 * PAD,
          "a third quota fits in a full-width compact row above the fold");
    savePreview(L"dist/preview-third.png");
    snap = demoSnapshot();
    snap.quota.windows.resize(8, snap.quota.windows.front());
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    layout();
    check(maxScroll() > 0, "extra quota windows remain reachable by overflow scrolling");
    check(std::abs(sizeDip().first - pageWidth) < .01f,
          "overflow scrollbar does not shrink cards or navigation");
    snap = demoSnapshot();
    command(ID_OVERVIEW);
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    layout();
    check(maxScroll() == 0, "scrollbar disappears when normal content returns");
    check(std::abs(sizeDip().first - pageWidth) < .01f,
          "content width stays stable after overflow clears");
    // Integrated chrome must keep native window operations and hit targets.
    RECT outer{}, client{};
    GetWindowRect(window, &outer);
    GetClientRect(window, &client);
    POINT origin{0, 0};
    ClientToScreen(window, &origin);
    check(origin.x == outer.left && origin.y == outer.top,
          "client area extends through the former native title bar");
    auto hit = [&](int x, int y) {
        POINT point{px(x), px(y)};
        ClientToScreen(window, &point);
        return SendMessageW(window, WM_NCHITTEST, 0, MAKELPARAM(point.x, point.y));
    };
    check(hit(100, TITLE_HEIGHT - 8) == HTCAPTION, "brand area supports native title dragging");
    check(hit(100, 100) == HTCLIENT, "data area does not drag the window");
    check(hit(1, 1) == HTTOPLEFT, "corner supports diagonal resizing");
    check(hit(200, 1) == HTTOP, "top edge supports resizing");
    RECT maximize{};
    GetWindowRect(controls[ID_MAXIMIZE], &maximize);
    check(SendMessageW(window, WM_NCHITTEST, 0,
                       MAKELPARAM((maximize.left + maximize.right) / 2,
                                  (maximize.top + maximize.bottom) / 2)) == HTCLIENT,
          "caption buttons do not accidentally drag the window");
    command(ID_MAXIMIZE);
    check(IsZoomed(window), "integrated maximize button maximizes");
    command(ID_MAXIMIZE);
    check(!IsZoomed(window), "integrated restore button restores");
    SendMessageW(window, WM_NCLBUTTONDBLCLK, HTCAPTION, 0);
    check(IsZoomed(window), "double-click title maximizes");
    SendMessageW(window, WM_NCLBUTTONDBLCLK, HTCAPTION, 0);
    check(!IsZoomed(window), "double-click title restores");
    snap.quota.windows[0].used = 62.4;
    snap.quota.windows[1].used = 95;
    updateTray();
    check(std::abs(codexTray.usage - 62.4) < .0001, "Codex prefers 5h even when weekly remaining quota is lower");
    check(codexTray.tooltip == L"剩余额度：37.6%\n下次重置：" + timestamp(snap.quota.windows[0].reset),
          "tray tooltip preserves fractional remaining quota and uses the selected reset time");
    snap.quota.windows[0].used = -1;
    updateTray();
    check(codexTray.usage == 95 &&
              codexTray.tooltip == L"剩余额度：5.0%\n下次重置：" + timestamp(snap.quota.windows[1].reset),
          "Codex falls back when the 5h percentage is invalid");
    snap.quota.windows[0].used = 62.4;
    check(codexTray.added && !agyTray.added, "Codex alone uses one tray item");
    agy.exe = L"agy.exe";
    agy.quota = parseAgyUsage(R"({
        "command":{"data":{"groups":[{"display_name":"Gemini Models","buckets":[
            {"id":"gemini-5h","window":"5h","remaining_fraction":0.126,
             "reset_time":"2026-12-04T16:30:00.000Z"},
            {"id":"gemini-weekly","window":"weekly","remaining_fraction":0},
            {"id":"3p-5h","remaining_fraction":0.09,"reset_time":"2026-12-04T17:30:00.000Z"},
            {"id":"disabled","disabled":true,"remaining_fraction":0},
            {"id":"missing","window":"5h"},
            {"id":"invalid","remaining_fraction":1.2}
        ]}]}}
    })");
    check(agy.quota.windows.size() == 3, "AGY skips disabled, missing and invalid quota fractions");
    check(agy.quota.windows[0].name == "Gemini 5 小时额度" &&
              agy.quota.windows[1].name == "Gemini 每周额度" &&
              agy.quota.windows[2].name == "Claude / GPT 5 小时额度",
          "AGY labels align with Codex naming");
    {
        const auto reordered = parseAgyUsage(R"({
            "command":{"data":{"groups":[
                {"name":"Gemini Models","buckets":[
                    {"id":"gemini-weekly","window":"weekly","remaining_fraction":0.6},
                    {"id":"gemini-5h","window":"5h","remaining_fraction":0.8}
                ]},
                {"name":"Claude and GPT models","buckets":[
                    {"id":"3p-weekly","window":"weekly","remaining_fraction":0.5}
                ]}
            ]}}
        })");
        check(reordered.windows.size() == 3 &&
                  reordered.windows[0].name == "Gemini 5 小时额度" &&
                  reordered.windows[1].name == "Gemini 每周额度" &&
                  reordered.windows[2].name == "Claude / GPT 每周额度",
              "AGY orders 5h before weekly within each model family");
    }
    check(agy.quota.windows[0].used == 87.4 && agy.quota.windows[0].seconds == FIVE_HOUR_WINDOW_SECONDS &&
              agy.quota.windows[0].reset == isoTime("2026-12-04T16:30:00Z") &&
              agy.quota.windows[1].used == 100 && agy.quota.windows[1].reset == 0 &&
              agy.quota.windows[2].seconds == FIVE_HOUR_WINDOW_SECONDS,
          "AGY converts fractions to used percent and recognizes zero remaining");
    check(!parseAgyUsage(R"({"command":{"data":{"groups":[]}}})").usable(),
          "empty AGY output is unavailable");
    updateTray();
    check(codexTray.added && agyTray.added && codexTray.icon != agyTray.icon,
          "Codex and AGY register separate tray icons");
    check(agyTray.usage == 91 &&
              agyTray.tooltip == L"AGY · 剩余额度：9.0%\n下次重置：" + timestamp(agy.quota.windows[2].reset) &&
              codexTray.usage == 62.4,
          "AGY uses the lowest remaining 5h bucket across groups, independently of Codex");
    agy.quota.windows[0].used = agy.quota.windows[2].used = -1;
    updateTray();
    check(agyTray.usage == 100 && agyTray.tooltip == L"AGY · 剩余额度：0.0%\n下次重置：未提供",
          "AGY falls back to weekly when 5h data is unavailable");
    agy.quota.windows[0].used = 87.4;
    agy.quota.windows[2].used = 91;
    updateTray();
    command(ID_SETTINGS);
    SendMessageW(window, MSG_TRAY, 0, MAKELPARAM(NIN_SELECT, AGY_TRAY_ID));
    check(tab == TAB_AGY && scrollY == 0 && IsWindowVisible(window), "AGY tray action opens the AGY page");
    agy.error = L"AGY 额度查询超时";
    updateTray();
    check(agyTray.added && agyTray.usage == -1 && agy.quota.usable() &&
              agyTray.tooltip.find(L"上次剩余") != std::wstring::npos && codexTray.usage == 62.4,
          "AGY failures retain the icon and last successful quota without affecting Codex");
    removeTrayItem(codexTray);
    removeTrayItem(agyTray);
    SendMessageW(window, taskbarCreated, 0, 0);
    check(codexTray.added && agyTray.added, "tray recreation restores both providers");
    command(ID_SETTINGS);
    check(IsWindowVisible(controls[ID_TRAY_ICONS]) && settings.showTrayIcons,
          "settings has an independent tray icon switch");
    command(ID_TRAY_ICONS);
    check(!settings.showTrayIcons && !codexTray.added && !agyTray.added && !codexTray.icon && !agyTray.icon,
          "disabling tray icons removes both icons immediately");
    check(settings.tray && !IsWindowEnabled(controls[ID_TRAY]) && !canHideDashboard(),
          "no background entry disables minimize-to-background but preserves the preference");
    SendMessageW(window, taskbarCreated, 0, 0);
    SendMessageW(window, WM_THEMECHANGED, 0, 0);
    updateTray();
    check(!codexTray.added && !agyTray.added, "Explorer restart, theme change and refresh respect opt-out");
    SendMessageW(window, MSG_TRAY, 0, MAKELPARAM(NIN_SELECT, AGY_TRAY_ID));
    check(tab == TAB_SETTINGS, "late tray events ignored after hiding icons");
    command(ID_CLOSE);
    check(IsWindowVisible(window) && IsIconic(window), "closing with no bar or tray leaves a taskbar entry");
    showWindow();
    command(ID_MINIMIZE);
    check(IsWindowVisible(window) && IsIconic(window), "minimizing without a background entry uses taskbar");
    showWindow();
    command(ID_TRAY_ICONS);
    check(codexTray.added && agyTray.added && settings.tray && IsWindowEnabled(controls[ID_TRAY]),
          "turning the switch on restores both icons and the previous minimize preference");
    const auto savedPath = env(L"PATH");
    const auto savedHome = settings.home;
    const auto savedSnap = snap;
    SetEnvironmentVariableW(L"PATH", L"");
    settings.home = L"?";
    demo = false;
    snap = {};
    updateTray();
    check(!codexTray.added && agyTray.added, "AGY alone uses one tray item");
    SetEnvironmentVariableW(L"PATH", savedPath.c_str());
    settings.home = savedHome;
    snap = savedSnap;
    demo = true;
    agy.exe.clear();
    agy.quota = {};
    agy.error.clear();
    updateTray();
    check(codexTray.added && !agyTray.added, "removing AGY leaves the Codex tray item");
    // Redirect HKCU to a disposable key; never change the user's actual theme.
    {
        const std::wstring sandboxPath = L"Software\\CodexPulseTests\\tray-" +
                                         std::to_wstring(GetCurrentProcessId());
        HKEY sandbox = nullptr, personalize = nullptr;
        check(RegCreateKeyExW(HKEY_CURRENT_USER, sandboxPath.c_str(), 0, nullptr, 0, KEY_ALL_ACCESS,
                              nullptr, &sandbox, nullptr) == ERROR_SUCCESS,
              "create isolated theme registry");
        check(RegOverridePredefKey(HKEY_CURRENT_USER, sandbox) == ERROR_SUCCESS, "isolate theme settings");
        check(!taskbarUsesLightTheme(), "missing system theme keeps legacy dark-taskbar behavior");
        check(RegCreateKeyExW(HKEY_CURRENT_USER,
                              L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                              0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &personalize, nullptr) == ERROR_SUCCESS,
              "create test personalization settings");
        auto setTheme = [&](const wchar_t *name, DWORD value) {
            check(RegSetValueExW(personalize, name, 0, REG_DWORD, reinterpret_cast<const BYTE *>(&value),
                                 sizeof value) == ERROR_SUCCESS,
                  "set isolated theme preference");
        };
        for (bool lightTaskbar : {true, false, true}) {
            setTheme(L"SystemUsesLightTheme", lightTaskbar ? 1 : 0);
            setTheme(L"AppsUseLightTheme", lightTaskbar ? 0 : 1);
            settings.theme = lightTaskbar ? 2 : 1;
            check(taskbarUsesLightTheme() == lightTaskbar, "taskbar theme is independent of app mode");
            const HICON before = codexTray.icon;
            const bool wasLight = codexTray.light;
            ShowWindow(window, SW_HIDE);
            SendMessageW(window, WM_SETTINGCHANGE, 0, reinterpret_cast<LPARAM>(L"ImmersiveColorSet"));
            check(codexTray.added && codexTray.light == lightTaskbar, "hidden tray updates on theme change");
            if (wasLight != lightTaskbar)
                check(codexTray.icon != before, "theme changes invalidate the cached icon at unchanged usage");
            const HICON current = codexTray.icon;
            SendMessageW(window, WM_THEMECHANGED, 0, 0);
            check(codexTray.icon == current, "unchanged theme reuses the cached icon");
        }
        // The alternate theme notification must also redraw, without a usage refresh.
        setTheme(L"SystemUsesLightTheme", 0);
        SendMessageW(window, WM_THEMECHANGED, 0, 0);
        check(codexTray.added && !codexTray.light, "WM_THEMECHANGED refreshes the taskbar palette");
        RegCloseKey(personalize);
        check(RegOverridePredefKey(HKEY_CURRENT_USER, nullptr) == ERROR_SUCCESS, "restore real HKCU");
        RegCloseKey(sandbox);
        check(RegDeleteTreeW(HKEY_CURRENT_USER, sandboxPath.c_str()) == ERROR_SUCCESS,
              "remove isolated theme registry");
        showWindow();
        updateColors();
        updateTray();
    }
    // Floating bar uses the same values as the main page and works when that page is hidden.
    check(quotaPercent(0) == L"0%" && quotaPercent(81.5) == L"81.5%" &&
              quotaPercent(.02) == L"<0.1%" && quotaPercent(100 - 99.9) == L"0.1%" && quotaPercent(-1) == L"—",
          "rounding never confuses unavailable, exhausted and fractional quotas");
    check(shortCountdown(0, 1234) == L"未提供" && shortCountdown(1234, 1234) == L"待刷新" &&
              shortCountdown(1235, 1234) == L"1m" && shortCountdown(1234 + 7320, 1234) == L"2h 2m",
          "bar countdown handles missing, expired, imminent and normal resets");
    const auto clamped = clampBarPosition({10000, -8000}, {400, 80}, {-1920, -100, 0, 980});
    check(clamped.x == -400 && clamped.y == -100, "bar stays inside a secondary monitor work area");
    settings.theme = 1;
    updateColors();
    snap = demoSnapshot();
    command(ID_CODEX_QUOTA);
    auto data = currentBarData();
    check(data.first.status == L"演示" && data.first.primary.used == 34 && data.first.weekly.used == 62,
          "bar shows both Codex windows");
    auto previewBar = [&](const std::wstring &name, bool compact) {
        auto prefs = settings.bar;
        prefs.compact = compact;
        // Documentation uses sample values with the normal connected layout.
        auto sample = data;
        if (sample.first.status == L"演示" && sample.first.primary.valid())
            sample.first.status.clear();
        if (sample.second && sample.second->status == L"演示")
            sample.second->status.clear();
        const BarLayout bounds(compact, sample);
        const auto &grip = bounds[BarAction::Grip];
        check(grip.Width >= (compact ? 56 : 68) && grip.Height == bounds.height - BarLayout::margin * 2,
              "full-height grip includes service names");
        for (auto icon : {BarAction::Source, BarAction::SecondSource}) {
            const auto &cell = bounds[icon];
            if (cell.Width) {
                const float y = cell.Y + cell.Height / 2;
                check(bounds.hit(45, y) == BarAction::Grip && bounds.hit(cell.X + cell.Width / 2, y) == icon,
                      "only the chevron opens a menu next to each drag zone");
            }
        }
        for (float scale : {1.f, 1.25f, 1.5f, 2.f}) {
            Bitmap bitmap(static_cast<int>(bounds.width * scale), static_cast<int>(bounds.height * scale),
                          PixelFormat32bppPARGB);
            {
                Graphics g(&bitmap);
                g.Clear(Color(0, 0, 0, 0));
                g.SetSmoothingMode(SmoothingModeAntiAlias);
                g.SetPixelOffsetMode(PixelOffsetModeHalf);
                g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
                g.ScaleTransform(scale, scale);
                drawBar(g, sample, prefs, bounds, BarAction::None, BarAction::None, std::time(nullptr));
            }
            Color corner, center;
            bitmap.GetPixel(0, 0, &corner);
            bitmap.GetPixel(bitmap.GetWidth() / 2, bitmap.GetHeight() / 2, &center);
            check(corner.GetA() == 0 && center.GetA() == 255, "bar has transparent corners and readable content");
            const auto path = L"dist/preview-bar-" + name + L"-" + std::to_wstring(int(scale * 96)) + L".png";
            check(bitmap.Save(path.c_str(), &png, nullptr) == Ok, "save bar preview");
        }
    };
    previewBar(L"light", false);
    previewBar(L"compact", true);
    command(ID_APPEARANCE);
    data = currentBarData();
    previewBar(L"dark", false);
    command(ID_APPEARANCE);
    onBarAction(BarAction::Both);
    data = currentBarData();
    check(!settings.bar.visible && data.second && !data.first.agy && data.second->agy &&
              data.first.primary.used == 34 && data.first.weekly.used == 62 &&
              data.second->primary.used == 18.5 && data.second->weekly.used == 42,
          "both mode can be configured before opening and shows all four windows");
    previewBar(L"both", false);
    previewBar(L"both-compact", true);
    command(ID_APPEARANCE);
    data = currentBarData();
    previewBar(L"both-dark", false);
    command(ID_APPEARANCE);
    command(ID_SETTINGS);
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    check(IsWindowVisible(controls[ID_BAR_MODE]) && barModeLabel() == L"Codex + AGY",
          "settings shows both providers for a hidden bar");
    command(ID_BAR_SETTING);
    command(ID_TRAY_ICONS);
    check(settings.bar.visible && canHideDashboard() && IsWindowEnabled(controls[ID_TRAY]) &&
              std::wstring(minimizeLabel()) == L"最小化到悬浮栏", "minimize destination follows the active bar");
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    savePreview(L"dist/preview-settings-both.png");
    command(ID_TRAY_ICONS);
    command(ID_BAR_SETTING);
    command(ID_CODEX_QUOTA);
    snap.quota.windows[0].used = -1;
    data = currentBarData();
    check(!data.first.primary.valid() && data.first.weekly.used == 62 && data.second->primary.used == 18.5,
          "weekly-only results stay aligned with the second provider");
    previewBar(L"both-weekly-only", false);
    snap = demoSnapshot();
    demo = false;
    agy.exe.clear();
    data = currentBarData();
    check(data.first.primary.valid() && data.second->status == L"未安装" &&
              !data.second->primary.valid() && !data.second->weekly.valid(),
          "unavailable AGY does not hide or replace Codex values");
    previewBar(L"both-unavailable", false);
    agy.exe = L"agy.exe";
    agy.quota = demoAgyQuota();
    settings.online = false;
    data = currentBarData();
    check(!data.second->primary.valid() && data.second->status == L"已暂停",
          "paused AGY does not display its previous quota");
    settings.online = true;
    data = currentBarData();
    check(data.first.status.empty() && data.second->status.empty(), "connected rows show just the service name");
    agy.busy = true;
    data = currentBarData();
    check(!data.busy() && data.second->busy && !data.first.busy && data.second->status.empty(),
          "background refresh with valid data does not move the service name");
    agy.busy = false;
    agy.error = L"请求失败";
    data = currentBarData();
    check(data.second->status == L"上次采样" && data.first.status.empty(),
          "AGY refresh failure labels only the affected row");
    agy.error.clear();
    agy.exe.clear();
    agy.quota = {};
    demo = true;
    onBarAction(BarAction::Codex);
    snap.quota.windows[0].used = -1;
    data = currentBarData();
    check(data.first.primary.used == 62 && !data.first.weekly.valid(), "weekly fallback is not duplicated on the bar");
    snap.quota.windows.clear();
    data = currentBarData();
    check(!data.first.primary.valid() && !data.first.weekly.valid(), "missing quota is not shown as exhausted");
    previewBar(L"empty", false);
    snap = demoSnapshot();
    snap.quota.windows[0].used = 90.1;
    snap.quota.windows[1].used = 88.5;
    snap.quota.windows[1].reset = std::time(nullptr) - 100;
    demo = false;
    snap.cached = true;
    data = currentBarData();
    check(data.first.status == L"上次采样" && quotaTone(data.first.primary).GetValue() == colors.critical.GetValue() &&
              quotaTone(data.first.weekly).GetValue() == colors.warning.GetValue(), "cached and low quotas are labeled");
    previewBar(L"warning", false);
    snap.quota.source = "local";
    check(currentBarData().first.status == L"本地快照", "local snapshots stay labeled even during a refresh");
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    savePreview(L"dist/preview-warning.png");
    demo = true;
    snap = demoSnapshot();
    const HWND focusBefore = GetForegroundWindow();
    command(ID_BAR);
    HWND bar = nullptr;
    while ((bar = FindWindowExW(nullptr, bar, L"CodexPulse.FloatingBar.1", nullptr))) {
        if (GetWindowThreadProcessId(bar, nullptr) == GetCurrentThreadId())
            break;
    }
    check(settings.bar.visible && bar && IsWindowVisible(bar), "dashboard toggle opens a real floating bar");
    const auto style = GetWindowLongPtrW(bar, GWL_EXSTYLE);
    check((style & WS_EX_TOOLWINDOW) && (style & WS_EX_LAYERED) && (style & WS_EX_NOACTIVATE) &&
              (style & WS_EX_TOPMOST) && !GetWindow(bar, GW_OWNER), "independent layered topmost tool window");
    check(GetForegroundWindow() == focusBefore && SendMessageW(bar, WM_MOUSEACTIVATE, 0, 0) == MA_NOACTIVATE,
          "opening the bar does not steal foreground focus");
    auto barCenter = [&](BarAction action) {
        const BarLayout bounds(settings.bar.compact, currentBarData());
        const auto &cell = bounds[action];
        const float x = cell.X + cell.Width / 2, y = cell.Y + cell.Height / 2;
        check(bounds.hit(x, y) == action, "bar draws and hits the same button");
        const double scale = GetDpiForWindow(bar) / 96.;
        return MAKELPARAM(int(x * scale), int(y * scale));
    };
    auto clickBar = [&](BarAction action) {
        const auto pt = barCenter(action);
        SendMessageW(bar, WM_LBUTTONDOWN, MK_LBUTTON, pt);
        SendMessageW(bar, WM_LBUTTONUP, 0, pt);
    };
    clickBar(BarAction::Pin);
    check(!settings.bar.pinned && !(GetWindowLongPtrW(bar, GWL_EXSTYLE) & WS_EX_TOPMOST),
          "unpin clears the native topmost style");
    clickBar(BarAction::Pin);
    RECT full{}, small{};
    GetWindowRect(bar, &full);
    clickBar(BarAction::Compact);
    GetWindowRect(bar, &small);
    check(settings.bar.compact && small.right - small.left < full.right - full.left &&
              small.bottom - small.top < full.bottom - full.top, "compact mode reduces both dimensions");
    clickBar(BarAction::Compact);
    const auto grip = barCenter(BarAction::Grip);
    SendMessageW(bar, WM_LBUTTONDOWN, MK_LBUTTON, grip);
    SendMessageW(bar, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(LOWORD(grip) + 40, HIWORD(grip) + 70));
    SendMessageW(bar, WM_LBUTTONUP, 0, grip);
    check(settings.bar.position && settings.bar.position->x == full.left + 40 &&
              settings.bar.position->y == full.top + 70, "drag commits the new position on release");
    onBarAction(BarAction::Reset);
    check(!settings.bar.position, "bar reset clears the previous monitor position");
    command(ID_SETTINGS);
    command(ID_CLOSE);
    check(!IsWindowVisible(window) && IsWindowVisible(bar), "bar stays open when dashboard is hidden");
    clickBar(BarAction::Refresh);
    check(!IsWindowVisible(window) && IsWindowVisible(bar), "bar refresh does not restore dashboard");
    onBarAction(BarAction::Agy);
    check(settings.bar.mode == BarMode::Agy && currentBarData().first.primary.used == 18.5,
          "bar switches to AGY data");
    clickBar(BarAction::Weekly);
    check(tab == TAB_AGY && IsWindowVisible(window), "bar opens selected provider");
    onBarAction(BarAction::Codex);
    command(ID_STATS);
    clickBar(BarAction::Primary);
    check(tab == TAB_CODEX && codexView == 0, "bar always restores the Codex quota page");
    onBarAction(BarAction::Both);
    RECT dual{};
    GetWindowRect(bar, &dual);
    check(dual.bottom - dual.top > full.bottom - full.top && dual.right - dual.left <= full.right - full.left,
          "dual layout shows two rows with a shared set of actions");
    for (int y : {36, 92}) {
        const auto scale = GetDpiForWindow(bar) / 96.f;
        const auto name = MAKELPARAM(int(45 * scale), int(y * scale));
        SendMessageW(bar, WM_LBUTTONDOWN, MK_LBUTTON, name);
        SendMessageW(bar, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(LOWORD(name) + 30, HIWORD(name) + 35));
        SendMessageW(bar, WM_LBUTTONUP, 0, name);
        check(settings.bar.position && settings.bar.position->x == dual.left + 30 &&
                  settings.bar.position->y == dual.top + 35 && tab == TAB_CODEX,
              "dragging either provider label moves the bar without opening a menu or dashboard");
        onBarAction(BarAction::Reset);
    }
    clickBar(BarAction::SecondPrimary);
    check(tab == TAB_AGY, "second row opens AGY");
    clickBar(BarAction::Weekly);
    check(tab == TAB_CODEX && codexView == 0, "first row opens Codex");
    clickBar(BarAction::Compact);
    clickBar(BarAction::SecondWeekly);
    check(tab == TAB_AGY && settings.bar.compact, "compact mode preserves the second row and hit targets");
    clickBar(BarAction::Primary);
    check(tab == TAB_CODEX, "compact mode opens the right dashboard");
    clickBar(BarAction::Compact);
    snap.quota.windows.clear();
    agy.quota.windows.clear();
    clickBar(BarAction::Refresh);
    check(snap.quota.usable() && agy.quota.usable(), "shared refresh updates both demo samples");
    clickBar(BarAction::Hide);
    check(!settings.bar.visible && !IsWindowVisible(bar), "bar close action also resets the toggle");
    command(ID_AGY);
    command(ID_BAR);
    check(settings.bar.mode == BarMode::Both && currentBarData().second && IsWindowVisible(bar),
          "opening from another tab preserves both mode");
    clickBar(BarAction::Hide);
    command(ID_BAR_SETTING);
    check(IsWindowVisible(bar), "settings can reopen the bar");
    command(ID_TRAY_ICONS);
    command(ID_MINIMIZE);
    check(!IsWindowVisible(window) && IsWindowVisible(bar) && !codexTray.added && !agyTray.added,
          "bar alone is a usable minimized mode");
    SendMessageW(window, taskbarCreated, 0, 0);
    check(!IsWindowVisible(window) && IsWindowVisible(bar) && !codexTray.added && !agyTray.added,
          "Explorer recreation does not change bar-only mode");
    const auto foreground = GetForegroundWindow();
    demo = false;
    auto red = demoAgyQuota();
    red.windows.front().used = 99;
    QuotaAlerts testAlerts;
    notifyLowQuota(codexTray, testAlerts, red, "test");
    check(quotaTip && IsWindowVisible(quotaTip) && quotaTipText.find(L"Codex") != std::wstring::npos &&
              !codexTray.added && !IsWindowVisible(window) && foreground == GetForegroundWindow(),
          "without tray icons a low-quota notice appears without stealing focus");
    notifyLowQuota(agyTray, testAlerts, red, "test-agy");
    check(quotaTipText.find(L"AGY") != std::wstring::npos && quotaTipText.find(L"Codex") != std::wstring::npos,
          "concurrent low-quota notices stay readable together");
    SendMessageW(window, WM_TIMER, QUOTA_TIP_TIMER, 0);
    check(!quotaTip && quotaTipText.empty(), "low-quota notice dismisses on timer");
    demo = true;
    clickBar(BarAction::SecondPrimary);
    check(IsWindowVisible(window) && tab == TAB_AGY, "bar opens dashboard with tray disabled");
    command(ID_CLOSE);
    check(!IsWindowVisible(window) && IsWindowVisible(bar), "close hides to bar without a tray");
    clickBar(BarAction::Hide);
    check(IsWindowVisible(window) && IsIconic(window) && !IsWindowVisible(bar),
          "hiding the last background entry returns the app to the taskbar");
    showWindow();
    command(ID_BAR_SETTING);
    command(ID_TRAY_ICONS);
    command(ID_MINIMIZE);
    check(!IsWindowVisible(window) && IsWindowVisible(bar), "integrated minimize keeps the bar running");
    showWindow();
    command(ID_CLOSE);
    check(!IsWindowVisible(window), "integrated close collects into tray");
    showWindow();
    check(IsWindowVisible(window), "window restores after integrated close");
    DestroyWindow(window);
    check(!IsWindow(bar), "exiting the app destroys the independent bar");
    window = nullptr;
    std::cout << "PASS: " << checks << " icon, number and timer rendering checks\n";
    GdiplusShutdown(token);
    return 0;
}

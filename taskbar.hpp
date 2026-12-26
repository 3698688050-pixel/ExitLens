#pragma once
#include "core.hpp"
// Windows 11 placement adapted from TrafficMonitor/Win11TaskbarDlg.cpp
// Copyright (c) 2019 zhongyang219, Anti-996 License 1.0. See embedded licenses.
inline DWORD setting(const wchar_t *sub, const wchar_t *key, DWORD def) {
    DWORD v = 0, n = sizeof(v);
    return RegGetValueW(HKEY_CURRENT_USER, sub, key, RRF_RT_REG_DWORD, nullptr, &v, &n) == ERROR_SUCCESS
               ? v
               : def;
}
inline bool lightTheme() {
    return setting(L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                   L"SystemUsesLightTheme", 1) != 0;
}
inline int dp(int x, UINT dpi) { return MulDiv(x, dpi, 96); }
inline LOGFONTW systemMessageFont(UINT dpi) {
    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof(ncm);
    if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0, dpi) &&
        !SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0)) {
        LOGFONTW fallback{};
        fallback.lfHeight = -dp(12, dpi);
        fallback.lfWeight = FW_NORMAL;
        fallback.lfCharSet = DEFAULT_CHARSET;
        fallback.lfQuality = CLEARTYPE_QUALITY;
        lstrcpynW(fallback.lfFaceName, L"Microsoft YaHei UI", LF_FACESIZE);
        return fallback;
    }
    return ncm.lfMessageFont;
}
inline HFONT createUiFont(UINT dpi, int px = 0, int weight = 0, BYTE quality = 0) {
    LOGFONTW lf = systemMessageFont(dpi);
    if (px > 0)
        lf.lfHeight = -px;
    if (weight > 0)
        lf.lfWeight = weight;
    if (quality > 0)
        lf.lfQuality = quality;
    return CreateFontIndirectW(&lf);
}
inline void applyDialogFont(HWND w) {
    UINT dpi = GetDpiForWindow(w);
    if (!dpi)
        dpi = 96;
    HFONT f = createUiFont(dpi);
    if (!f)
        return;
    auto old = (HFONT)GetPropW(w, L"ExitLensFont");
    SendMessageW(w, WM_SETFONT, (WPARAM)f, TRUE);
    EnumChildWindows(
        w,
        [](HWND child, LPARAM lp) -> BOOL {
            SendMessageW(child, WM_SETFONT, (WPARAM)lp, TRUE);
            return TRUE;
        },
        (LPARAM)f);
    SetPropW(w, L"ExitLensFont", f);
    if (old)
        DeleteObject(old);
}
inline void releaseDialogFont(HWND w) {
    auto old = (HFONT)RemovePropW(w, L"ExitLensFont");
    if (old)
        DeleteObject(old);
}
inline RECT alignBar(const RECT &bar, const RECT &start, const RECT &notify, bool left, int width, int height,
                     UINT dpi) {
    const int gap = dp(8, dpi);
    int buttons = start.bottom - start.top;
    if (buttons < height || buttons > bar.bottom - bar.top)
        buttons = bar.bottom - bar.top;
    int y = bar.bottom - buttons + (buttons - height) / 2;
    int x = bar.left + gap;
    if (left) {
        if (!IsRectEmpty(&start) && start.left >= bar.left && start.left < bar.right) {
            int available = start.left - gap - x;
            if (available < min(width, dp(196, dpi)))
                y = bar.top - height - dp(3, dpi);
            else
                width = min(width, available);
        }
    } else {
        int edge = notify.left > bar.left ? notify.left : bar.right - dp(260, dpi);
        x = max<int>(bar.left, edge - width - gap);
    }
    return {x, y, x + width, y + height};
}
inline RECT barArea(bool left, int width, int height, UINT dpi) {
    HWND task = FindWindowW(L"Shell_TrayWnd", nullptr);
    RECT bar{}, notify{}, start{};
    if (!task || !GetWindowRect(task, &bar) || !IsWindowVisible(task))
        return {};
    GetWindowRect(FindWindowExW(task, nullptr, L"TrayNotifyWnd", nullptr), &notify);
    GetWindowRect(FindWindowExW(task, nullptr, L"Start", nullptr), &start);
    MONITORINFO mi{sizeof(mi)};
    GetMonitorInfoW(MonitorFromWindow(task, MONITOR_DEFAULTTOPRIMARY), &mi);
    RECT visible{};
    IntersectRect(&visible, &mi.rcMonitor, &bar);
    if (visible.bottom - visible.top < height)
        return {};
    RECT area = alignBar(bar, start, notify, left, width, height, dpi);
    if (area.top < bar.top && bar.top == mi.rcMonitor.top)
        OffsetRect(&area, 0, bar.bottom + dp(3, dpi) - area.top);
    return area;
}
inline wstring placeName(const Meta &m) {
    static const pair<const char *, const wchar_t *> countries[] = {
        {"US", L"美国"},   {"JP", L"日本"},     {"SG", L"新加坡"},   {"HK", L"香港"}, {"TW", L"台湾"},
        {"CN", L"中国"},   {"KR", L"韩国"},     {"GB", L"英国"},     {"DE", L"德国"}, {"NL", L"荷兰"},
        {"FR", L"法国"},   {"CA", L"加拿大"},   {"AU", L"澳大利亚"}, {"IN", L"印度"}, {"RU", L"俄罗斯"},
        {"TR", L"土耳其"}, {"MY", L"马来西亚"}, {"TH", L"泰国"},     {"VN", L"越南"}, {"PH", L"菲律宾"},
        {"MO", L"澳门"}};
    wstring country = wide(m.cc.empty() ? m.country : m.cc);
    for (auto &[code, name] : countries)
        if (code == m.cc)
            country = name;
    if (country.empty())
        return L"位置未知";
    wstring city = wide(m.city);
    if (city == L"Los Angeles")
        city = L"洛杉矶";
    if (city == L"Tokyo")
        city = L"东京";
    if (city == L"New York")
        city = L"纽约";
    if (city == L"San Jose")
        city = L"圣何塞";
    if (city == L"Incheon")
        city = L"仁川";
    if (city == L"Shibuya City" || city == L"Shibuya")
        city = L"涩谷";
    if (city == L"Osaka")
        city = L"大阪";
    if (city == L"Seoul")
        city = L"首尔";
    if (city == L"Singapore")
        city = L"新加坡";
    if (!city.empty() && city != country && m.city != m.country)
        country += L" · " + city;
    return country;
}
inline wstring riskText(const Meta &m) {
    if (m.risk < 0) return L"未知";
    return currentRisk(m) < 0 ? L"已过期（上次 " + to_wstring(m.risk) + L"/100）" : to_wstring(m.risk) + L"/100";
}
inline const char *flagData(const string &code) {
    if (code.size() != 2)
        return nullptr;
    auto res = FindResourceW(nullptr, MAKEINTRESOURCEW(205), RT_RCDATA);
    const char *data = (const char *)LockResource(LoadResource(nullptr, res));
    constexpr size_t stride = 2 + 32 * 24 * 3;
    if (data)
        for (size_t i = 0; i + stride <= SizeofResource(nullptr, res); i += stride)
            if (data[i] == code[0] && data[i + 1] == code[1])
                return data + i + 2;
    return nullptr;
}
inline COLORREF delayColor(int ms, bool light) {
    if (ms == DelayOffline)
        return light ? RGB(202, 28, 42) : RGB(255, 83, 90);
    if (ms == DelayUnknown)
        return light ? RGB(86, 98, 110) : RGB(167, 179, 193);
    if (ms < 200)
        return light ? RGB(0, 122, 56) : RGB(59, 232, 125);
    return light ? RGB(145, 105, 0) : RGB(255, 218, 50);
}
struct Capsule {
    const char *flag = nullptr;
    bool light = true;
    UINT dpi = 96;
    HFONT font = nullptr;
    int width = 0, height = 0;
    wstring label, delay;
    int ms = DelayUnknown, delayWidth = 0;
    int state = 0;
    void format(const Result &r, const Config &cfg) {
        state = 0;
        flag = nullptr;
        ms = r.ms;
        delay = delayText(ms);
        if (ms == DelayUnknown && r.ip.empty())
            delay.clear();
        if (r.checking) {
            label = L"正在核对出口…";
            return;
        }
        if (r.ip.empty()) {
            label = r.error.empty() ? L"正在连接 Clash…" : wide(r.error);
            if (const auto at = label.find(L'（'); at != wstring::npos)
                label.resize(at);
            if (!r.error.empty())
                delay.clear();
            if (ms == DelayOffline)
                delay = delayText(ms);
            return;
        }
        const int score = cfg.lookup ? currentRisk(r.meta) : -1;
        bool forbidden = cfg.denied(r.ip), high = score >= cfg.threshold;
        if (cfg.lookup)
            flag = flagData(r.meta.cc);
        state = (forbidden || high) ? 3 : (score < 0 ? 2 : 1);
        label = forbidden ? L"名单命中  " : high ? L"高风险  " : L"";
        label += wide(r.ip);
        if (cfg.lookup) {
            label += L"   " + placeName(r.meta) + L"   " +
                     (r.meta.kind.empty() ? wstring(L"类型未知") : wide(r.meta.kind));
            if (score < 0)
                label += r.meta.risk >= 0 ? L"   评分已过期" : L"   风险未知";
            else
                label += L"   风险 " + to_wstring(r.meta.risk);
        }
    }
    void measure(HDC dc, UINT scale) {
        if (!font || scale != dpi) {
            if (font)
                DeleteObject(font);
            dpi = scale;
            // Match the system UI font family and weight; keep grayscale AA so layered alpha stays clean.
            font = createUiFont(dpi, dp(13, dpi), 0, ANTIALIASED_QUALITY);
        }
        auto old = SelectObject(dc, font);
        SIZE size{};
        GetTextExtentPoint32W(dc, label.c_str(), int(label.size()), &size);
        SIZE suffix{};
        GetTextExtentPoint32W(dc, delay.c_str(), int(delay.size()), &suffix);
        delayWidth = delay.empty() ? 0 : suffix.cx + dp(2, dpi);
        SelectObject(dc, old);
        width = clamp<int>(size.cx + dp(flag ? 43 : 21, dpi) + delayWidth + (delay.empty() ? 0 : dp(11, dpi)),
                           dp(125, dpi), dp(500, dpi));
        height = dp(28, dpi);
    }
    void layout(HWND w, bool left, bool force = false) {
        HWND bar = FindWindowW(L"Shell_TrayWnd", nullptr);
        UINT scale = bar ? GetDpiForWindow(bar) : 96;
        if (!scale)
            scale = 96;
        if (!font || scale != dpi)
            force = true;
        if (force) {
            HDC dc = GetDC(w);
            measure(dc, scale);
            ReleaseDC(w, dc);
        }
        RECT area = barArea(left, width, height, dpi), old{};
        GetWindowRect(w, &old);
        if (IsRectEmpty(&area)) {
            if (IsWindowVisible(w))
                ShowWindow(w, SW_HIDE);
            return;
        }
        bool changed = force || !EqualRect(&old, &area) || !IsWindowVisible(w);
        if (changed && !render(w, area))
            return;
        if (changed || GetForegroundWindow() == bar)
            SetWindowPos(w, HWND_TOPMOST, 0, 0, 0, 0,
                         SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
    // Draw white text on black to get a grayscale coverage mask. Convert the
    // mask to premultiplied BGRA for UpdateLayeredWindow. Flags keep their RGB.
    void draw(HDC mem, RGBQUAD *pixels, int span) {
        auto f = SelectObject(mem, font);
        RECT rc{0, 0, span, height};
        PatBlt(mem, 0, 0, span, height, BLACKNESS);
        auto pen = SelectObject(mem, GetStockObject(NULL_PEN));
        auto brush = SelectObject(mem, GetStockObject(DC_BRUSH));
        COLORREF colors[] = {RGB(126, 144, 164), RGB(17, 179, 131), RGB(230, 154, 26), RGB(239, 71, 76)};
        SetDCBrushColor(mem, colors[state]);
        int d = dp(9, dpi), x = 0, y = (height - d) / 2;
        Ellipse(mem, x, y, x + d, y + d);
        SetBkMode(mem, TRANSPARENT);
        SetTextColor(mem, RGB(255, 255, 255));
        rc.left = dp(15, dpi);
        rc.right -= dp(3, dpi);
        RECT flagRect{};
        if (flag) {
            int top = (height - dp(12, dpi)) / 2;
            flagRect = {rc.left, top, rc.left + dp(16, dpi), top + dp(12, dpi)};
            BITMAPINFO info{};
            auto &h = info.bmiHeader;
            h.biSize = sizeof(h);
            h.biWidth = 32;
            h.biHeight = -24;
            h.biPlanes = 1;
            h.biBitCount = 24;
            SetStretchBltMode(mem, HALFTONE);
            SetBrushOrgEx(mem, 0, 0, nullptr);
            StretchDIBits(mem, rc.left, (height - dp(12, dpi)) / 2, dp(16, dpi), dp(12, dpi), 0, 0, 32, 24,
                          flag, &info, DIB_RGB_COLORS, SRCCOPY);
            rc.left += dp(22, dpi);
        }
        // Reserve the right edge for latency even when the location is truncated.
        RECT suffix = rc;
        suffix.left = suffix.right - delayWidth;
        if (!delay.empty()) {
            rc.right = suffix.left - dp(9, dpi);
            DrawTextW(mem, delay.c_str(), -1, &suffix, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_RIGHT);
        }
        DrawTextW(mem, label.c_str(), -1, &rc, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
        GdiFlush();
        COLORREF base = light ? RGB(15, 24, 36) : RGB(250, 251, 255);
        COLORREF tint = delayColor(ms, light);
        for (int j = 0; j < height; j++)
            for (int i = 0; i < span; i++) {
                auto &px = pixels[j * span + i];
                if (i >= rc.left) {
                    COLORREF fg = i >= suffix.left ? tint : base;
                    unsigned a = px.rgbGreen;
                    px.rgbBlue = (GetBValue(fg) * a + 127) / 255;
                    px.rgbGreen = (GetGValue(fg) * a + 127) / 255;
                    px.rgbRed = (GetRValue(fg) * a + 127) / 255;
                    px.rgbReserved = a;
                } else {
                    bool inside = flag && i >= flagRect.left && i < flagRect.right && j >= flagRect.top &&
                                  j < flagRect.bottom;
                    px.rgbReserved = (inside || px.rgbBlue || px.rgbGreen || px.rgbRed) ? 255 : 0;
                }
            }
        SelectObject(mem, pen);
        SelectObject(mem, brush);
        SelectObject(mem, f);
    }
    bool render(HWND w, const RECT &area) {
        SIZE size{area.right - area.left, area.bottom - area.top};
        POINT dest{area.left, area.top}, src{};
        BITMAPINFO info{};
        auto &h = info.bmiHeader;
        h.biSize = sizeof(h);
        h.biWidth = size.cx;
        h.biHeight = -size.cy;
        h.biPlanes = 1;
        h.biBitCount = 32;
        auto mem = CreateCompatibleDC(nullptr);
        void *data = nullptr;
        HBITMAP img = CreateDIBSection(mem, &info, DIB_RGB_COLORS, &data, nullptr, 0);
        if (!img) {
            DeleteDC(mem);
            return false;
        }
        auto prev = SelectObject(mem, img);
        draw(mem, static_cast<RGBQUAD *>(data), size.cx);
        BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        BOOL ok = UpdateLayeredWindow(w, nullptr, &dest, &size, mem, &src, 0, &blend, ULW_ALPHA);
        SelectObject(mem, prev);
        DeleteObject(img);
        DeleteDC(mem);
        return ok;
    }
};

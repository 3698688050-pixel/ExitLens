#pragma once
#include "taskbar.hpp"

// The alert is opaque black with white text. Flags retain their original BGR pixels.
namespace banner {
constexpr int W = 480, H = 48, moreH = 192;
constexpr int Info = 1020, Log = 1021, Retry = 1022;
constexpr COLORREF gray(int v) { return RGB(v, v, v); }
struct View {
    Result before, after;
    int flags = 0;
    bool busy = false, expanded = false;
    wstring history, detail, live;
    void update(const Result &last, const Result &now, int fired, const wstring &stamp) {
        if (fired) {
            // IP data arrives before the reputation lookup. Keep both facts in one alert.
            bool enrich = flags && !now.ip.empty() && after.ip == now.ip && !(fired & CHANGED);
            if (!enrich) {
                before = last;
                flags = 0;
            }
            flags |= fired;
            after = now;
            wstring row = stamp + L"     ";
            if (fired & CHANGED)
                row += wide(last.ip) + L" → ";
            row += wide(now.ip);
            if (fired & FORBIDDEN)
                row += L"    命中公司禁用名单";
            if (fired & RISK)
                row += L"    高风险 " + riskText(now.meta);
            if (fired & LOST)
                row += L"连续 3 次无法确认出口    " + wide(now.error);
            history = row + L"\r\n" + history.substr(0, 4096);
        } else if (!now.ip.empty() && now.ip == after.ip && !now.meta.cc.empty()) {
            after.meta.cc = now.meta.cc;
        }
        busy = now.checking;
        if (!now.checking)
            live = wide(now.ip);
    }
    wstring reason() const {
        if (flags & LOST)
            return live.empty() ? L"连续 3 次无法确认出口" : L"出口已恢复";
        if (flags & FORBIDDEN)
            return flags & RISK ? L"公司禁用  ·  高风险" : L"命中公司禁用名单";
        if (flags & RISK)
            return L"高风险  " + riskText(after.meta);
        return L"出口 IP 已变化";
    }
    wstring summary() const {
        wstring s = reason();
        if (flags & CHANGED)
            s += L"  " + wide(before.ip) + L" →";
        if (!after.ip.empty())
            s += L"  " + wide(after.ip);
        if (flags & LOST)
            s += L"  " + (live.empty() ? wide(after.error) : live);
        return s;
    }
};
inline void outline(HDC dc, RECT r, int tone) {
    auto previous = SetDCBrushColor(dc, gray(tone));
    FrameRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
    SetDCBrushColor(dc, previous);
}
inline void dot(HDC dc, RECT r, int tone) {
    auto p = SelectObject(dc, GetStockObject(NULL_PEN));
    auto b = SelectObject(dc, GetStockObject(DC_BRUSH));
    auto previous = SetDCBrushColor(dc, gray(tone));
    Ellipse(dc, r.left, r.top, r.right, r.bottom);
    SetDCBrushColor(dc, previous);
    SelectObject(dc, p);
    SelectObject(dc, b);
}
inline void line(HDC dc, int x, int y, int x2, int y2, int tone, int stroke) {
    HPEN pen = CreatePen(PS_SOLID, stroke, gray(tone));
    auto prev = SelectObject(dc, pen);
    MoveToEx(dc, x, y, nullptr);
    LineTo(dc, x2, y2);
    SelectObject(dc, prev);
    DeleteObject(pen);
}
inline void label(HDC dc, const wstring &s, RECT r, UINT dpi, int size, int weight = 0) {
    if (s.empty())
        return;
    HFONT font = nullptr;
    HGDIOBJ prev = nullptr;
    SIZE extent{};
    for (int px = dp(size, dpi); px > 0; --px) {
        font = createUiFont(dpi, px, weight);
        prev = SelectObject(dc, font);
        GetTextExtentPoint32W(dc, s.c_str(), int(s.size()), &extent);
        if (extent.cx <= r.right - r.left || px <= dp(12, dpi))
            break;
        SelectObject(dc, prev);
        DeleteObject(font);
    }
    SetBkMode(dc, OPAQUE);
    SetBkColor(dc, gray(0));
    SetTextColor(dc, gray(255));
    DrawTextW(dc, s.c_str(), -1, &r, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
    SelectObject(dc, prev);
    DeleteObject(font);
}
inline void flag(HDC dc, const string &cc, int x, int y, UINT dpi) {
    const auto *src = flagData(cc);
    if (!src) {
        int r = dp(5, dpi);
        outline(dc, {x + dp(10, dpi) - r, y - r, x + dp(10, dpi) + r, y + r}, 156);
        return;
    }
    BITMAPINFO info{};
    auto &h = info.bmiHeader;
    h.biSize = sizeof(h);
    h.biWidth = 32;
    h.biHeight = -24;
    h.biPlanes = 1;
    h.biBitCount = 24;
    int fw = dp(20, dpi), fh = dp(15, dpi);
    SetStretchBltMode(dc, HALFTONE);
    SetBrushOrgEx(dc, 0, 0, nullptr);
    StretchDIBits(dc, x, y - fh / 2, fw, fh, 0, 0, 32, 24, src, &info, DIB_RGB_COLORS, SRCCOPY);
}
inline RECT area(int id, UINT dpi) {
    int l = 0, r = W;
    if (id == Info) {
        l = 6;
        r = 382;
    } else if (id == Retry) {
        l = 382;
        r = 416;
    } else if (id == IDOK) {
        l = 416;
        r = 474;
    }
    return {dp(l, dpi), dp(4, dpi), dp(r, dpi), dp(H - 4, dpi)};
}
inline void frame(HDC dc, int width, int height, UINT dpi) {
    RECT r{0, 0, width, height};
    FillRect(dc, &r, (HBRUSH)GetStockObject(BLACK_BRUSH));
    if (height > dp(H, dpi))
        line(dc, dp(14, dpi), dp(H, dpi), width - dp(14, dpi), dp(H, dpi), 54, 1);
}
inline void control(HDC dc, const View &view, int id, RECT r, UINT dpi, UINT state = 0) {
    auto u = [&](int n) { return dp(n, dpi); };
    int y = (r.top + r.bottom) / 2, x = (r.left + r.right) / 2, stroke = max(1, MulDiv(15, dpi, 960));
    bool focus = (state & ODS_FOCUS) && !(state & ODS_NOFOCUSRECT), down = state & ODS_SELECTED;
    FillRect(dc, &r, (HBRUSH)GetStockObject(BLACK_BRUSH));
    if (id == IDOK) {
        InflateRect(&r, -u(1), -u(5));
        outline(dc, r, focus || down ? 255 : 160);
        if (down)
            OffsetRect(&r, 0, u(1));
        label(dc, L"确认", r, dpi, 13);
        return;
    }
    if (focus)
        outline(dc, r, 100);
    if (id == Retry) {
        int v = u(6), tone = view.busy ? 124 : down ? 170 : 255;
        if (view.busy) {
            for (int i = -1; i <= 1; i++)
                dot(dc, {x + i * u(5) - u(1), y - u(1), x + i * u(5) + u(1) + 1, y + u(1) + 1}, tone);
            return;
        }
        auto pen = CreatePen(PS_SOLID, stroke, gray(tone));
        auto prior = SelectObject(dc, pen);
        Arc(dc, x - v, y - v, x + v + 1, y + v + 1, x + v, y - v, x + v, y + u(2));
        SelectObject(dc, prior);
        DeleteObject(pen);
        line(dc, x + u(5), y - u(8), x + u(5), y - u(3), tone, stroke);
        line(dc, x, y - u(3), x + u(6), y - u(3), tone, stroke);
        return;
    }
    int left = r.left;
    line(dc, r.right - u(1), y - u(12), r.right - u(1), y + u(12), 65, 1);
    const bool special = view.flags & (FORBIDDEN | RISK | LOST);
    if (special) {
        RECT badge{left + u(8), y - u(12), left + u(178), y + u(12)};
        outline(dc, badge, 114);
        label(dc, view.reason(), badge, dpi, 13);
        wstring value = wide(view.after.ip);
        if (view.flags & LOST)
            value = view.live.empty() ? L"请检查代理连接" : view.live;
        int valueLeft = left + u(188);
        if (!(view.flags & LOST) && flagData(view.after.meta.cc)) {
            flag(dc, view.after.meta.cc, valueLeft, y, dpi);
            valueLeft += u(26);
        }
        label(dc, value, {valueLeft, r.top, r.right - u(8), r.bottom}, dpi, 15);
        return;
    }
    dot(dc, {left + u(9), y - u(3), left + u(16), y + u(4)}, 255);
    flag(dc, view.before.meta.cc, left + u(26), y, dpi);
    label(dc, wide(view.before.ip), {left + u(52), r.top, left + u(182), r.bottom}, dpi, 15);
    int mid = left + u(196);
    line(dc, mid - u(7), y, mid + u(7), y, 255, stroke);
    line(dc, mid + u(2), y - u(5), mid + u(7), y, 255, stroke);
    line(dc, mid + u(2), y + u(5), mid + u(7), y, 255, stroke);
    flag(dc, view.after.meta.cc, left + u(210), y, dpi);
    label(dc, wide(view.after.ip), {left + u(236), r.top, r.right - u(8), r.bottom}, dpi, 15);
}
inline void compose(HDC dc, const View &v, UINT dpi) {
    frame(dc, dp(W, dpi), dp(H, dpi), dpi);
    for (int id : {Info, Retry, IDOK})
        control(dc, v, id, area(id, dpi), dpi);
}
} // namespace banner

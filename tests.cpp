// Exercise the real dialog procedure in a hidden window, with no worker thread or network.
#include "main.cpp"
#include <iostream>
#include <fstream>
static bool bannerPreview(const banner::View &view, UINT dpi, const char *file) {
    int width = dp(banner::W, dpi), height = dp(banner::H, dpi);
    BITMAPINFO info{};
    auto &h = info.bmiHeader;
    h.biSize = sizeof(h);
    h.biWidth = width;
    h.biHeight = -height;
    h.biPlanes = 1;
    h.biBitCount = 32;
    HDC dc = CreateCompatibleDC(nullptr);
    void *data = nullptr;
    auto image = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &data, nullptr, 0);
    if (!image)
        return false;
    auto previous = SelectObject(dc, image);
    banner::compose(dc, view, dpi);
    GdiFlush();
    int black = 0, lit = 0, colors = 0, oldFlag = 0, newFlag = 0, oldWhite = 0, newWhite = 0;
    bool edgesBlack = true;
    const bool normal = !(view.flags & (FORBIDDEN | RISK | LOST));
    auto pixels = (RGBQUAD *)data;
    for (int i = 0; i < width * height; i++) {
        auto p = pixels[i];
        int x = i % width, y = i / width;
        if (p.rgbBlue != p.rgbRed || p.rgbBlue != p.rgbGreen) {
            colors++;
            if (x >= dp(32, dpi) && x < dp(52, dpi))
                oldFlag++;
            if (x >= dp(216, dpi) && x < dp(236, dpi))
                newFlag++;
        }
        if (p.rgbRed == 255 && p.rgbGreen == 255 && p.rgbBlue == 255) {
            if (x >= dp(58, dpi) && x < dp(188, dpi))
                oldWhite++;
            if (x >= dp(242, dpi) && x < dp(374, dpi))
                newWhite++;
        }
        if (p.rgbRed == 0 && p.rgbBlue == 0 && p.rgbGreen == 0)
            black++;
        else if (!x || !y || x == width - 1 || y == height - 1)
            edgesBlack = false;
        if (p.rgbRed > 220)
            lit++;
    }
    ofstream out(file, ios::binary);
    BITMAPFILEHEADER bf{};
    bf.bfType = 0x4d42;
    bf.bfOffBits = sizeof(bf) + sizeof(h);
    bf.bfSize = bf.bfOffBits + width * height * 4;
    out.write((char *)&bf, sizeof(bf));
    out.write((char *)&h, sizeof(h));
    out.write((char *)data, width * height * 4);
    SelectObject(dc, previous);
    DeleteObject(image);
    DeleteDC(dc);
    bool flagsOk = normal ? (oldFlag > 5 && newFlag > 5 && oldWhite > 5 && newWhite > 5)
                          : ((view.flags & LOST) ? true : colors > 5);
    return out.good() && black > width * height / 2 && lit > 40 && edgesBlack && flagsOk;
}
static bool opaqueRectangle(HWND w) {
    RECT r{};
    GetClientRect(w, &r);
    auto actual = CreateRectRgn(0, 0, 0, 0);
    auto expected = CreateRectRgnIndirect(&r);
    bool ok = GetWindowRgn(w, actual) == SIMPLEREGION && EqualRgn(actual, expected) &&
              !(GetWindowLongPtrW(w, GWL_EXSTYLE) & (WS_EX_LAYERED | WS_EX_TRANSPARENT));
    DeleteObject(actual);
    DeleteObject(expected);
    return ok;
}
static bool preview(bool light, int ms = 128, const char *path = nullptr, bool narrow = false) {
    Capsule p;
    p.light = light;
    Config cfg;
    Result r;
    r.ip = "203.0.113.8";
    r.ms = ms;
    r.meta = {"US", "United States", "Los Angeles", "Residential", 20};
    r.meta.kind = "住宅";
    if (!light) {
        r.meta = {"JP", "Japan", "Tokyo", "机房", 20};
        r.meta.riskTs = epochNow(); // Show a fresh score in dark mode and an undated one in light mode.
    }
    p.format(r, cfg);
    HDC dc = CreateCompatibleDC(nullptr);
    p.measure(dc, 192);
    if (narrow)
        p.width = dp(208, p.dpi);
    BITMAPINFO bmi{};
    auto &h = bmi.bmiHeader;
    h.biSize = sizeof(h);
    h.biWidth = p.width;
    h.biHeight = -p.height;
    h.biPlanes = 1;
    h.biBitCount = 32;
    void *pixels = nullptr;
    HBITMAP bmp = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &pixels, nullptr, 0);
    if (!bmp)
        return false;
    auto old = SelectObject(dc, bmp);
    auto data = static_cast<RGBQUAD *>(pixels);
    p.draw(dc, data, p.width);
    int clear = 0, solid = 0, smoothed = 0, tinted = 0;
    auto target = delayColor(ms, light);
    for (int i = 0; i < p.width * p.height; i++) {
        auto &px = data[i];
        int a = px.rgbReserved;
        if (px.rgbBlue > a || px.rgbRed > a || px.rgbGreen > a)
            return false;
        if (i % p.width >= p.width - dp(3, p.dpi) - p.delayWidth && a > 120) {
            if (px.rgbRed != (GetRValue(target) * a + 127) / 255 ||
                px.rgbGreen != (GetGValue(target) * a + 127) / 255 ||
                px.rgbBlue != (GetBValue(target) * a + 127) / 255)
                return false;
            ++tinted;
        }
        if (!a)
            clear++;
        else if (a == 255)
            solid++;
        else
            smoothed++;
        // Composite against an example taskbar for the preview only.
        int bg = (light ? 235 : 0) * (255 - a) / 255;
        px.rgbRed += bg;
        px.rgbBlue += bg;
        px.rgbGreen += bg;
    }
    if (data[0].rgbReserved || clear < p.width * p.height / 2 || solid < 100 || smoothed < 100 || tinted < 40)
        return false;
    ofstream out(path ? path : (light ? "out/light.bmp" : "out/dark.bmp"), ios::binary);
    BITMAPFILEHEADER file{};
    file.bfType = 0x4d42;
    file.bfOffBits = sizeof(file) + sizeof(h);
    file.bfSize = file.bfOffBits + p.width * p.height * 4;
    out.write((char *)&file, sizeof(file));
    out.write((char *)&h, sizeof(h));
    out.write((char *)pixels, p.width * p.height * 4);
    SelectObject(dc, old);
    DeleteObject(bmp);
    DeleteObject(p.font);
    DeleteDC(dc);
    return out.good();
}
static int passed = 0;
#define CHECK(x)                                                                                             \
    do {                                                                                                     \
        if (!(x)) {                                                                                          \
            cerr << "Failed at " << __LINE__ << " " << #x << endl;                                           \
            return 1;                                                                                        \
        }                                                                                                    \
        ++passed;                                                                                            \
    } while (0)
namespace fixture {
static int lookups, fallbacks, writes;
static HANDLE started, resumeQuery;
static Meta timedOut(const Clash &, const string &, const Allowed &) {
    ++lookups;
    throw runtime_error("timeout");
}
static Meta incomplete(const Clash &, const string &, const Allowed &) {
    ++lookups;
    return {"JP", "Japan", "Tokyo", "未知", -1, "ProxyCheck", epochNow()};
}
static Meta scoreOnly(const Clash &, const string &, const Allowed &) {
    ++lookups;
    return {"", "", "", "未知", 98, "ProxyCheck", 0, epochNow()};
}
static Meta slow(const Clash &, const string &, const Allowed &) {
    ++lookups;
    SetEvent(started);
    WaitForSingleObject(resumeQuery, 3000);
    throw runtime_error("timeout");
}
static bool geo(const Clash &, const string &, Meta &out, string &, const Allowed &) {
    ++fallbacks;
    out = {"US", "USA", "", "", -1, "offline", epochNow()};
    return true;
}
static bool save(const map<string, Meta> &) { ++writes; return true; }
static void setup(Worker &w) {
    lookups = fallbacks = writes = 0;
    w.query = timedOut;
    w.locate = geo;
    w.persist = save;
}
static int regressions() {
    auto now = epochNow();
    Meta old{"JP", "Japan", "Tokyo", "住宅", 12, "ProxyCheck", now - 7*3600, now - 7*3600};
    CHECK(currentRisk(old, old.riskTs + MetaFreshSeconds - 1) == 12);
    CHECK(currentRisk(old, old.riskTs + MetaFreshSeconds) == -1);
    CHECK(currentRisk(old, old.riskTs - 1) == -1);
    Meta legacy = old;
    legacy.ts = now;
    legacy.riskTs = 0;
    CHECK(currentRisk(legacy) < 0 && needMetaRefresh(now, true, legacy, false));
    Config c;
    CHECK(!c.fallback && !c.diskCache);
    Result r;
    r.ip = "192.0.2.34";
    r.node = "A";
    r.group = "test";
    r.verifiedAt = now;
    for (bool partial : {false, true}) {
        Worker w;
        setup(w);
        if (partial) w.query = incomplete;
        w.cache[r.ip] = old;
        w.verified(0, {}, r, false);
        CHECK(w.pending && w.results.size() == 1);
        auto job = *w.pending;
        w.pending.reset();
        w.enrich(job);
        CHECK(lookups == 1 && !fallbacks && !writes && w.results.size() == 2);
        const auto &out = w.results.back().second;
        CHECK(out.metadataOnly && out.verifiedAt == now && !out.metaError.empty());
        CHECK(out.meta.riskTs == old.riskTs && currentRisk(out.meta) < 0);
        CHECK(w.pending && w.pending->due > Clock::now());
        CHECK(needMetaRefresh(now, true, out.meta, false));
        Capsule bar;
        bar.format(out, c);
        CHECK(bar.state == 2 && bar.label.find(L"评分已过期") != wstring::npos);
    }
    r.meta = old;
    r.meta.risk = 99;
    Monitor monitor;
    CHECK(monitor.update(r, c) == 0);
    r.meta.riskTs = now;
    CHECK(monitor.update(r, c) == RISK);
    r.meta = {};
    {
        Worker w;
        setup(w);
        w.cfg.diskCache = w.cfg.fallback = true;
        w.verified(0, {}, r, false);
        auto job = *w.pending;
        Config off;
        off.lookup = off.high = false;
        w.configure(off);
        w.enrich(job);
        w.verified(0, {}, r, true);
        CHECK(!lookups && !fallbacks && !writes && !w.pending && w.results.empty());
    }
    for (bool disable : {true, false}) {
        Worker w;
        setup(w);
        w.cfg.diskCache = w.cfg.fallback = true;
        w.query = slow;
        started = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        resumeQuery = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        CHECK(started && resumeQuery);
        w.verified(0, {}, r, false);
        jthread thread([&](stop_token token){ w.runMetadata(token); });
        CHECK(WaitForSingleObject(started, 2000) == WAIT_OBJECT_0);
        auto begin = Clock::now();
        if (disable) {
            Config off;
            off.lookup = off.high = false;
            w.configure(off);
        } else {
            Result checking;
            checking.checking = true;
            checking.node = "B";
            w.publish(0, checking);
        }
        auto elapsed = Clock::now() - begin;
        SetEvent(resumeQuery);
        thread.request_stop();
        thread.join();
        CloseHandle(started);
        CloseHandle(resumeQuery);
        CHECK(elapsed < 1s);
        CHECK(lookups == 1 && !fallbacks && !writes && w.cache.empty() && !w.pending);
        CHECK(disable ? w.results.empty() : w.results.back().second.node == "B");
    }
    {
        Worker w;
        setup(w);
        w.cfg.diskCache = w.cfg.fallback = true;
        w.verified(0, {}, r, false);
        w.enrich(*w.pending);
        CHECK(lookups == 1 && fallbacks == 1 && writes == 1);
        CHECK(w.cache.at(r.ip).cc == "US" && currentRisk(w.cache.at(r.ip)) < 0);
    }
    {
        Worker w;
        setup(w);
        w.cfg.fallback = true;
        w.query = scoreOnly;
        w.verified(0, {}, r, true);
        auto job = *w.pending;
        w.pending.reset();
        w.enrich(job);
        CHECK(w.results.size() == 3 && lookups == 1 && fallbacks == 1 && !writes);
        CHECK(currentRisk(w.results[1].second.meta) == 98 && w.results[1].second.meta.cc.empty());
        CHECK(w.results.back().second.meta.cc == "US" && w.results.back().second.metaError.empty());
        Monitor high;
        CHECK(high.update(w.results[1].second, c) == RISK && high.update(w.results.back().second, c) == 0);
    }
    return 0;
}
}
int main() {
    if (fixture::regressions()) return 1;
    Config c;
    CHECK(c.left);
    RECT bar{0, 1032, 1920, 1080}, start{640, 1032, 688, 1080}, tray{1550, 1032, 1920, 1080};
    auto a = alignBar(bar, start, tray, true, 320, 28, 96);
    CHECK(a.left == 8 && a.right == 328 && a.top == 1042);
    CHECK(alignBar(bar, start, tray, true, 150, 28, 96).left == a.left);
    start.left = 270;
    CHECK(alignBar(bar, start, tray, true, 360, 28, 96).right == 262);
    start.left = 15;
    CHECK(alignBar(bar, start, tray, true, 360, 28, 96).bottom < bar.top);
    CHECK(alignBar(bar, {}, tray, true, 520, 42, 144).left == 12);
    CHECK(alignBar(bar, start, tray, false, 320, 28, 96).right == 1542);
    c.deny = "192.0.2.0/24 # test\r\n198.51.100.44\n2001:db8::/32";
    CHECK(c.parse());
    CHECK(c.denied("192.0.2.255"));
    CHECK(!c.denied("192.0.3.0"));
    CHECK(c.denied("198.51.100.44"));
    CHECK(!c.denied("198.51.100.45"));
    CHECK(c.denied("2001:db8::1"));
    CHECK(!c.denied("2001:db9::1"));
    CHECK(!Range("0.0.0.0/33").size);
    CHECK(!Range("a.b.c.d").size);
    CHECK(!Range("1.1.1.1/").size);
    Result r;
    r.ip = "198.51.100.1";
    r.meta.cc = "US";
    Monitor m;
    CHECK(m.update(r, c) == 0);
    r.ip = "198.51.100.2";
    CHECK(m.update(r, c) == CHANGED);
    CHECK(m.update(r, c) == 0);
    r.ip = "192.0.2.5";
    CHECK(m.update(r, c) == (CHANGED | FORBIDDEN));
    CHECK(m.update(r, c) == 0);
    r.meta.risk = 89;
    r.meta.riskTs = epochNow();
    CHECK(m.update(r, c) == 0);
    r.meta.risk = 90;
    CHECK(m.update(r, c) == RISK);
    CHECK(m.update(r, c) == 0);
    r.meta.risk = -1;
    CHECK(m.update(r, c) == 0);
    r.meta.risk = 99;
    CHECK(m.update(r, c) == 0);
    Monitor fresh;
    CHECK(fresh.update(r, c) == (FORBIDDEN | RISK));
    Result bad;
    CHECK(m.update(bad, c) == 0);
    CHECK(m.update(bad, c) == 0);
    CHECK(m.update(bad, c) == LOST);
    CHECK(m.update(bad, c) == 0);
    CHECK(m.update(r, c) == 0);
    // A single good request, its metadata update and another run of failures
    // must still correspond to only one loss notification.
    Monitor intermittent;
    auto t = Clock::now();
    Result good;
    good.ip = "198.51.100.2";
    CHECK(intermittent.update(good, c, t) == 0);
    for (int i = 1; i <= 3; ++i)
        CHECK(intermittent.update(bad, c, t + i * 10s) == (i == 3 ? LOST : 0));
    CHECK(intermittent.update(good, c, t + 50s) == 0);
    auto enriched = good;
    enriched.metadataOnly = true;
    CHECK(intermittent.update(enriched, c, t + 100s) == 0 && intermittent.outageNotified);
    for (int i = 0; i < 5; ++i)
        CHECK(intermittent.update(bad, c, t + 110s + i * 10s) == 0);
    good.ip = "192.0.2.17";
    CHECK(intermittent.update(good, c, t + 160s) == (CHANGED | FORBIDDEN));
    good.meta.risk = 99;
    good.meta.riskTs = epochNow();
    CHECK(intermittent.update(good, c, t + 161s) == RISK);
    CHECK(intermittent.update(good, c, t + 204s) == 0 && intermittent.outageNotified);
    CHECK(intermittent.update(good, c, t + 205s) == 0 && !intermittent.outageNotified);
    for (int i = 1; i <= 3; ++i)
        CHECK(intermittent.update(bad, c, t + 205s + i * 10s) == (i == 3 ? LOST : 0));
    CHECK(retryDelay(1) == 10s && retryDelay(2) == 10s && retryDelay(3) == 30s && retryDelay(200) == 60s);
    CHECK(metaRetryDelay(1) == 10s && metaRetryDelay(2) == 20s && metaRetryDelay(3) == 45s &&
          metaRetryDelay(4) == 120s && metaRetryDelay(5) == 300s && metaRetryDelay(99) == 300s);
    CHECK(isRateLimitError("额度已用完（HTTP 429）") && isRateLimitError("ProxyCheck denied"));
    CHECK(!isRateLimitError("代理查询超时（发送 12002）"));
    CHECK(!shouldRetryMeta(t, t + 10s, false, false, "198.51.100.2", "198.51.100.2"));
    CHECK(shouldRetryMeta(t, t + 10s, false, true, "198.51.100.2", "198.51.100.2"));
    CHECK(shouldRetryMeta(t, t + 10s, false, false, "198.51.100.3", "198.51.100.2"));
    CHECK(!shouldRetryMeta(t, t + 10s, true, true, "198.51.100.3", "198.51.100.2"));
    CHECK(shouldRetryMeta(t + 10s, t + 10s, true, false, "198.51.100.2", "198.51.100.2"));
    Meta baseMeta{"JP", "Japan", "Tokyo", "机房", 33, "ProxyCheck", 1000, 1000};
    Meta partialGeo{"", "", "", "未知", -1, "ipinfo.io", 2000};
    Meta merged = mergeMeta(baseMeta, partialGeo);
    CHECK(merged.cc == "JP" && merged.city == "Tokyo" && merged.kind == "机房" && merged.risk == 33 &&
          merged.source == "ProxyCheck" && merged.ts == 1000 && merged.riskTs == 1000);
    Meta newScore{"JP", "Japan", "Shibuya City", "机房", 45, "ProxyCheck", 3000, 3000};
    Meta updated = mergeMeta(merged, newScore);
    CHECK(updated.city == "Shibuya City" && updated.risk == 45 && updated.ts == 3000);
    CHECK(needMetaRefresh(1000, false, Meta{}, false));
    CHECK(needMetaRefresh(1000, true, partialGeo, false));
    CHECK(!needMetaRefresh(1000 + 60, true, baseMeta, false));
    CHECK(!needMetaRefresh(1000 + 60, true, baseMeta, true));
    CHECK(needMetaRefresh(1000 + MetaManualRefreshSeconds, true, baseMeta, true));
    CHECK(needMetaRefresh(1000 + MetaFreshSeconds, true, baseMeta, false));
    CHECK(placeName(newScore) == L"日本 · 涩谷");
    Result withRisk;
    withRisk.ip = "203.0.113.8";
    withRisk.ms = 99;
    withRisk.meta = baseMeta;
    withRisk.meta.riskTs = epochNow();
    Capsule riskBar;
    riskBar.format(withRisk, Config{});
    CHECK(riskBar.label.find(L"风险 33") != wstring::npos && riskBar.state == 1);
    Result failed;
    failed.error = "代理查询超时（发送 12002）";
    failed.ms = 172;
    Capsule failureBar;
    failureBar.format(failed, c);
    CHECK(failureBar.label == L"代理查询超时" && failureBar.delay.empty());
    failed.ms = DelayOffline;
    failureBar.format(failed, c);
    CHECK(failureBar.delay == L"断连");
    c.changes = false;
    c.high = false;
    c.company = false;
    r.ip = "192.0.2.88";
    CHECK(m.update(r, c) == 0);
    Capsule p;
    p.format(r, c);
    CHECK(p.state == 3);
    CHECK(p.label.find(L"192.0.2.88") != wstring::npos);
    r.ip = "203.0.113.8";
    r.meta.risk = -1;
    p.format(r, c);
    CHECK(p.state == 2);
    r.meta.risk = 20;
    p.format(r, c);
    CHECK(p.state == 1);
    r.checking = true;
    p.format(r, c);
    CHECK(p.state == 0);
    CHECK(m.update(r, c) == 0);
    for (int id : {101, 102, 103})
        CHECK(FindResourceW(nullptr, MAKEINTRESOURCEW(id), RT_DIALOG));
    for (int id : {201, 202, 203, 204, 205})
        CHECK(FindResourceW(nullptr, MAKEINTRESOURCEW(id), RT_RCDATA));
    CHECK(flagData("US"));
    CHECK(flagData("JP"));
    CHECK(!flagData(""));
    CHECK(preview(true));
    CHECK(preview(false));
    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof(ncm);
    CHECK(SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0));
    LOGFONTW sysLf = systemMessageFont(96);
    CHECK(wstring(sysLf.lfFaceName) == wstring(ncm.lfMessageFont.lfFaceName));
    CHECK(sysLf.lfWeight == ncm.lfMessageFont.lfWeight);
    CHECK(clashDelay(false, 175) == DelayOffline && clashDelay(true, 0) == DelayOffline);
    CHECK(clashDelay(true, 65535) == DelayOffline && clashDelay(true, -1) == DelayUnknown);
    CHECK(delayText(173) == L"173 ms" && delayText(0) == L"断连" && delayText(-1) == L"未测速");
    CHECK(delayColor(199, false) == RGB(59, 232, 125));
    CHECK(delayColor(200, false) == RGB(255, 218, 50) && delayColor(201, false) == delayColor(200, false));
    CHECK(delayColor(0, false) == RGB(255, 83, 90));
    CHECK(preview(false, 173, "out/delay-fast.bmp"));
    CHECK(preview(false, 200, "out/delay-limit.bmp"));
    CHECK(preview(false, 287, "out/delay-slow.bmp"));
    CHECK(preview(false, DelayOffline, "out/delay-down.bmp"));
    CHECK(preview(false, DelayUnknown, "out/delay-none.bmp"));
    CHECK(preview(true, 201, "out/delay-small.bmp", true));
    CHECK(preview(true, DelayOffline, "out/delay-light-down.bmp"));
    Result refreshOnly;
    refreshOnly.delayOnly = true;
    refreshOnly.ms = 201;
    Monitor untouched;
    untouched.last = "203.0.113.8";
    CHECK(untouched.update(refreshOnly, c) == 0 && !untouched.failures && untouched.last == "203.0.113.8");
    Result before, after;
    before.ip = "203.0.113.8";
    before.meta.cc = "KR";
    after.ip = "198.51.100.24";
    after.meta.cc = "JP";
    notice.update(before, after, CHANGED, L"11:26:23");
    CHECK(bannerPreview(notice, 192, "out/black.bmp"));
    CHECK(bannerPreview(notice, 96, "out/black-1x.bmp"));
    CHECK(notice.summary().find(L"203.0.113.8") != wstring::npos);
    after.meta.risk = 96;
    after.meta.riskTs = epochNow();
    notice.update(after, after, RISK, L"11:26:24");
    CHECK(notice.flags == (CHANGED | RISK) && notice.before.ip == before.ip);
    CHECK(bannerPreview(notice, 192, "out/risk.bmp"));
    notice.update(after, after, FORBIDDEN, L"11:26:25");
    CHECK(notice.reason().find(L"公司禁用") != wstring::npos);
    CHECK(bannerPreview(notice, 144, "out/company.bmp"));
    notice.update(after, bad, LOST, L"11:26:26");
    CHECK(bannerPreview(notice, 120, "out/lost.bmp"));
    CHECK(notice.flags == LOST && notice.live.empty());
    notice.update(after, after, 0, L"11:26:27");
    CHECK(notice.reason() == L"出口已恢复");
    before.ip = "192.168.101.254";
    after.ip = "203.100.200.201";
    notice.update(before, after, CHANGED, L"11:26:28");
    CHECK(bannerPreview(notice, 192, "out/long.bmp"));
    instance = GetModuleHandleW(nullptr);
    CHECK(LoadIconW(instance, MAKEINTRESOURCEW(1)));
    CHECK(FindResourceW(instance, MAKEINTRESOURCEW(1), RT_VERSION));
    auto dialog = CreateDialogW(instance, MAKEINTRESOURCEW(101), nullptr, optionsProc);
    CHECK(dialog && !IsWindowVisible(dialog));
    CHECK(GetDlgItem(dialog, 1014) && IsWindowEnabled(GetDlgItem(dialog, 1012)));
    CheckDlgButton(dialog, 1008, BST_UNCHECKED);
    SendMessageW(dialog, WM_COMMAND, 1008, 0);
    CHECK(!IsWindowEnabled(GetDlgItem(dialog, 1004)) && !IsWindowEnabled(GetDlgItem(dialog, 1013)));
    CHECK(IsWindowEnabled(GetDlgItem(dialog, 1014)));
    DestroyWindow(dialog);
    alarm = CreateDialogW(instance, MAKEINTRESOURCEW(102), nullptr, warningProc);
    CHECK(alarm && !IsWindowVisible(alarm));
    refreshNotice(alarm);
    RECT bounds{};
    GetClientRect(alarm, &bounds);
    CHECK(bounds.right == dp(banner::W, GetDpiForWindow(alarm)) &&
          bounds.bottom == dp(banner::H, GetDpiForWindow(alarm)));
    CHECK(GetWindowLongPtrW(alarm, GWL_EXSTYLE) & WS_EX_TOPMOST);
    CHECK(opaqueRectangle(alarm));
    SendMessageW(alarm, WM_COMMAND, banner::Info, 0);
    CHECK(notice.expanded);
    CHECK(opaqueRectangle(alarm));
    CHECK(text(alarm, banner::Log).find(L"203.100.200.201") != wstring::npos);
    SendMessageW(alarm, WM_COMMAND, banner::Info, 0);
    CHECK(!notice.expanded);
    CHECK(opaqueRectangle(alarm));
    SendMessageW(alarm, WM_COMMAND, banner::Retry, 0);
    CHECK(notice.busy && WaitForSingleObject(worker->wake, 0) == WAIT_OBJECT_0);
    SendMessageW(alarm, WM_CLOSE, 0, 0);
    CHECK(IsWindow(alarm));
    SendMessageW(alarm, WM_COMMAND, IDOK, 0);
    CHECK(!alarm && notice.history.empty());
    cout << passed << " offline checks passed" << endl;
    return 0;
}

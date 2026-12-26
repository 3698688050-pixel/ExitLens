#include "worker.hpp"
#include "taskbar.hpp"
#include "warning.hpp"
#include <iphlpapi.h>
#include <shellapi.h>
static HINSTANCE instance;
static Worker *worker = new Worker;
static HWND win, alarm, settings;
static Result result;
static Monitor monitor;
static Config cfg;
static Capsule pill;
static banner::View notice;
static Result lastExit;
static constexpr UINT TRAY_EVENT = WM_APP + 20, SHOW_SETTINGS = WM_APP + 21;
static UINT taskbarCreated;
static bool trayAdded, scoreWasFresh;
static void trayIcon(HWND w, DWORD action) {
    NOTIFYICONDATAW icon{};
    icon.cbSize = sizeof(icon);
    icon.hWnd = w;
    icon.uID = 1;
    icon.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    icon.uCallbackMessage = TRAY_EVENT;
    icon.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    lstrcpynW(icon.szTip, L"ExitLens 0.9.0 Beta · 出口监控", ARRAYSIZE(icon.szTip));
    trayAdded = Shell_NotifyIconW(action, &icon) && action == NIM_ADD;
}
static constexpr auto runPath = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static wstring exeCmd() {
    wchar_t exe[32768]{};
    GetModuleFileNameW(nullptr, exe, 32768);
    return L"\"" + wstring(exe) + L"\"";
}
static bool startup() {
    wchar_t val[32768]{};
    DWORD n = sizeof(val);
    return RegGetValueW(HKEY_CURRENT_USER, runPath, L"ExitLens", RRF_RT_REG_SZ, nullptr, val, &n) ==
               ERROR_SUCCESS &&
           val == exeCmd();
}
static bool setStartup(bool enable) {
    wstring cmd = exeCmd();
    if (enable)
        return RegSetKeyValueW(HKEY_CURRENT_USER, runPath, L"ExitLens", REG_SZ, cmd.c_str(),
                               DWORD((cmd.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
    return RegDeleteKeyValueW(HKEY_CURRENT_USER, runPath, L"ExitLens") == ERROR_SUCCESS;
}
static wstring text(HWND w, int id) {
    auto h = GetDlgItem(w, id);
    wstring s(GetWindowTextLengthW(h) + 1, 0);
    s.resize(GetWindowTextW(h, s.data(), int(s.size())));
    return s;
}
static void alertBox(HWND parent, const wstring &info) {
    MessageBoxW(parent, info.c_str(), L"ExitLens", MB_OK | MB_ICONINFORMATION | MB_TOPMOST);
}
static void center(HWND w) {
    RECT r{}, area{};
    GetWindowRect(w, &r);
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
    SetWindowPos(w, HWND_TOPMOST, (area.left + area.right - r.right + r.left) / 2,
                 (area.top + area.bottom - r.bottom + r.top) / 2, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
}
static INT_PTR CALLBACK licenseProc(HWND w, UINT msg, WPARAM wp, LPARAM) {
    if (msg == WM_INITDIALOG) {
        applyDialogFont(w);
        wstring all = L"TrafficMonitor • zhongyang219  /  nlohmann JSON • Niels Lohmann\r\n";
        for (int id : {201, 202, 203, 204}) {
            auto res = FindResourceW(instance, MAKEINTRESOURCEW(id), RT_RCDATA);
            auto p = (char *)LockResource(LoadResource(instance, res));
            if (p) {
                auto t = wide(string(p, SizeofResource(instance, res)));
                all += L"\r\n";
                for (wchar_t ch : t) {
                    if (ch == L'\r')
                        continue;
                    if (ch == L'\n')
                        all += L'\r';
                    all += ch;
                }
            }
        }
        SetDlgItemTextW(w, 1030, all.c_str());
        center(w);
        return TRUE;
    }
    if (msg == WM_DESTROY) {
        releaseDialogFont(w);
        return TRUE;
    }
    if (msg == WM_CLOSE || (msg == WM_COMMAND && (LOWORD(wp) == IDOK || LOWORD(wp) == IDCANCEL))) {
        EndDialog(w, 0);
        return TRUE;
    }
    return FALSE;
}
static void redraw() {
    scoreWasFresh = currentRisk(result.meta) >= 0;
    pill.format(result, cfg);
    pill.layout(win, cfg.left, true);
}
static void lookupControls(HWND w) {
    BOOL enabled = IsDlgButtonChecked(w, 1008) == BST_CHECKED;
    for (int id : {1004, 1005, 1012, 1013}) EnableWindow(GetDlgItem(w, id), enabled);
}
static INT_PTR CALLBACK optionsProc(HWND w, UINT msg, WPARAM wp, LPARAM) {
    if (msg == WM_INITDIALOG) {
        settings = w;
        applyDialogFont(w);
        center(w);
        SetDlgItemTextW(w, 1001, wide(cfg.group).c_str());
        SetDlgItemInt(w, 1005, cfg.threshold, FALSE);
        SetDlgItemTextW(w, 1007, wide(cfg.deny).c_str());
        for (auto [id, v] : vector<pair<int, bool>>{{1002, cfg.changes},
                                                    {1003, cfg.company},
                                                    {1004, cfg.high},
                                                    {1006, cfg.unknown},
                                                     {1008, cfg.lookup},
                                                     {1012, cfg.fallback},
                                                     {1013, cfg.diskCache},
                                                    {1009, startup()},
                                                    {1010, cfg.left}})
            CheckDlgButton(w, id, v ? BST_CHECKED : BST_UNCHECKED);
        lookupControls(w);
        return TRUE;
    }
    if (msg == WM_DESTROY) {
        releaseDialogFont(w);
        settings = nullptr;
        return TRUE;
    }
    if (msg == WM_CLOSE) {
        EndDialog(w, 0);
        return TRUE;
    }
    if (msg != WM_COMMAND)
        return FALSE;
    if (LOWORD(wp) == 1008) {
        lookupControls(w);
        return TRUE;
    }
    if (LOWORD(wp) == 1011) {
        DialogBoxW(instance, MAKEINTRESOURCEW(103), w, licenseProc);
        return TRUE;
    }
    if (LOWORD(wp) == IDCANCEL) {
        EndDialog(w, 0);
        return TRUE;
    }
    if (LOWORD(wp) != IDOK)
        return FALSE;
    auto yes = [&](int id) { return IsDlgButtonChecked(w, id) == BST_CHECKED; };
    Config c;
    c.group = trim(utf(text(w, 1001)));
    c.deny = utf(text(w, 1007));
    c.threshold = number(utf(text(w, 1005)));
    c.changes = yes(1002);
    c.company = yes(1003);
    c.high = yes(1004);
    c.unknown = yes(1006);
    c.lookup = yes(1008);
    c.high = c.lookup && c.high;
    c.fallback = c.lookup && yes(1012);
    c.diskCache = c.lookup && yes(1013);
    if (!c.lookup) c.threshold = cfg.threshold;
    c.left = yes(1010);
    if (!c.parse()) {
        alertBox(w, L"请检查风险阈值和名单。每行填写一个 IP 或 CIDR 网段，例如 192.0.2.0/24。");
        return TRUE;
    }
    if (yes(1009) != startup() && !setStartup(yes(1009))) {
        alertBox(w, L"登录启动设置保存失败。");
        return TRUE;
    }
    if (!saveConfig(c)) {
        alertBox(w, L"不能写入当前用户的配置目录。");
        return TRUE;
    }
    cfg = c;
    bool cleared = worker->configure(c, yes(1014));
    result.meta = {};
    result.metaError.clear();
    result.checking = true;
    redraw();
    if (!cleared) alertBox(w, L"设置已保存，但旧缓存未能完全清除。请检查本机文件权限。");
    EndDialog(w, 1);
    return TRUE;
}
static wstring localStamp(long long timestamp) {
    if (timestamp <= 0) return L"未知";
    time_t tt = static_cast<time_t>(timestamp);
    tm local{};
    wchar_t buf[32]{};
    if (localtime_s(&local, &tt) || !wcsftime(buf, 32, L"%Y-%m-%d %H:%M:%S", &local)) return L"未知";
    return buf;
}
static wstring details() {
    wstring out = L"主代理组    " + wide(result.group) + L"\r\n节点    " + wide(result.node);
    out += L"\r\nClash 节点延迟    " + delayText(result.ms);
    if (result.checking || result.ip.empty()) {
        if (!lastExit.ip.empty())
            out += L"\r\n上次核实    " + wide(lastExit.ip) + L"  ·  " + localStamp(lastExit.verifiedAt);
    }
    if (result.checking)
        return out + L"\r\n正在核对出口…";
    if (result.ip.empty()) {
        out += L"\r\n当前出口未确认    " + wide(result.error);
        return out;
    }
    out += L"\r\n出口 IPv4    " + wide(result.ip);
    out += L"\r\n出口核实时间    " + localStamp(result.verifiedAt);
    if (cfg.lookup) {
        out += L"\r\n位置    " + placeName(result.meta) + L"\r\n网络    " +
               (result.meta.kind.empty() ? wstring(L"未知") : wide(result.meta.kind)) +
               L"\r\nProxyCheck 风险    " + riskText(result.meta);
        if (!result.meta.source.empty())
            out += L"\r\n位置来源    " + wide(result.meta.source);
        if (result.meta.ts > 0) out += L"\r\n位置更新时间    " + localStamp(result.meta.ts);
        if (result.meta.risk >= 0) out += L"\r\n评分更新时间    " + localStamp(result.meta.riskTs);
        if (!result.metaError.empty())
            out += L"\r\n查询状态    " + wide(result.metaError) + L"（稍后自动重试）";
    } else
        out += L"\r\n风险查询已关闭";
    out += L"\r\n公司名单    ";
    out += cfg.list.empty() ? L"尚未配置" : cfg.denied(result.ip) ? L"命中" : L"未命中";
    return out + L"\r\n\r\n只验证 ipify 请求经过的代理组。其他网站的规则可能不同。";
}
static void sizeNotice(HWND w) {
    UINT dpi = GetDpiForWindow(w);
    auto u = [&](int x) { return dp(x, dpi); };
    int width = u(banner::W), height = u(banner::H + (notice.expanded ? banner::moreH : 0));
    RECT area{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
    SetWindowPos(w, HWND_TOPMOST, (area.left + area.right - width) / 2, area.top + u(24), width, height,
                 SWP_NOACTIVATE);
    // An explicit rectangular region also prevents Windows 11 from rounding the corners.
    auto region = CreateRectRgn(0, 0, width, height);
    if (region && !SetWindowRgn(w, region, TRUE))
        DeleteObject(region);
    for (int id : {banner::Info, banner::Retry, IDOK}) {
        RECT r = banner::area(id, dpi);
        MoveWindow(GetDlgItem(w, id), r.left, r.top, r.right - r.left, r.bottom - r.top, TRUE);
    }
    HWND log = GetDlgItem(w, banner::Log);
    MoveWindow(log, u(16), u(banner::H + 10), width - u(32), u(banner::moreH - 22), TRUE);
    ShowWindow(log, notice.expanded ? SW_SHOWNOACTIVATE : SW_HIDE);
    RedrawWindow(w, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
}
static void refreshNotice(HWND w) {
    wstring description = notice.summary();
    SetWindowTextW(w, description.c_str());
    SetDlgItemTextW(w, banner::Info,
                    (description + (notice.expanded ? L"  收起详情" : L"  展开详情")).c_str());
    SetDlgItemTextW(w, banner::Log, (notice.history + L"\r\n最新检测\r\n" + notice.detail).c_str());
    EnableWindow(GetDlgItem(w, banner::Retry), !notice.busy);
    RedrawWindow(w, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
}
static INT_PTR CALLBACK warningProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_INITDIALOG) {
        applyDialogFont(w);
        sizeNotice(w);
        return TRUE;
    }
    if (msg == WM_DPICHANGED) {
        applyDialogFont(w);
        sizeNotice(w);
        return TRUE;
    }
    if (msg == WM_DESTROY) {
        releaseDialogFont(w);
        return TRUE;
    }
    if (msg == WM_ERASEBKGND)
        return TRUE;
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        auto dc = BeginPaint(w, &ps);
        RECT rect{};
        GetClientRect(w, &rect);
        banner::frame(dc, rect.right, rect.bottom, GetDpiForWindow(w));
        EndPaint(w, &ps);
        return TRUE;
    }
    if (msg == WM_CTLCOLORSTATIC || msg == WM_CTLCOLOREDIT || msg == WM_CTLCOLORDLG) {
        SetTextColor((HDC)wp, RGB(255, 255, 255));
        SetBkColor((HDC)wp, RGB(0, 0, 0));
        return (INT_PTR)GetStockObject(BLACK_BRUSH);
    }
    if (msg == WM_DRAWITEM) {
        auto item = (DRAWITEMSTRUCT *)lp;
        banner::control(item->hDC, notice, item->CtlID, item->rcItem, GetDpiForWindow(w), item->itemState);
        return TRUE;
    }
    if (msg == WM_COMMAND && LOWORD(wp) == banner::Info) {
        notice.expanded = !notice.expanded;
        sizeNotice(w);
        refreshNotice(w);
        return TRUE;
    }
    if (msg == WM_COMMAND && LOWORD(wp) == banner::Retry) {
        notice.busy = true;
        refreshNotice(w);
        worker->refresh();
        return TRUE;
    }
    if (msg == WM_COMMAND && LOWORD(wp) == IDOK) {
        DestroyWindow(w);
        alarm = nullptr;
        notice = {};
        return TRUE;
    }
    if (msg == WM_CLOSE || (msg == WM_COMMAND && LOWORD(wp) == IDCANCEL))
        return TRUE;
    return FALSE;
}
static void receive(Result r) {
    if (r.metadataOnly) {
        if (!cfg.lookup || result.checking || result.ip != r.ip || result.group != r.group ||
            result.node != r.node || result.verifiedAt != r.verifiedAt) return;
        r.ms = result.ms;
    }
    if (r.delayOnly) {
        if (r.node == result.node && r.group == result.group) {
            result.ms = r.ms;
            redraw();
            if (alarm) {
                notice.detail = details();
                if (notice.expanded)
                    refreshNotice(alarm);
            }
        }
        return;
    }
    result = move(r);
    int flags = monitor.update(result, cfg);
    redraw();
    if (flags || alarm) {
        SYSTEMTIME time{};
        GetLocalTime(&time);
        wchar_t stamp[16];
        swprintf(stamp, 16, L"%02u:%02u:%02u", time.wHour, time.wMinute, time.wSecond);
        notice.update(lastExit, result, flags, stamp);
        notice.detail = details();
        if (!alarm)
            alarm = CreateDialogW(instance, MAKEINTRESOURCEW(102), nullptr, warningProc);
        if (alarm) {
            refreshNotice(alarm);
            if (flags)
                SetWindowPos(alarm, HWND_TOPMOST, 0, 0, 0, 0,
                             SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        } else {
            MessageBoxW(nullptr, notice.summary().c_str(), L"ExitLens", MB_OK | MB_TOPMOST | MB_ICONWARNING);
            notice = {};
        }
    }
    if (!result.ip.empty())
        lastExit = result;
}
static void options() {
    if (settings) {
        SetForegroundWindow(settings);
        return;
    }
    DialogBoxW(instance, MAKEINTRESOURCEW(101), nullptr, optionsProc);
}
static bool copyIp(HWND w) {
    if (result.checking || result.ip.empty()) return false;
    auto s = wide(result.ip);
    size_t bytes = (s.size() + 1) * sizeof(wchar_t);
    HGLOBAL data = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!data) return false;
    auto p = GlobalLock(data);
    if (!p) { GlobalFree(data); return false; }
    memcpy(p, s.c_str(), bytes);
    GlobalUnlock(data);
    bool ok = false;
    if (OpenClipboard(w)) {
        ok = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, data);
        CloseClipboard();
    }
    if (!ok) GlobalFree(data);
    return ok;
}
static void menu(HWND w) {
    HMENU pop = CreatePopupMenu();
    AppendMenuW(pop, MF_STRING, 1, L"出口详情");
    AppendMenuW(pop, MF_STRING | ((result.checking || result.ip.empty()) ? MF_GRAYED : 0), 5, L"复制出口 IPv4");
    AppendMenuW(pop, MF_STRING, 2, L"立即检测");
    AppendMenuW(pop, MF_STRING, 3, L"设置与公司名单…");
    AppendMenuW(pop, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(pop, MF_STRING | (settings ? MF_GRAYED : 0), 4, L"退出 ExitLens");
    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(w);
    int cmd =
        TrackPopupMenu(pop, TPM_RETURNCMD | TPM_RIGHTALIGN | TPM_BOTTOMALIGN, pt.x, pt.y, 0, w, nullptr);
    DestroyMenu(pop);
    PostMessageW(w, WM_NULL, 0, 0);
    if (cmd == 5 && !copyIp(w)) alertBox(w, L"当前 IP 未核实或剪贴板不可用。");
    if (cmd == 1)
        alertBox(nullptr, details());
    if (cmd == 2)
        worker->refresh();
    if (cmd == 3)
        options();
    if (cmd == 4 && !settings)
        DestroyWindow(w);
}
static LRESULT CALLBACK proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (taskbarCreated && msg == taskbarCreated) { trayIcon(w, NIM_ADD); return 0; }
    switch (msg) {
    case SHOW_SETTINGS:
        options();
        return 0;
    case TRAY_EVENT:
        if (lp == WM_RBUTTONUP) menu(w);
        if (lp == WM_LBUTTONUP) alertBox(nullptr, details());
        return 0;
    case WM_TIMER:
        if (!trayAdded) trayIcon(w, NIM_ADD);
        if (scoreWasFresh != (currentRisk(result.meta) >= 0)) {
            redraw();
            if (alarm) { notice.detail = details(); refreshNotice(alarm); }
        }
        if (pill.light != lightTheme()) {
            pill.light = !pill.light;
            pill.layout(w, cfg.left, true);
        } else
            pill.layout(w, cfg.left);
        return 0;
    case WM_POWERBROADCAST:
        if (wp == PBT_APMRESUMEAUTOMATIC)
            worker->refresh();
        return TRUE;
    case UPDATE_UI: {
        deque<pair<unsigned, Result>> q;
        {
            lock_guard g(worker->lock);
            q.swap(worker->results);
        }
        for (auto &[version, r] : q)
            if (version == worker->revision)
                receive(move(r));
        return 0;
    }
    case WM_PAINT:
        ValidateRect(w, nullptr);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_RBUTTONUP:
        menu(w);
        return 0;
    case WM_LBUTTONUP:
        alertBox(nullptr, details());
        return 0;
    case WM_DESTROY:
        trayIcon(w, NIM_DELETE);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}
static void CALLBACK changed(void *, PMIB_UNICASTIPADDRESS_ROW, MIB_NOTIFICATION_TYPE) { worker->refresh(); }
int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR args, int) {
    instance = inst;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HANDLE mutexHandle = CreateMutexW(nullptr, FALSE, L"Local\\ExitLens-4A7B1A86");
    if (!mutexHandle) return 2;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (HWND other = FindWindowW(L"ExitLensCapsule", L"ExitLens"))
            PostMessageW(other, SHOW_SETTINGS, 0, 0);
        return 0;
    }
    try {
        cfg = loadConfig();
    } catch (...) {
        alertBox(nullptr, L"设置文件无法读取，为避免漏掉公司名单，程序已停止。请检查 "
                          L"%LOCALAPPDATA%\\ExitLens\\settings.json。");
        return 1;
    }
    WNDCLASSW cls{};
    cls.lpfnWndProc = proc;
    cls.hInstance = inst;
    cls.lpszClassName = L"ExitLensCapsule";
    cls.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    cls.hCursor = LoadCursor(nullptr, IDC_HAND);
    RegisterClassW(&cls);
    win = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
                          cls.lpszClassName, L"ExitLens", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, inst,
                          nullptr);
    if (!win)
        return 2;
    pill.light = lightTheme();
    result.checking = true;
    redraw();
    taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    trayIcon(win, NIM_ADD);
    SetTimer(win, 1, 1000, nullptr);
    worker->window = win;
    worker->cfg = cfg;
    if (cfg.lookup && cfg.diskCache) worker->cache = loadMetaCache();
    thread([] { worker->runMetadata({}); }).detach();
    thread([&] { worker->run(); }).detach();
    HANDLE addr = nullptr;
    NotifyUnicastIpAddressChange(AF_UNSPEC, changed, nullptr, FALSE, &addr);
    if (wstring(args) == L"--settings")
        options();
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (alarm && IsDialogMessageW(alarm, &msg))
            continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (addr)
        CancelMibChangeNotify2(addr);
    ExitProcess(0);
}

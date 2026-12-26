#include "core.hpp"
#include <winhttp.h>
#include <shlobj.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
using Json = nlohmann::json;
namespace fs = std::filesystem;
static fs::path folder(int csidl) {
    wchar_t p[MAX_PATH]{};
    if (FAILED(SHGetFolderPathW(0, csidl, 0, 0, p)))
        throw runtime_error("无法读取应用目录");
    return p;
}
static fs::path configFile() { return folder(CSIDL_LOCAL_APPDATA) / L"ExitLens" / L"settings.json"; }
static fs::path metaCacheFile() { return folder(CSIDL_LOCAL_APPDATA) / L"ExitLens" / L"meta-cache.json"; }
map<string, Meta> loadMetaCache() {
    map<string, Meta> out;
    try {
        auto p = metaCacheFile();
        if (!fs::exists(p))
            return out;
        ifstream in(p);
        if (!in)
            return out;
        Json j;
        in >> j;
        if (!j.is_object())
            return out;
        for (auto it = j.begin(); it != j.end(); ++it) {
            if (Range(it.key()).size != 32 || !it.value().is_object())
                continue;
            const auto &v = it.value();
            Meta m;
            if (v.contains("cc") && v["cc"].is_string())
                m.cc = v["cc"].get<string>();
            if (v.contains("country") && v["country"].is_string())
                m.country = v["country"].get<string>();
            if (v.contains("city") && v["city"].is_string())
                m.city = v["city"].get<string>();
            if (v.contains("kind") && v["kind"].is_string())
                m.kind = v["kind"].get<string>();
            if (v.contains("risk") && v["risk"].is_number_integer()) {
                int risk = v["risk"].get<int>();
                if (risk >= 0 && risk <= 100)
                    m.risk = risk;
            }
            if (v.contains("source") && v["source"].is_string())
                m.source = v["source"].get<string>();
            if (v.contains("ts") && v["ts"].is_number_integer())
                m.ts = v["ts"].get<long long>();
            // Older caches only dated the merged location. Never infer the score's age from it.
            if (v.contains("riskTs") && v["riskTs"].is_number_integer())
                m.riskTs = v["riskTs"].get<long long>();
            if (!m.cc.empty() || m.risk >= 0)
                out[it.key()] = move(m);
        }
    } catch (...) {
        out.clear();
    }
    return out;
}
bool saveMetaCache(const map<string, Meta> &cache) {
    try {
        vector<pair<long long, string>> order;
        order.reserve(cache.size());
        for (const auto &[ip, m] : cache)
            order.emplace_back(m.ts, ip);
        sort(order.begin(), order.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
        if (order.size() > 128)
            order.resize(128);
        Json j = Json::object();
        for (const auto &[ts, ip] : order) {
            const auto &m = cache.at(ip);
            j[ip] = {{"cc", m.cc},     {"country", m.country}, {"city", m.city}, {"kind", m.kind},
                     {"risk", m.risk}, {"source", m.source},   {"ts", m.ts}, {"riskTs", m.riskTs}};
        }
        auto p = metaCacheFile();
        fs::create_directories(p.parent_path());
        auto t = p;
        t += L".tmp";
        ofstream out(t);
        out << j.dump(2);
        out.close();
        return out.good() &&
               MoveFileExW(t.c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    } catch (...) {
        return false;
    }
}
bool clearMetaCache() {
    try {
        auto p = metaCacheFile();
        fs::remove(p);
        fs::remove(p.wstring() + L".tmp");
        return true;
    } catch (...) { return false; }
}
Config loadConfig() {
    Config c;
    auto path = configFile();
    if (!fs::exists(path))
        return c;
    ifstream in(path);
    Json j;
    in >> j;
    j.at("group").get_to(c.group);
    j.at("deny").get_to(c.deny);
    j.at("changes").get_to(c.changes);
    j.at("company").get_to(c.company);
    j.at("high").get_to(c.high);
    j.at("threshold").get_to(c.threshold);
    j.at("unknown").get_to(c.unknown);
    j.at("lookup").get_to(c.lookup);
    c.fallback = c.lookup && j.value("fallback", false);
    c.diskCache = c.lookup && j.value("diskCache", false);
    j.at("left").get_to(c.left);
    if (!c.parse())
        throw runtime_error("配置文件格式错误");
    return c;
}
bool saveConfig(const Config &c) {
    try {
        Json j = {{"group", c.group},     {"deny", c.deny},     {"changes", c.changes},
                  {"company", c.company}, {"high", c.high},     {"threshold", c.threshold},
                  {"unknown", c.unknown}, {"lookup", c.lookup}, {"left", c.left},
                  {"fallback", c.fallback}, {"diskCache", c.diskCache}};
        auto p = configFile();
        fs::create_directories(p.parent_path());
        auto t = p;
        t += L".tmp";
        ofstream out(t);
        out << j.dump(2);
        out.close();
        return out.good() &&
               MoveFileExW(t.c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    } catch (...) {
        return false;
    }
}
static string unquote(string s) {
    s = trim(s);
    if (s.size() > 1 && s.front() == s.back() && (s.front() == '\'' || s.front() == '"'))
        s = s.substr(1, s.size() - 2);
    return s;
}
Clash discover(const Config &cfg) {
    auto path = folder(CSIDL_APPDATA) / L"io.github.clash-verge-rev.clash-verge-rev" / L"clash-verge.yaml";
    ifstream in(path);
    if (!in)
        throw runtime_error("未找到 Clash Verge Rev 运行配置");
    Clash c;
    string line;
    bool rules = false;
    while (getline(in, line)) {
        if (line.starts_with("mixed-port:"))
            c.port = number(trim(line.substr(11)));
        if (line.starts_with("external-controller-pipe:"))
            c.pipe = wide(unquote(line.substr(25)));
        if (line.starts_with("rules:"))
            rules = true;
        if (rules) {
            auto rule = trim(line);
            if (rule.starts_with("-")) {
                rule = unquote(rule.substr(1));
                if (rule.starts_with("MATCH,"))
                    c.group = trim(rule.substr(6));
            }
        }
    }
    if (!cfg.group.empty())
        c.group = cfg.group;
    if (!c.pipe.starts_with(L"\\\\.\\pipe\\verge-mihomo") || c.port < 1 || c.port > 65535)
        throw runtime_error("未找到本机 Clash 管道或混合端口");
    if (c.group.empty())
        throw runtime_error("请在设置中填写主代理组名称");
    return c;
}
static string encoded(string s) {
    string out;
    const char *hex = "0123456789ABCDEF";
    for (unsigned char c : s) {
        if (isalnum(c) || c == '-' || c == '_' || c == '.')
            out += char(c);
        else {
            out += '%';
            out += hex[c / 16];
            out += hex[c % 16];
        }
    }
    return out;
}
static Json control(const Clash &c, const string &path) {
    HANDLE h = CreateFileW(c.pipe.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                           FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        throw runtime_error("Clash 未运行或接口不可用");
    unique_ptr<void, decltype(&CloseHandle)> guard(h, CloseHandle);
    string req = "GET " + path + " HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n", raw;
    auto io = [&](bool write, void *data, DWORD len) {
        DWORD done = 0;
        OVERLAPPED ov{};
        BOOL ok = write ? WriteFile(h, data, len, &done, &ov) : ReadFile(h, data, len, &done, &ov);
        if (!ok && GetLastError() == ERROR_IO_PENDING) {
            if (WaitForSingleObject(h, 1800) != WAIT_OBJECT_0) {
                CancelIoEx(h, &ov);
                GetOverlappedResult(h, &ov, &done, TRUE);
                throw runtime_error("Clash 接口超时");
            }
            ok = GetOverlappedResult(h, &ov, &done, TRUE);
        }
        if (!ok && GetLastError() != ERROR_BROKEN_PIPE)
            throw runtime_error("Clash 接口读取失败");
        return done;
    };
    io(true, req.data(), DWORD(req.size()));
    char buf[16384];
    while (auto n = io(false, buf, sizeof(buf))) {
        raw.append(buf, n);
        if (raw.size() > 12 * 1024 * 1024)
            throw runtime_error("Clash 数据量过大");
    }
    size_t start = raw.find("\r\n\r\n");
    if (start == string::npos || raw.find(" 200 ") > 16)
        throw runtime_error("无法读取代理组，请检查组名");
    string body = raw.substr(start + 4);
    if (raw.find("Transfer-Encoding: chunked") < start) {
        string data;
        size_t i = 0;
        for (;;) {
            size_t end = body.find("\r\n", i);
            if (end == string::npos)
                throw runtime_error("Clash 数据不完整");
            unsigned len = 0;
            auto parsed = from_chars(body.data() + i, body.data() + end, len, 16);
            i = end + 2;
            if (parsed.ec != errc() || len > body.size() - i)
                throw runtime_error("Clash 分块错误");
            if (!len)
                break;
            data.append(body, i, len);
            i += len + 2;
            if (i >= body.size())
                throw runtime_error("Clash 响应截断");
        }
        body = move(data);
    }
    return Json::parse(body);
}
static int nodeDelay(const Json &proxy) {
    int latest = DelayUnknown;
    auto entries = proxy.find("history");
    if (entries != proxy.end() && entries->is_array() && !entries->empty()) {
        const auto &last = entries->back();
        if (last.contains("delay") && last["delay"].is_number_integer())
            latest = last["delay"].get<int>();
    }
    return clashDelay(!proxy.contains("alive") || proxy["alive"] != false, latest);
}
string current(const Clash &c, int *ms) {
    string node = c.group, chain;
    for (int i = 0; i < 8; ++i) {
        auto j = control(c, "/proxies/" + encoded(node));
        if (!j.contains("now")) {
            if (ms)
                *ms = nodeDelay(j);
            return chain;
        }
        auto next = j.value("now", "");
        if (next.empty())
            throw runtime_error("节点不可用");
        if (i)
            chain += " → ";
        chain += next;
        node = next;
    }
    throw runtime_error("代理组嵌套过深");
}
static bool matched(const Json &connections, int port, const string &host, const string &group) {
    for (const auto &conn : connections.at("connections")) {
        const auto &m = conn.at("metadata");
        auto &src = m.at("sourcePort");
        if ((src.is_string() ? number(src.get<string>()) : src.get<int>()) != port ||
            m.value("host", "") != host)
            continue;
        for (auto &n : conn.at("chains"))
            if (n == group)
                return true;
    }
    return false;
}
using Http = unique_ptr<void, decltype(&WinHttpCloseHandle)>;
static runtime_error queryError(DWORD code, const char *stage) {
    string reason;
    switch (code) {
    case ERROR_WINHTTP_TIMEOUT:
        reason = "代理查询超时";
        break;
    case ERROR_WINHTTP_CANNOT_CONNECT:
        reason = "无法建立代理连接";
        break;
    case ERROR_WINHTTP_CONNECTION_ERROR:
        reason = "代理查询连接中断";
        break;
    case ERROR_WINHTTP_NAME_NOT_RESOLVED:
        reason = "查询域名解析失败";
        break;
    case ERROR_WINHTTP_SECURE_FAILURE:
        reason = "查询证书校验失败";
        break;
    default:
        reason = "出口查询失败";
        break;
    }
    return runtime_error(reason + "（" + stage + " " + to_string(code) + "）");
}
static Json get(const Clash &c, string host, string path, bool verify, const Allowed &allowed = {}) {
    auto guard = [&] { if (allowed && !allowed()) throw runtime_error("查询已取消"); };
    guard();
    wstring proxy = L"127.0.0.1:" + to_wstring(c.port);
    Http sess(WinHttpOpen(L"ExitLens/0.9.0", WINHTTP_ACCESS_TYPE_NAMED_PROXY, proxy.c_str(),
                          WINHTTP_NO_PROXY_BYPASS, 0),
              WinHttpCloseHandle);
    if (!sess)
        throw queryError(GetLastError(), "初始化");
    // Allow a slow proxy tunnel to finish connecting before giving up.
    if (!WinHttpSetTimeouts(sess.get(), 3000, 8000, 8000, 8000))
        throw queryError(GetLastError(), "超时配置");
    Http conn(WinHttpConnect(sess.get(), wide(host).c_str(), 443, 0), WinHttpCloseHandle);
    if (!conn)
        throw queryError(GetLastError(), "连接");
    Http req(WinHttpOpenRequest(conn.get(), L"GET", wide(path).c_str(), nullptr, WINHTTP_NO_REFERER,
                                WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE | WINHTTP_FLAG_REFRESH),
             WinHttpCloseHandle);
    DWORD disabled = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES;
    if (!req || !WinHttpSetOption(req.get(), WINHTTP_OPTION_DISABLE_FEATURE, &disabled, sizeof(disabled)))
        throw queryError(GetLastError(), "HTTPS");
    guard();
    if (!WinHttpSendRequest(req.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, nullptr, 0, 0, 0))
        throw queryError(GetLastError(), "发送");
    bool valid = !verify;
    auto check = [&]() {
        WINHTTP_CONNECTION_INFO info{};
        info.cbSize = sizeof(info);
        DWORD size = sizeof(info);
        if (!WinHttpQueryOption(req.get(), WINHTTP_OPTION_CONNECTION_INFO, &info, &size))
            return false;
        int port = ntohs(reinterpret_cast<sockaddr_in *>(&info.LocalAddress)->sin_port);
        return port > 0 && matched(control(c, "/connections"), port, host, c.group);
    };
    if (!valid)
        valid = check();
    guard();
    if (!WinHttpReceiveResponse(req.get(), nullptr))
        throw queryError(GetLastError(), "响应");
    if (!valid && !check())
        throw runtime_error("出口未确认，请检查分流规则");
    DWORD status = 0, n = sizeof(status);
    WinHttpQueryHeaders(req.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status,
                        &n, nullptr);
    if (status != 200)
        throw runtime_error(status == 429 ? "额度已用完（HTTP 429）" : "查询服务返回 " + to_string(status));
    string body;
    char data[4096];
    for (;;) {
        guard();
        DWORD got = 0;
        if (!WinHttpReadData(req.get(), data, sizeof(data), &got))
            throw queryError(GetLastError(), "读取");
        if (!got)
            break;
        body.append(data, got);
        if (body.size() > 65536)
            throw runtime_error("响应过大");
    }
    return Json::parse(body);
}
Result probe(const Clash &c, const string &node) {
    Result r;
    r.group = c.group;
    r.node = node;
    auto j = get(c, "api.ipify.org", "/?format=json", true);
    r.ip = j.at("ip").get<string>();
    if (Range(r.ip).size != 32 || r.ip.find('/') != string::npos)
        throw runtime_error("未取得有效 IPv4");
    if (node != current(c, &r.ms))
        throw runtime_error("节点切换中");
    r.verifiedAt = epochNow();
    return r;
}
static string textField(const Json &j, const char *key) {
    return j.contains(key) && j[key].is_string() ? j[key].get<string>() : "";
}
static Meta parseMeta(const Json &rec) {
    Meta m;
    if (rec.contains("location") && rec["location"].is_object()) {
        const auto &loc = rec["location"];
        m.cc = textField(loc, "country_code");
        m.country = textField(loc, "country_name");
        m.city = textField(loc, "city_name");
    }
    bool hosting = false;
    if (rec.contains("detections") && rec["detections"].is_object()) {
        const auto &det = rec["detections"];
        if (det.contains("risk") && det["risk"].is_number_integer()) {
            int risk = det["risk"];
            if (risk >= 0 && risk <= 100)
                m.risk = risk;
        }
        hosting = det.contains("hosting") && det["hosting"] == true;
    }
    string type;
    if (rec.contains("network") && rec["network"].is_object())
        type = textField(rec["network"], "type");
    if (type == "Hosting" || hosting)
        m.kind = "机房";
    else if (type == "Residential")
        m.kind = "住宅";
    else if (type == "Wireless" || type == "Mobile")
        m.kind = "移动";
    else
        m.kind = type.empty() ? "未知" : "其他";
    m.source = "ProxyCheck";
    m.ts = epochNow();
    if (m.risk >= 0) m.riskTs = m.ts;
    return m;
}
Meta lookup(const Clash &c, const string &ip, const Allowed &allowed) {
    auto j = get(c, "proxycheck.io", "/v3/" + ip, false, allowed);
    if (!j.contains(ip) || !j[ip].is_object()) {
        string status = textField(j, "status");
        string msg = textField(j, "message");
        if (!msg.empty())
            throw runtime_error("ProxyCheck " + status + "：" + msg);
        throw runtime_error("ProxyCheck 返回异常（" + (status.empty() ? "无记录" : status) + "）");
    }
    return parseMeta(j[ip]);
}
bool lookupGeoFallback(const Clash &c, const string &ip, Meta &out, string &errOut, const Allowed &allowed) {
    // Only fills missing location when ProxyCheck is temporarily unavailable or rate-limited.
    // Risk stays -1 (honestly unknown) unless ProxyCheck provides a real score.
    try {
        auto j = get(c, "ipwho.is", "/" + ip, false, allowed);
        if (!j.contains("success") || j["success"] != false) {
            Meta m;
            m.cc = textField(j, "country_code");
            m.country = textField(j, "country");
            m.city = textField(j, "city");
            m.source = "ipwho.is";
            m.ts = epochNow();
            if (!m.cc.empty()) {
                out = m;
                return true;
            }
        }
    } catch (const exception &ex) {
        errOut = ex.what();
    } catch (...) {
        errOut = "ipwho.is 查询失败";
    }
    try {
        auto j = get(c, "ipinfo.io", "/" + ip + "/json", false, allowed);
        Meta m;
        m.cc = textField(j, "country");
        m.city = textField(j, "city");
        m.source = "ipinfo.io";
        m.ts = epochNow();
        if (!m.cc.empty()) {
            out = m;
            return true;
        }
    } catch (const exception &ex) {
        if (errOut.empty())
            errOut = ex.what();
    } catch (...) {
        if (errOut.empty())
            errOut = "ipinfo.io 查询失败";
    }
    return false;
}
#ifdef DELAY_DIAGNOSTICS
int main() {
    if (nodeDelay(Json::parse(R"({"alive":true,"history":[{"delay":213},{"delay":173}]})")) != 173 ||
        nodeDelay(Json::parse(R"({"alive":false,"history":[{"delay":173}]})")) != DelayOffline ||
        nodeDelay(Json::parse(R"({"alive":true,"history":[{"delay":125},{"delay":0}]})")) != DelayOffline ||
        nodeDelay(Json::parse(R"({"history":[]})")) != DelayUnknown ||
        nodeDelay(Json::object()) != DelayUnknown)
        return 1;
    cout << "5 history fixtures passed" << endl;
    try {
        int ms = DelayUnknown;
        auto path = current(discover(loadConfig()), &ms);
        cout << "selected leaf: " << !path.empty() << " Clash history ms: " << ms << endl;
        return path.empty();
    } catch (const exception &e) {
        cerr << e.what() << endl;
        return 2;
    }
}
#elif defined(DIAGNOSTICS)
int main() {
    try {
        Config cfg;
        auto c = discover(cfg);
        auto node = current(c);
        cout << "group available: " << !node.empty() << endl;
        auto r = probe(c, node);
        cout << "verified IPv4: " << (Range(r.ip).size == 32) << " Clash history ms=" << r.ms << endl;
        auto m = lookup(c, r.ip);
        cout << "country: " << !m.cc.empty() << " city: " << !m.city.empty() << " type: " << !m.kind.empty()
             << " risk: " << (m.risk >= 0) << endl;
        c.group = "ExitLens-mismatch-test";
        try {
            probe(c, node);
            return 3;
        } catch (const runtime_error &error) {
            if (!string(error.what()).starts_with("出口未确认"))
                throw;
            cout << "mismatched group rejected" << endl;
        }
        return m.risk < 0;
    } catch (exception &e) {
        cerr << e.what() << endl;
        return 2;
    }
}
#endif

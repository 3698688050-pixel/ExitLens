#pragma once
#define _WIN32_WINNT 0x0A00
#define WINVER 0x0A00
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <shlobj.h>
#include <netioapi.h>
#include <algorithm>
#include <array>
#include <string>
#include <vector>
#include <sstream>
#include <stdexcept>
#include <charconv>
#include <memory>
#include <chrono>
#include <map>
#include <ctime>
#include <functional>
using namespace std;
using Clock = chrono::steady_clock;
using namespace std::chrono_literals;
inline wstring wide(const string &s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    wstring r(n, 0);
    if (n)
        MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), r.data(), n);
    return r;
}
inline string utf(const wstring &s) {
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0, nullptr, nullptr);
    string r(n, 0);
    if (n)
        WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), r.data(), n, nullptr, nullptr);
    return r;
}
inline string trim(const string &s) {
    auto i = s.find_first_not_of(" \r\n\t");
    return i == string::npos ? "" : s.substr(i, s.find_last_not_of(" \r\n\t") - i + 1);
}
inline int number(const string &v, int fallback = -1) {
    int x;
    auto [p, e] = from_chars(v.data(), v.data() + v.size(), x);
    return e == errc() && p == v.data() + v.size() ? x : fallback;
}
struct Range {
    array<unsigned char, 16> bytes{};
    int size = 0, bits = 0;
    explicit Range(string s) {
        size_t cut = s.find('/');
        string ip = s.substr(0, cut);
        if (InetPtonA(AF_INET, ip.c_str(), bytes.data()) == 1)
            size = 32;
        else if (InetPtonA(AF_INET6, ip.c_str(), bytes.data()) == 1)
            size = 128;
        bits = cut == string::npos ? size : number(s.substr(cut + 1));
        if (bits < 0 || bits > size)
            size = 0;
    }
    bool matches(const Range &other) const {
        if (!size || size != other.size)
            return false;
        for (int i = 0; i < bits; ++i)
            if ((bytes[i / 8] ^ other.bytes[i / 8]) & (128 >> (i % 8)))
                return false;
        return true;
    }
};
struct Config {
    string group, deny;
    bool changes = true, company = true, high = true, unknown = true, lookup = true, left = true;
    bool fallback = false, diskCache = false;
    int threshold = 90;
    vector<Range> list;
    bool parse() {
        list.clear();
        istringstream input(deny);
        string line;
        while (getline(input, line)) {
            line = trim(line.substr(0, line.find('#')));
            if (line.empty())
                continue;
            Range r(line);
            if (!r.size)
                return false;
            list.push_back(r);
        }
        return threshold >= 1 && threshold <= 100;
    }
    bool denied(const string &ip) const {
        Range r(ip);
        for (auto &d : list)
            if (d.matches(r))
                return true;
        return false;
    }
};
struct Meta {
    string cc, country, city, kind;
    int risk = -1;
    string source;
    long long ts = 0;
    long long riskTs = 0;
};
constexpr long long MetaFreshSeconds = 6 * 3600;
constexpr long long MetaManualRefreshSeconds = 5 * 60;
inline long long epochNow() { return static_cast<long long>(time(nullptr)); }
inline bool freshAt(long long ts, long long now, long long ttl = MetaFreshSeconds) {
    return ts > 0 && ts <= now && now - ts < ttl;
}
inline int currentRisk(const Meta &m, long long now = epochNow()) {
    return freshAt(m.riskTs, now) && m.risk >= 0 && m.risk <= 100 ? m.risk : -1;
}
inline Meta mergeMeta(const Meta &base, const Meta &incoming) {
    Meta out = base;
    if (!incoming.cc.empty())
        out.cc = incoming.cc;
    if (!incoming.country.empty())
        out.country = incoming.country;
    if (!incoming.city.empty())
        out.city = incoming.city;
    if (!incoming.kind.empty() && (incoming.kind != "未知" || out.kind.empty()))
        out.kind = incoming.kind;
    if (incoming.risk >= 0 && incoming.risk <= 100) {
        out.risk = incoming.risk;
        out.riskTs = incoming.riskTs;
    }
    if (!incoming.cc.empty()) {
        out.ts = incoming.ts;
        out.source = incoming.source;
    }
    return out;
}
inline bool needMetaRefresh(long long nowEpoch, bool hasEntry, const Meta &entry, bool requested) {
    const auto ttl = requested ? MetaManualRefreshSeconds : MetaFreshSeconds;
    return !hasEntry || entry.cc.empty() || currentRisk(entry, nowEpoch) < 0 ||
           !freshAt(entry.ts, nowEpoch, ttl) || !freshAt(entry.riskTs, nowEpoch, ttl);
}
// Mihomo stores milliseconds on the selected leaf proxy, not on a Selector.
constexpr int DelayUnknown = -1, DelayOffline = 0;
inline int clashDelay(bool alive, int latest) {
    if (!alive || latest == 0 || latest == 65535)
        return DelayOffline;
    return latest > 0 && latest < 65535 ? latest : DelayUnknown;
}
inline wstring delayText(int ms) {
    if (ms == DelayOffline)
        return L"断连";
    if (ms == DelayUnknown)
        return L"未测速";
    return to_wstring(ms) + L" ms";
}
struct Result {
    string group, node, ip, error, metaError;
    int ms = DelayUnknown;
    Meta meta;
    bool checking = false, delayOnly = false, metadataOnly = false;
    long long verifiedAt = 0;
};
inline chrono::seconds retryDelay(int failures) {
    if (failures <= 2)
        return 10s;
    return failures == 3 ? 30s : 60s;
}
inline chrono::seconds metaRetryDelay(int failures) {
    if (failures <= 1)
        return 10s;
    if (failures == 2)
        return 20s;
    if (failures == 3)
        return 45s;
    return failures == 4 ? 120s : 300s;
}
inline bool isRateLimitError(const string &msg) {
    return msg.find("429") != string::npos || msg.find("额度") != string::npos ||
           msg.find("denied") != string::npos || msg.find("rate") != string::npos;
}
inline bool shouldRetryMeta(Clock::time_point nowAt, Clock::time_point retryAt, bool rateLimited,
                            bool requested, const string &currentIp, const string &failedIp) {
    if (nowAt >= retryAt)
        return true;
    if (rateLimited)
        return false;
    return requested || (!failedIp.empty() && currentIp != failedIp);
}
enum Alert { CHANGED = 1, FORBIDDEN = 2, RISK = 4, LOST = 8 };
struct Monitor {
    string last;
    int active = 0, failures = 0;
    bool outageNotified = false, recovering = false;
    Clock::time_point recoveryStart{};
    int update(const Result &r, const Config &c, Clock::time_point nowAt = Clock::now()) {
        if (r.checking || r.delayOnly)
            return 0;
        if (r.ip.empty()) {
            recovering = false;
            if (++failures >= 3 && c.unknown && !outageNotified) {
                outageNotified = true;
                return LOST;
            }
            return 0;
        }
        // A brief recovery must not re-arm a second popup for the same outage.
        // Metadata for a previously published probe is not another connectivity check.
        if (outageNotified && !r.metadataOnly) {
            if (!recovering) {
                recovering = true;
                recoveryStart = nowAt;
            } else if (nowAt - recoveryStart >= 45s) {
                outageNotified = recovering = false;
            }
        }
        failures = 0;
        bool changed = !last.empty() && last != r.ip;
        if (changed)
            active = 0;
        int score = currentRisk(r.meta);
        int now =
            (c.company && c.denied(r.ip) ? FORBIDDEN : 0) | (c.high && score >= c.threshold ? RISK : 0);
        int fired = (now & ~active) | (changed && c.changes ? CHANGED : 0);
        if (score < 0 && c.high)
            now |= active & RISK;
        last = r.ip;
        active = now;
        return fired;
    }
};
struct Clash {
    wstring pipe;
    int port = 0;
    string group;
};
Clash discover(const Config &);
string current(const Clash &, int *ms = nullptr);
Result probe(const Clash &, const string &);
using Allowed = function<bool()>;
Meta lookup(const Clash &, const string &, const Allowed &allowed = {});
bool lookupGeoFallback(const Clash &, const string &, Meta &out, string &errOut, const Allowed &allowed);
map<string, Meta> loadMetaCache();
bool saveMetaCache(const map<string, Meta> &);
bool clearMetaCache();
Config loadConfig();
bool saveConfig(const Config &);

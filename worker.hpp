#pragma once
#include "core.hpp"
#include <thread>
#include <mutex>
#include <atomic>
#include <condition_variable>
#include <optional>
#include <deque>
constexpr UINT UPDATE_UI = WM_APP + 19;
struct Worker {
    HWND window = nullptr;
    HANDLE wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    mutex lock;
    Config cfg;
    atomic_uint revision{0};
    deque<pair<unsigned, Result>> results;
    struct Job {
        unsigned rev, generation;
        Clash clash;
        Result result;
        bool fallback;
        Clock::time_point due;
    };
    condition_variable ready;
    optional<Job> pending;
    unsigned generation = 0;
    map<string, Meta> cache;
    string failedIp, lastError;
    int failures = 0;
    bool limited = false;
    Clock::time_point retry{};
    // Test fixtures can replace these calls without starting Clash or accessing the network.
    decltype(&lookup) query = lookup;
    decltype(&lookupGeoFallback) locate = lookupGeoFallback;
    decltype(&saveMetaCache) persist = saveMetaCache;
    ~Worker() { if (wake) CloseHandle(wake); }
    void refresh() { SetEvent(wake); }
    void invalidateLocked() {
        ++generation;
        pending.reset();
        ready.notify_one();
    }
    bool configure(const Config &c, bool erase = false) {
        bool cleared = true;
        {
            lock_guard g(lock);
            if (erase || !c.lookup || c.fallback != cfg.fallback) cache.clear();
            cfg = c;
            ++revision;
            invalidateLocked();
            results.clear();
            if (erase) cleared = clearMetaCache();
        }
        refresh();
        return cleared;
    }
    void publishLocked(unsigned rev, const Result &r) {
        results.emplace_back(rev, r);
        if (window) PostMessageW(window, UPDATE_UI, 0, 0);
    }
    void publish(unsigned rev, const Result &r) {
        lock_guard g(lock);
        if (revision != rev) return;
        if (!r.delayOnly) invalidateLocked();
        publishLocked(rev, r);
    }
    void verified(unsigned rev, const Clash &clash, Result r, bool requested) {
        lock_guard g(lock);
        if (rev != revision) return;
        invalidateLocked();
        if (cfg.lookup) {
            auto it = cache.find(r.ip);
            if (it != cache.end()) r.meta = it->second;
            if (needMetaRefresh(epochNow(), it != cache.end(), r.meta, requested)) {
                auto now = Clock::now();
                bool immediate = shouldRetryMeta(now, retry, limited, requested, r.ip, failedIp);
                if (!immediate) r.metaError = lastError;
                pending = Job{rev, generation, clash, r, cfg.fallback, immediate ? now : retry};
                ready.notify_one();
            }
        }
        // Always enqueue the verified IP before the corresponding metadata.
        publishLocked(rev, r);
    }
    bool validLocked(const Job &job) const {
        return cfg.lookup && revision == job.rev && generation == job.generation;
    }
    void enrich(Job job) {
        Allowed allowed = [&] { lock_guard g(lock); return validLocked(job); };
        if (!allowed()) return;
        Result &r = job.result;
        r.metadataOnly = true;
        r.metaError.clear();
        bool changed = false, missingLocation = false;
        try {
            auto incoming = query(job.clash, r.ip, allowed);
            if (!allowed()) return;
            if (currentRisk(incoming) < 0) r.metaError = "ProxyCheck 未返回有效风险分";
            else if (incoming.cc.empty()) {
                missingLocation = true;
                r.metaError = "ProxyCheck 未返回位置";
            }
            r.meta = mergeMeta(r.meta, incoming);
            changed = !incoming.cc.empty() || incoming.risk >= 0;
        } catch (const exception &ex) {
            r.metaError = ex.what();
            if (r.metaError.size() > 110 || r.metaError.starts_with("[json")) r.metaError = "接口数据异常";
        } catch (...) { r.metaError = "风险查询失败"; }
        if (job.fallback && r.meta.cc.empty() && allowed()) {
            // A valid risk score must reach the alarm before any slow location fallback.
            if (missingLocation) {
                lock_guard g(lock);
                if (!validLocked(job)) return;
                publishLocked(job.rev, r);
            }
            Meta geo;
            string err;
            if (locate(job.clash, r.ip, geo, err, allowed)) {
                r.meta = mergeMeta(r.meta, geo);
                changed = true;
                if (missingLocation) r.metaError.clear();
            }
        }
        lock_guard g(lock);
        if (!validLocked(job)) return;
        if (changed) {
            if (cache.size() >= 128 && !cache.count(r.ip)) {
                auto oldest = min_element(cache.begin(), cache.end(), [](const auto &a, const auto &b) {
                    return max(a.second.ts, a.second.riskTs) < max(b.second.ts, b.second.riskTs);
                });
                cache.erase(oldest);
            }
            cache[r.ip] = r.meta;
            if (cfg.diskCache) persist(cache);
        }
        lastError = r.metaError;
        if (lastError.empty()) {
            failedIp.clear();
            limited = false;
            failures = 0;
            retry = {};
        } else {
            if (failedIp != r.ip) failures = 0;
            failedIp = r.ip;
            limited = isRateLimitError(lastError);
            retry = Clock::now() + (limited ? 15min : metaRetryDelay(++failures));
            job.due = retry;
            pending = job;
        }
        publishLocked(job.rev, r);
    }
    void runMetadata(stop_token stop) {
        stop_callback interrupt(stop, [this] { lock_guard g(lock); ready.notify_one(); });
        unique_lock g(lock);
        while (!stop.stop_requested()) {
            if (!pending) { ready.wait(g); continue; }
            const auto due = pending->due;
            if (Clock::now() < due) { ready.wait_until(g, due); continue; }
            Job job = move(*pending);
            pending.reset();
            g.unlock();
            enrich(move(job));
            g.lock();
        }
    }
    void run() {
        string last;
        int lastDelay = DelayUnknown, failedProbes = 0;
        bool clashWasDown = false;
        unsigned lastRev = 0;
        auto next = Clock::now();
        bool force = true;
        for (;;) {
            if (!force) force = WaitForSingleObject(wake, 3000) == WAIT_OBJECT_0;
            Config c;
            unsigned rev;
            {
                lock_guard g(lock);
                c = cfg;
                rev = revision;
            }
            if (rev != lastRev) {
                lastRev = rev;
                last.clear();
                failedProbes = 0;
            }
            Result r;
            bool requested = force;
            force = false;
            try {
                auto clash = discover(c);
                r.group = clash.group;
                r.node = current(clash, &r.ms);
                if (r.node.empty()) throw runtime_error("请选择代理组而非单个节点");
                if (clashWasDown) {
                    clashWasDown = false;
                    requested = true;
                }
                string path = r.group + "\n" + r.node + "\n" + to_string(clash.port) + utf(clash.pipe);
                if (!requested && path == last && Clock::now() < next) {
                    if (r.ms != lastDelay) {
                        lastDelay = r.ms;
                        r.delayOnly = true;
                        publish(rev, r);
                    }
                    continue;
                }
                if (path != last) failedProbes = 0;
                last = path;
                r.checking = true;
                publish(rev, r);
                r = probe(clash, r.node);
                failedProbes = 0;
                next = Clock::now() + 60s;
                lastDelay = r.ms;
                verified(rev, clash, move(r), requested);
            } catch (const exception &ex) {
                r.checking = false;
                r.ip.clear();
                r.error = ex.what();
                if (r.error.starts_with("Clash 未运行") || r.error == "节点不可用" ||
                    r.error == "Clash 接口读取失败" || r.error == "Clash 接口超时") {
                    r.ms = DelayOffline;
                    last.clear();
                    clashWasDown = true;
                }
                if (r.error.size() > 110 || r.error.starts_with("[json")) r.error = "接口数据异常";
                next = Clock::now() + retryDelay(++failedProbes);
                lastDelay = r.ms;
                publish(rev, r);
            }
        }
    }
};

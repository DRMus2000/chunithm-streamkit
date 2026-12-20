// chunithm-streamkit — flow.h
// 场景流程状态（模式选择 / 选歌 / 游玩 / 结算 …）。
//
// 定位方式：游戏里有一个「流程对象」，第一个字段是指向 vtable 的指针，
//   vptr  = 模块基址 + 0x1529E48（.rdata 里，exe 未开 ASLR，基址固定 0x400000）
//   +0x10 = 当前场景索引（0..16）
//   +0x18 = 场景总数（必须是 17，用来排除已释放的残留对象）
// 对象只在进入游玩流程后存在，所以找不到时保持 flow_ok=false。
//
// 扫描放在独立线程里，避免 1GB 级堆扫描卡住 33ms 的采样循环。
#pragma once
#include <windows.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>
#include "log.h"
#include "memory.h"
#include "state.h"
#include "util.h"

namespace csk {

// vptr 相对模块基址的 RVA
constexpr uintptr_t kFlowVptrRva = 0x1529E48;
constexpr uint32_t kFlowStateCount = 17;

// 场景索引 → 分组（前端据此上色；名称由前端本地化）
inline const char* FlowGroup(int idx) {
    if (idx == 11) return "play";
    if (idx == 12 || idx == 13 || idx == 14) return "result";
    if (idx >= 0 && idx <= 10) return "menu";
    return "event";
}

// 扫描本进程私有可写内存，找流程对象；返回对象地址，找不到返回 0。
inline uintptr_t ScanFlowObject(uintptr_t vptr) {
    if (!vptr) return 0;
    const uint32_t want = (uint32_t)vptr;
    std::vector<uint8_t> buf(1 << 20);
    uintptr_t cur = 0x10000;
    // 32 位 LAA 进程的私有堆可越过 2GB，必须扫完整 4GB 用户空间。
    while (cur < 0xFFFF0000) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (!VirtualQuery((LPCVOID)cur, &mbi, sizeof(mbi))) break;
        uintptr_t base = (uintptr_t)mbi.BaseAddress;
        size_t size = mbi.RegionSize;
        if (size == 0) break;
        uintptr_t next = base + size;
        bool writable = (mbi.Protect & 0xFF) == PAGE_READWRITE ||
                        (mbi.Protect & 0xFF) == PAGE_WRITECOPY;
        if (mbi.State == MEM_COMMIT && mbi.Type == MEM_PRIVATE && writable &&
            size <= (64u << 20)) {
            for (size_t off = 0; off < size;) {
                size_t n = (size - off < buf.size()) ? (size - off) : buf.size();
                if (!SafeRead(base + off, buf.data(), n)) break;
                // 每 1MB 让出一次 CPU：单次扫描不再长时间霸占内存带宽
                Sleep(1);
                for (size_t i = 0; i + 0x20 <= n; i += 4) {
                    uint32_t v = 0;
                    memcpy(&v, buf.data() + i, 4);
                    if (v != want) continue;
                    uint32_t state = 0, count = 0;
                    uintptr_t obj = base + off + i;
                    if (!SafeReadT(obj + 0x10, state)) continue;
                    if (!SafeReadT(obj + 0x18, count)) continue;
                    if (count == kFlowStateCount && state <= 0x20) return obj;
                }
                off += n;
            }
        }
        cur = next;
    }
    return 0;
}

// 只有真正的谱面活动才允许暂停扫描。Snapshot::in_game 为了显示兼容是粘性的
// （结算后分数/判定计数仍可能保留），不能单独拿它决定暂停，否则流程对象一失效
// 就再也等不到重扫。
inline bool FlowShouldPause(const Snapshot& snap) {
    return snap.in_game && snap.chart_active;
}

// 暂停是一份有上限的租约：即便 chart_active 本身卡在 true，也会周期性醒来重试，
// 不会永远失联。扫描失败后的退避也在这里统一计算。
constexpr uint32_t kFlowRetryMinMs = 500;
constexpr uint32_t kFlowRetryMaxMs = 30000;
constexpr uint32_t kFlowPausedLeaseMs = 15000;

inline bool FlowScanDue(bool hasObj, bool paused, uint32_t pausedElapsedMs) {
    return !hasObj && (!paused || pausedElapsedMs >= kFlowPausedLeaseMs);
}

inline uint32_t FlowNextRetryMs(uint32_t previousMs) {
    if (previousMs < kFlowRetryMinMs) return kFlowRetryMinMs;
    uint32_t next = previousMs * 2;
    return next > kFlowRetryMaxMs ? kFlowRetryMaxMs : next;
}

class FlowWatcher {
public:
    ~FlowWatcher() { Stop(); }

    void Start(uintptr_t vptr) {
        vptr_ = vptr;
        stop_ = false;
        immediate_ = false;
        obj_ = 0;
        backoff_ = kFlowRetryMinMs;
        th_ = std::thread([this] { Loop(); });
    }

    void Stop() {
        stop_ = true;
        immediate_ = true;
        cv_.notify_all();
        if (th_.joinable() && th_.get_id() != std::this_thread::get_id()) th_.join();
    }

    // 仅在实际谱面进行中暂停（避免白白吃内存带宽）。由 paused -> running
    // 时立刻唤醒并清零退避，不等上一轮 Sleep(30s) 走完。
    void SetPaused(bool p) {
        bool old = paused_.exchange(p, std::memory_order_acq_rel);
        if (old == p) return;
        if (p) {
            pausedSince_.store(now_ms(), std::memory_order_relaxed);
        } else {
            backoff_.store(kFlowRetryMinMs, std::memory_order_relaxed);
            immediate_.store(true, std::memory_order_release);
        }
        cv_.notify_all();
    }

    // 每次采样调用：只读 4 字节，开销可忽略
    void Sample(Snapshot& snap) {
        uintptr_t obj = obj_.load(std::memory_order_relaxed);
        if (!obj) {
            snap.flow_ok = false;
            snap.flow_index = -1;
            return;
        }
        // 每次采样都校验对象身份：vptr 必须还是我们的 vtable，状态总数必须还是 17。
        // 否则说明对象已释放、内存被别的对象复用（实测会读到假状态，比如一直停在 16）。
        // 每 10 次采样做一次身份校验（vptr/状态总数），平时只读状态
        uint32_t state = 0;
        if ((tick_++ % 10) == 0) {
            uint32_t vptr = 0, count = 0;
            if (!SafeReadT(obj, vptr) || vptr != (uint32_t)vptr_ ||
                !SafeReadT(obj + 0x18, count) || count != kFlowStateCount) {
                Invalidate();
                snap.flow_ok = false;
                snap.flow_index = -1;
                return;
            }
        }
        if (!SafeReadT(obj + 0x10, state) || state > 16) {
            Invalidate();
            snap.flow_ok = false;
            snap.flow_index = -1;
            return;
        }
        if ((int)state != last_) {
            last_ = (int)state;
            since_ = now_ms();
        }
        snap.flow_ok = true;
        snap.flow_index = (int)state;
        snap.flow_since = since_;
    }

private:
    void Invalidate() {
        obj_.store(0, std::memory_order_release);
        last_ = -1;
        backoff_.store(kFlowRetryMinMs, std::memory_order_relaxed);
        immediate_.store(true, std::memory_order_release);
        cv_.notify_all();
    }

    void Loop() {
        // 扫描要力争在切场景的几百毫秒内跑完，空闲优先级会被饿死
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        std::unique_lock<std::mutex> lk(waitMx_);
        uint32_t nextScanAt = 0;
        while (!stop_) {
            if (immediate_.exchange(false, std::memory_order_acq_rel)) nextScanAt = 0;
            uintptr_t obj = obj_.load(std::memory_order_acquire);
            bool paused = paused_.load(std::memory_order_acquire);
            uint32_t now = now_ms();
            uint32_t pausedElapsed = now - pausedSince_.load(std::memory_order_relaxed);
            bool due = FlowScanDue(obj == 0, paused && vptr_ != 0, pausedElapsed);
            if (vptr_ && due && (int32_t)(now - nextScanAt) >= 0) {
                lk.unlock();
                uint32_t t0 = GetTickCount();
                uintptr_t o = ScanFlowObject(vptr_);
                uint32_t dt = GetTickCount() - t0;
                lk.lock();
                if (o) {
                    obj_.store(o, std::memory_order_release);
                    backoff_.store(kFlowRetryMinMs, std::memory_order_relaxed);
                    L().Info("flow: object %p (scan %ums)", (void*)o, dt);
                } else {
                    uint32_t nextRetry = FlowNextRetryMs(backoff_.load(std::memory_order_relaxed));
                    backoff_.store(nextRetry, std::memory_order_relaxed);
                    // 暂停租约内的试探失败：重新计时，下一次仍先等完整租约。
                    if (paused) pausedSince_.store(now_ms(), std::memory_order_relaxed);
                    L().Debug("flow: not found (scan %ums), next try in %ums", dt, nextRetry);
                }
                nextScanAt = now_ms() + backoff_.load(std::memory_order_relaxed);
                continue;
            }
            // 睡到下次重试；运行态不受暂停租约限制，最长睡 1 秒以便及时响应唤醒。
            uint32_t sleepMs = 1000;
            if (vptr_ && obj == 0) {
                now = now_ms();
                if (!paused) {
                    int32_t remain = (int32_t)(nextScanAt - now);
                    sleepMs = remain > 0 ? ((uint32_t)remain < 1000 ? (uint32_t)remain : 1000) : 1;
                } else {
                    pausedElapsed = now - pausedSince_.load(std::memory_order_relaxed);
                    if (pausedElapsed < kFlowPausedLeaseMs) {
                        uint32_t remain = kFlowPausedLeaseMs - pausedElapsed;
                        sleepMs = remain < 1000 ? remain : 1000;
                    }
                }
            }
            cv_.wait_for(lk, std::chrono::milliseconds(sleepMs),
                         [this] { return stop_.load() || immediate_.load(); });
        }
    }

    uintptr_t vptr_ = 0;
    std::atomic<uintptr_t> obj_{0};
    std::atomic<bool> stop_{false};
    std::atomic<bool> immediate_{false};
    int last_ = -1;
    uint32_t since_ = 0;
    std::thread th_;
    std::mutex waitMx_;
    std::condition_variable cv_;
    std::atomic<bool> paused_{false};
    std::atomic<uint32_t> pausedSince_{0};
    std::atomic<uint32_t> backoff_{kFlowRetryMinMs};
    uint32_t tick_ = 0;
};

} // namespace csk

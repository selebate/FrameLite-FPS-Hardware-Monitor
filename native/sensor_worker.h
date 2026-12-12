#pragma once

#include "hardware.h"
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

namespace fl {

// One UI owner, one sampling thread. Hardware and its driver handles stay on
// the sampling thread. A window notification carries no pointer or sample data.
template<class Backend, unsigned idleMs = 30000>
class SensorSampler {
    using Clock = std::chrono::steady_clock;
    using Time = Clock::time_point;
    using Ms = std::chrono::milliseconds;
    struct Context {
        std::mutex lock;
        std::condition_variable wake;
        HWND sink = nullptr;
        Mask mask = 0, removed = 0;
        Ms period{1000};
        Time due{}, started{}, published{};
        uint64_t revision = 0;
        bool quit = false, unread = false;
        Samples last;
    };
    std::unique_ptr<Context> context_;
    std::thread thread_;

    static void run(Context* ctx) {
        std::optional<Backend> hardware;
        Mask warming = 0;
        Time warmAt{};
        std::unique_lock<std::mutex> guard(ctx->lock);
        while (!ctx->quit) {
            if (!ctx->mask) {
                auto resume = [&] { return ctx->quit || ctx->mask; };
                if (!hardware) ctx->wake.wait(guard, resume);
                else if (!ctx->wake.wait_for(guard, Ms(idleMs), resume)) {
                    // A long pause releases the handles on their owning thread.
                    // No periodic wake-ups after this single idle deadline.
                    guard.unlock();
                    hardware.reset();
                    guard.lock();
                }
                continue;
            }
            const auto planned = ctx->due;
            const auto now = Clock::now();
            // Don't insert an extra read immediately before a regular poll.
            const bool supplement = warming && std::max(now,warmAt) + Ms(125) < planned;
            const auto deadline = supplement ? warmAt : planned;
            if (now < deadline) {
                ctx->wake.wait_until(guard, deadline);
                continue; // stop, mask and interval changes all interrupt this wait
            }
            const auto revision = ctx->revision;
            const Mask mask = ctx->mask;
            // A mask change can supersede a pending baseline. Re-prime those
            // counters instead of reading a potentially millisecond-long gap.
            const auto removed = std::exchange(ctx->removed, Mask{}) |
                                 (ctx->started == Time{} ? warming : 0);
            const auto period = ctx->period;
            Samples value{};
            if (supplement) value = ctx->last;
            else {
                ctx->started = now;
                ctx->due = planned + period;
            }
            guard.unlock();

            Mask nextWarm = 0;
            try {
                if (!hardware) hardware.emplace();
                if (removed) hardware->resetDeltas(removed);
                if (supplement) hardware->windowsDeltas(value, warming);
                else value = hardware->sample(mask, unsigned(period.count()), &nextWarm);
            } catch (...) { value = {}; nextWarm = 0; }
            for (int i = 0; i < SensorCount; ++i) {
                if (!(mask & bit(SensorId(i))) || !std::isfinite(value.data[i].value))
                    value.data[i] = {};
            }

            guard.lock();
            if (ctx->quit) break;
            warming = 0;
            if (revision != ctx->revision) {
                ctx->removed |= nextWarm;
                continue; // different mask during a driver call
            }
            const auto finished = Clock::now();
            if (!supplement) {
                warming = nextWarm & mask;
                warmAt = finished + Ms(225);
                // Skip missed slots after a stall without shifting normal polls
                // when a one-shot Windows counter read is inserted.
                const auto earliest = (std::max)(finished + Ms(10), now + ctx->period / 2);
                if (ctx->due < earliest)
                    ctx->due += ctx->period * (1 + (earliest - ctx->due) / ctx->period);
            }
            ctx->last = value; // An empty result must also clear old readings.
            ctx->published = finished;
            ctx->unread = true;
            if (ctx->sink) PostMessageW(ctx->sink, WM_APP + 4, 0, 0);
        }
    }

public:
    ~SensorSampler() { stop(); }
    void start(Mask mask, unsigned intervalMs, HWND sink) {
        mask &= allSensors;
        if (!mask && !context_) return;
        const Ms period{std::clamp(intervalMs, 250u, 60000u)};
        if (!context_) {
            auto ctx = std::make_unique<Context>();
            ctx->mask = mask;
            ctx->period = period;
            ctx->sink = sink;
            ctx->due = Clock::now();
            try { thread_ = std::thread(run, ctx.get()); }
            catch (const std::system_error&) { return; }
            context_ = std::move(ctx);
            return;
        }
        auto& ctx = *context_;
        std::lock_guard<std::mutex> guard(ctx.lock);
        const bool changedWindow = ctx.sink != sink;
        ctx.sink = sink;
        if (ctx.mask != mask) {
            ++ctx.revision;
            constexpr Mask effective = bit(CpuEff) | effectiveClocks;
            // All effective-frequency counters share the same APERF sweep.
            ctx.removed |= ctx.mask & ~mask & ((mask & effective) ? ~effective : allSensors);
            ctx.mask = mask;
            ctx.unread = false;
            ctx.started = {};
            ctx.due = Clock::now();
        } else {
            if (changedWindow && sink && ctx.unread) PostMessageW(sink, WM_APP + 4, 0, 0);
            if (ctx.period == period) return;
            // Rebase on the last actual sample. Rapid interval edits should
            // neither starve sampling nor cause a burst of extra reads.
            ctx.due = (std::max)(Clock::now(), ctx.started + period);
        }
        ctx.period = period;
        ctx.wake.notify_one();
    }

    bool read(Samples& latest) {
        if (!context_) return false;
        auto& ctx = *context_;
        std::lock_guard<std::mutex> guard(ctx.lock);
        if (!ctx.unread) return false;
        ctx.unread = false;
        // Ignore a delayed notification after a long suspension. Reading
        // newly invalid data once is different from receiving no update.
        latest = Clock::now() - ctx.published > (std::max)(Ms(1500), 2 * ctx.period)
            ? Samples{} : ctx.last;
        return true;
    }

    void stop() {
        if (!context_) return;
        auto ctx = std::move(context_);
        {
            std::lock_guard<std::mutex> guard(ctx->lock);
            ctx->quit = true;
            ctx->sink = nullptr;
        }
        ctx->wake.notify_one();
        // Only shutdown waits. Never leave a detached owner of process-global
        // driver state behind for another sampler to race with.
        thread_.join();
    }
};
using SensorsWorker = SensorSampler<Hardware>;
} // namespace fl

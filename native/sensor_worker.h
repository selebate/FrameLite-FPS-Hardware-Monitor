#pragma once

#include "hardware.h"
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

namespace fl {

// One UI owner, one sampling thread. Hardware and its driver handles stay on
// the sampling thread. A window notification carries no pointer or sample data.
class SensorsWorker {
    using Clock = std::chrono::steady_clock;
    using Time = Clock::time_point;
    using Ms = std::chrono::milliseconds;
    struct Context {
        std::mutex lock;
        std::condition_variable wake;
        HWND sink = nullptr;
        Mask mask = 0;
        Ms period{1000};
        Time due{}, started{}, published{};
        uint64_t revision = 0;
        bool quit = false, unread = false;
        Samples last;
    };
    std::shared_ptr<Context> context_;
    std::thread thread_;

    static void run(std::shared_ptr<Context> ctx) {
        Hardware hardware;
        std::unique_lock<std::mutex> guard(ctx->lock);
        while (!ctx->quit) {
            const auto planned = ctx->due;
            const auto now = Clock::now();
            if (now < planned) {
                ctx->wake.wait_until(guard, planned);
                continue; // stop, mask and interval changes all interrupt this wait
            }
            const auto revision = ctx->revision;
            const Mask mask = ctx->mask;
            ctx->started = now;
            ctx->due = planned + ctx->period;
            guard.unlock();

            Samples value{};
            try { value = hardware.sample(mask); }
            catch (...) { value = {}; }
            for (int i = 0; i < SensorCount; ++i) {
                if (!(mask & bit(SensorId(i))) || !std::isfinite(value.data[i].value))
                    value.data[i] = {};
            }

            guard.lock();
            if (ctx->quit) break;
            if (revision != ctx->revision) continue; // different mask during a driver call
            const auto finished = Clock::now();
            // Keep the original phase during normal operation. Skip missed
            // slots after a stall instead of issuing back-to-back driver calls.
            const auto earliest = (std::max)(finished + Ms(10), now + ctx->period / 2);
            if (ctx->due < earliest)
                ctx->due += ctx->period * (1 + (earliest - ctx->due) / ctx->period);
            ctx->last = value; // An empty result must also clear old readings.
            ctx->published = finished;
            ctx->unread = true;
            if (ctx->sink) PostMessageW(ctx->sink, WM_APP + 4, 0, 0);
        }
    }

public:
    ~SensorsWorker() { stop(); }
    void start(Mask mask, unsigned intervalMs, HWND sink) {
        mask &= allSensors;
        if (!mask) { stop(); return; }
        const Ms period{std::clamp(intervalMs, 250u, 60000u)};
        if (!context_) {
            auto ctx = std::make_shared<Context>();
            ctx->mask = mask;
            ctx->period = period;
            ctx->sink = sink;
            ctx->due = Clock::now();
            try { thread_ = std::thread(run, ctx); }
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
        // A stalled driver must not freeze the UI. The thread owns its context
        // until the call returns and can no longer publish to this window.
        if (WaitForSingleObject(thread_.native_handle(), 500) == WAIT_OBJECT_0) thread_.join();
        else thread_.detach();
    }
};
} // namespace fl

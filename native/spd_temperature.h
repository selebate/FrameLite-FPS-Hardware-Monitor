#pragma once

#include "sensors.h"

namespace fl {

// SPD5118 temperature logic only. The caller owns synchronization and supplies a
// fixed read callback. This class has no driver, port, page or write interface.
class SpdTemperature {
    using Clock = uint64_t (*)();
    static uint64_t ticks() { return GetTickCount64(); }
    static constexpr uint64_t cacheMs = 3000, retryMs = 60000, budgetMs = 100;
    static constexpr SensorId targets[] = {Dimm1, Dimm2, Dimm3, Dimm4, RamHot};
    struct Hub {
        unsigned address = 0;
        SensorValue reading{};
        uint64_t retry = 0;
    };
    std::array<Hub, 8> hubs_{};
    unsigned count_ = 0;
    uint64_t updated_ = 0, due_ = 0;
    Clock now_ = ticks;

    static bool decode(uint16_t word, double& celsius) {
        // JEDEC SPD5118 MR49:MR50, low byte first. Linux hwmon/spd5118.c
        // interprets bits 12:2 as signed quarter-degrees, ignoring status bits.
        if (word == 0xffff) return false;
        int quarters = (word >> 2) & 0x7ff;
        if (quarters & 0x400) quarters -= 0x800;
        celsius = quarters * 0.25;
        return celsius >= -40.0 && celsius <= 125.0;
    }

    template<class Read>
    void refresh(uint64_t start, Read& read) {
        const bool discover = !count_;
        const unsigned limit = discover ? 8 : count_;
        bool timedOut = false;
        auto expired = [&]() {
            const uint64_t now = now_();
            return now < start || now - start > budgetMs;
        };
        auto get = [&](unsigned address, unsigned reg, bool word, uint16_t& result) {
            if (expired()) { timedOut = true; return false; }
            return read(address, reg, word, result);
        };

        for (unsigned i = 0; i < limit && !timedOut; ++i) {
            if (!discover && start < hubs_[i].retry) continue;
            const unsigned address = discover ? 0x50u + i : hubs_[i].address;
            uint16_t v = 0;
            // Identity and capability must match, even after an earlier success.
            // Never switch page or enable a disabled sensor in order to get data.
            const bool supported =
                get(address, 0, false, v) && v == 0x51 &&
                get(address, 1, false, v) && v == 0x18 &&
                get(address, 5, false, v) && (v == 2 || v == 3);
            if (discover && !supported) continue;
            auto& hub = hubs_[discover ? count_++ : i];
            hub.address = address;
            double value = 0;
            if (supported && get(address, 0x1a, false, v) && v == 0 &&
                get(address, 0x31, true, v) && decode(v, value)) {
                hub.reading = {value, Origin::Pawn};
                hub.retry = 0;
            } else {
                // Preserve the missing position instead of renumbering all later DIMMs.
                hub.reading = {};
                hub.retry = start + retryMs;
            }
        }
        const uint64_t end = now_();
        updated_ = end;
        if (timedOut || end < start || end - start > budgetMs) {
            if (discover) count_ = 0; // do not freeze a partially enumerated address map
            for (auto& hub : hubs_) hub.reading = {};
            due_ = end + retryMs;
        } else {
            due_ = end + (count_ ? cacheMs : retryMs);
        }
    }

public:
    SpdTemperature() = default;
    explicit SpdTemperature(Clock clock) : now_(clock ? clock : ticks) {}
    void clear() {
        hubs_ = {};
        count_ = 0;
        updated_ = due_ = 0;
    }

    template<class Read>
    void sample(Samples& out, Mask mask, Read read) {
        // Numbering is ascending hub address, not a motherboard slot label.
        // Do not combine numbering schemes or query hardware behind a live source.
        bool requested = false;
        for (SensorId id : targets) {
            if (out.data[id].valid()) return;
            if (mask & bit(id)) requested = true;
        }
        if (!requested) return;
        const uint64_t now = now_();
        if (now < updated_) { clear(); return; }
        if (now >= due_) refresh(now, read);
        SensorValue hottest{};
        for (unsigned i = 0; i < count_; ++i) {
            const auto& v = hubs_[i].reading;
            if (!v.valid()) continue;
            if (i < 4 && (mask & bit(targets[i]))) out.data[targets[i]] = v;
            if (!hottest.valid() || v.value > hottest.value) hottest = v;
        }
        if (mask & bit(RamHot)) out.data[RamHot] = hottest;
    }
};

} // namespace fl

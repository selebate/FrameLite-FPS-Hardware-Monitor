#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace fl {

// One instance per process. Events from separate swap chains never share a clock.
class PresentFrames {
    static constexpr size_t slots = 8;
    static constexpr size_t votes = 32;
    static constexpr size_t pending = 64;
    struct Chain {
        uint64_t id = 0, first = 0, last = 0;
        unsigned hits = 0, intervals = 0;
        std::array<uint32_t, pending> tail{};
        size_t next = 0;
    };
    uint64_t frequency_;
    std::array<Chain, slots> chains_{}; // index zero is always the primary
    size_t used_ = 0;
    std::array<unsigned char, votes> history_{}; // slot index + 1, zero is vacant
    size_t cursor_ = 0;

    bool ready(const Chain& c) const noexcept {
        // At least four same-chain intervals covering at least 25 ms.
        return c.intervals >= 4 && c.last - c.first >= frequency_ / 40 + (frequency_ % 40 != 0);
    }

    uint32_t micros(uint64_t delta) const noexcept {
        // Exact half-up rounding in the common case. QPC origins can be far above
        // 2^53, so subtract the timestamps before converting them to any other unit.
        constexpr uint64_t limit = (std::numeric_limits<uint32_t>::max)();
        const uint64_t half = frequency_ / 2;
        if (delta <= ((std::numeric_limits<uint64_t>::max)() - half) / 1000000) {
            const uint64_t us = (delta * 1000000 + half) / frequency_;
            if (us > limit) return 0;
            return us ? static_cast<uint32_t>(us) : 1;
        }
        const double us = static_cast<double>(delta) * 1e6 / static_cast<double>(frequency_) + 0.5;
        if (us >= static_cast<double>(limit) + 1.0) return 0;
        return us >= 1.0 ? static_cast<uint32_t>(us) : 1;
    }

    void vote(size_t index) noexcept {
        auto& old = history_[cursor_];
        if (old) --chains_[old - 1].hits;
        old = static_cast<unsigned char>(index + 1);
        ++chains_[index].hits;
        cursor_ = (cursor_ + 1) % votes;
    }

    void begin(size_t index, uint64_t id, uint64_t time) noexcept {
        if (chains_[index].hits) {
            for (auto& entry : history_) if (entry == index + 1) entry = 0;
        }
        chains_[index] = {};
        chains_[index].id = id;
        chains_[index].first = chains_[index].last = time;
        vote(index);
    }

    bool prefer(const Chain& candidate) const noexcept {
        const auto& primary = chains_[0];
        if (!ready(candidate) || candidate.last <= primary.last) return false;
        const uint64_t quiet = candidate.last - primary.last;
        // A dead incumbent must not strand two equally active replacement chains.
        if (!primary.hits || quiet >= frequency_ / 3) {
            for (size_t i = 1; i < used_; ++i)
                if (chains_[i].hits > candidate.hits) return false;
            return true;
        }
        // Displace a startup splash quickly. Once established, resist auxiliary
        // windows, brief bursts and near-ties (including alternating submissions).
        if (!ready(primary)) return candidate.hits >= 6 && candidate.hits >= 3 * primary.hits;
        return candidate.hits >= 16 && candidate.hits >= 2 * primary.hits &&
               candidate.last - primary.first >= frequency_ / 8;
    }

public:
    explicit PresentFrames(uint64_t qpcFrequency) noexcept : frequency_(qpcFrequency) {}

    void clear() noexcept {
        used_ = cursor_ = 0;
        history_.fill(0);
        for (auto& c : chains_) c.hits = 0;
    }

    bool confirmed() const noexcept { return used_ && ready(chains_[0]); }
    uint64_t primaryChain() const noexcept { return used_ ? chains_[0].id : 0; }

    // A lost event in a secondary window must not wipe the game's history.
    bool invalidate(uint64_t chain) noexcept {
        if(used_ && chains_[0].id==chain){clear();return true;}
        for(size_t i=1;i<used_;++i)if(chains_[i].id==chain){
            const size_t last=--used_;
            for(auto& slot:history_){
                if(slot==i+1)slot=0;
                else if(slot==last+1)slot=static_cast<unsigned char>(i+1);
            }
            if(i!=last)chains_[i]=chains_[last];
            chains_[last]={};
            break;
        }
        return false;
    }

    template<class F, class R>
    void add(uint64_t chain, uint64_t startQpc, F frameUs, R reset) {
        if (!frequency_) return;
        size_t i = 0;
        while (i < used_ && chains_[i].id != chain) ++i;
        if (i == used_) {
            if (used_ < slots) ++used_;
            else {
                // Bound storage even when a game continuously recreates swap chains.
                i = 1;
                for (size_t j = 2; j < used_; ++j)
                    if (chains_[j].last < chains_[i].last) i = j;
            }
            begin(i, chain, startQpc);
            return;
        }
        auto& c = chains_[i];
        if (startQpc <= c.last) return;
        // A dormant secondary can be a newly allocated chain reusing an address.
        // Never apply this filter to the primary: real stalls must be retained.
        if (i && !c.hits && startQpc - c.last >= frequency_) {
            begin(i, chain, startQpc);
            return;
        }
        const uint32_t us = micros(startQpc - c.last);
        if (!us) {
            // A gap longer than UINT32_MAX microseconds cannot be represented.
            if (!i) { clear(); used_ = 1; reset(); }
            begin(i, chain, startQpc);
            return;
        }
        c.last = startQpc;
        if (c.intervals < pending) ++c.intervals;
        vote(i);
        if (!i) { frameUs(us); return; }
        c.tail[c.next] = us;
        c.next = (c.next + 1) % pending;
        if (!prefer(c)) return;

        // Keep the winner's own intervals, including those used to establish
        // activity. Never compute an interval between the old and new chains.
        const Chain winner = c;
        clear();
        chains_[0] = winner;
        used_ = 1;
        for (size_t j = 0; j < winner.hits; ++j) history_[j] = 1;
        cursor_ = winner.hits % votes;
        reset();
        const size_t first = winner.next + pending - winner.intervals;
        for (size_t j = 0; j < winner.intervals; ++j)
            frameUs(winner.tail[(first + j) % pending]);
    }
};

} // namespace fl

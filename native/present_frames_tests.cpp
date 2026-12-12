#include "present_frames.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {
void check(bool ok, const char* what) {
    if (!ok) { std::fprintf(stderr, "FAILED: %s\n", what); std::exit(1); }
}
struct Stream {
    fl::PresentFrames frames;
    std::vector<uint32_t> samples;
    int resets = 0;
    explicit Stream(uint64_t hz = 1000000) : frames(hz) {}
    void add(uint64_t id, uint64_t ts) {
        frames.add(id, ts, [this](uint32_t us){ samples.push_back(us); },
                   [this](){ samples.clear(); ++resets; });
    }
    bool all(uint32_t us) const {
        if (samples.empty()) return false;
        for (auto value : samples) if (value != us) return false;
        return true;
    }
};

void timestamps() {
    Stream s(10000000);
    const uint64_t origin = (1ULL << 61) + 17;
    s.add(0, origin);
    s.add(0, origin);
    s.add(0, origin - 5);
    check(s.samples.empty(), "no interval from duplicate or reversed start");
    s.add(0, origin + 83335);
    check(s.samples == std::vector<uint32_t>{8334}, "first interval, exact half-up QPC");
    s.add(0, origin + 83335);
    s.add(0, origin + 80000);
    s.add(0, origin + 166668);
    s.add(0, origin + 12166668);
    check(!s.frames.confirmed(), "three same-chain intervals");
    s.add(0, origin + 612166668);
    check(s.samples == std::vector<uint32_t>{8334, 8333, 1200000, 60000000}, "long frames and reorder");
    check(s.frames.confirmed(), "zero chain ID and low FPS");
    s.frames.clear();
    s.samples.clear();
    s.add(0, 0);
    check(s.samples.empty() && !s.frames.confirmed(), "clear discards old timestamps");
    s.add(0, 1);
    check(s.samples == std::vector<uint32_t>{1}, "positive sub-microsecond duration");
    s.add(0, 50000000001ULL);
    check(s.resets == 1 && !s.frames.confirmed() && s.samples.empty(), "unrepresentable gap");
    s.add(0, 50000100001ULL);
    check(s.all(10000), "recovery after gap");
    Stream broken(0);
    for (int i = 0; i < 16; ++i) broken.add(0, i);
    check(!broken.frames.confirmed() && broken.samples.empty(), "invalid counter frequency");
    Stream large(100000000000000ULL);
    large.add(9, 100000000000000ULL);
    large.add(9, 200000000000000ULL);
    check(large.all(1000000), "large multiplication cannot wrap");
}

void confirmation() {
    Stream s;
    for (unsigned i = 0; i <= 4; ++i) {
        s.add(1, 6000 * i);
        s.add(2, 6000 * i + 250);
        s.add(3, 6000 * i + 500);
    }
    check(!s.frames.confirmed() && s.samples.size() == 4 && s.all(6000), "actual time and separated chains");
    s.add(1, 25000);
    check(s.frames.confirmed(), "25ms inclusive");
    for (unsigned i = 1; i < 6000; ++i) {
        s.add(1, 25000 + 10000 * i);
        s.add(2, 25000 + 10000 * i + 400);
        if (!(i % 6)) s.add(3, 25000 + 10000 * i + 800);
    }
    check(!s.resets && s.samples.size() == 6004 && s.samples.back() == 10000, "stable ties and auxiliary chain");
}

void replacement() {
    Stream s;
    s.add(11, 0); // one-off splash
    for (int i = 1; i <= 50; ++i) s.add(0, 9000 * i);
    check(s.resets == 1 && s.samples.size() == 49 && s.all(9000), "replay first candidate intervals");
    for (int i = 1; i <= 7; ++i) s.add(7, 450000 + 1000 * i);
    s.add(0, 459000);
    check(s.resets == 1 && s.all(9000), "short fast burst cannot steal primary");
    for (int i = 1; i <= 240; ++i) {
        s.add(21, 459000 + 16000 * i);
        s.add(22, 459000 + 16000 * i + 5000);
    }
    check(s.resets == 2 && s.samples.size() == 239 && s.all(16000), "replacement even with two equal chains");
    check(s.frames.confirmed(), "winner already confirmed");

    Stream overlap;
    for (int i = 0; i < 200; ++i) {
        overlap.add(1, 20000 * i);
        if (i >= 20) for (int k = 0; k < 4; ++k) overlap.add(2, 20000 * i + 100 + 5000 * k);
    }
    check(overlap.resets == 1 && overlap.all(5000), "sustained dominance over still active chain");

    Stream churn;
    for (int i = 0; i < 10000; ++i) {
        churn.add(7, 10000 * i);
        churn.add(20 + i, 10000 * i + 200);
    }
    check(churn.resets == 0 && churn.samples.size() == 9999 && churn.all(10000), "bounded secondary churn");
}
} // namespace

int main() {
    timestamps();
    confirmation();
    replacement();
    std::printf("PresentFrames passed: QPC, zero address, stalls, confirmation, replay, ties, churn. State: %zu bytes\n",
                sizeof(fl::PresentFrames));
}

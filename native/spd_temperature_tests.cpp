#include "spd_temperature.h"

#include <cassert>
#include <cstdio>

namespace {
using namespace fl;
constexpr Mask dimms = bit(Dimm1) | bit(Dimm2) | bit(Dimm3) | bit(Dimm4) | bit(RamHot);
uint64_t nowMs = 10000;
uint64_t clockMs() { return nowMs; }

struct Device {
    uint16_t first = 0, second = 0x18, capability = 2, config = 0, word = 0;
    int failReg = -1;
};
struct Bus {
    Device devices[8]{};
    unsigned calls = 0, words = 0, delayMs = 0;
    void install(unsigned addr, uint16_t raw) {
        auto& d = devices[addr - 0x50];
        d.first = 0x51;
        d.word = raw;
    }
    bool read(unsigned address, unsigned reg, bool word, uint16_t& out) {
        assert(address >= 0x50 && address <= 0x57);
        assert(word == (reg == 0x31));
        ++calls;
        nowMs += delayMs;
        auto& d = devices[address - 0x50];
        if (static_cast<int>(reg) == d.failReg) return false;
        switch (reg) {
        case 0: out = d.first; return d.first != 0;
        case 1: out = d.second; return true;
        case 5: out = d.capability; return true;
        case 0x1a: out = d.config; return true;
        case 0x31: out = d.word; ++words; return true;
        default: assert(false); return false;
        }
    }
    Samples sample(SpdTemperature& sensor, Mask mask = dimms, Samples s = {}) {
        sensor.sample(s, mask, [&](unsigned a, unsigned r, bool w, uint16_t& v) {
            return read(a, r, w, v);
        });
        return s;
    }
};
void expect(const Samples& s, SensorId id, double t) {
    assert(s.data[id].source == Origin::Pawn && s.data[id].value == t);
}

void orderedCache() {
    Bus b;
    b.install(0x57, 0x0194); // 25.25 C, installed first but second in address order
    b.install(0x51, 0xe248); // 36.50 C plus high status bits
    b.devices[1].capability = 3;
    SpdTemperature sensor(clockMs);
    assert(!b.sample(sensor, bit(CpuLoad)).any() && !b.calls);
    Samples external{};
    external.data[Dimm1] = {37, Origin::HWiNFO};
    auto r = b.sample(sensor, dimms, external);
    assert(!b.calls && r.data[Dimm1].source == Origin::HWiNFO && !r.data[Dimm2].valid());
    external = {};
    external.data[RamHot] = {46, Origin::AB};
    assert(b.sample(sensor, bit(RamHot), external).data[RamHot].value == 46 && !b.calls);
    r = b.sample(sensor, bit(Dimm2));
    expect(r, Dimm2, 25.25);
    assert(!r.data[Dimm1].valid() && !r.data[RamHot].valid() && b.words == 2);
    const auto firstPass = b.calls;
    b.devices[7].word = 0x0320;
    nowMs += 2999;
    r = b.sample(sensor);
    assert(firstPass == b.calls);
    expect(r, Dimm1, 36.5);
    expect(r, RamHot, 36.5);
    ++nowMs;
    r = b.sample(sensor);
    assert(b.calls - firstPass == 10); // only the two established addresses
    expect(r, Dimm2, 50);
    expect(r, RamHot, 50);
    nowMs += 3000;
    b.devices[1].failReg = 0x31;
    r = b.sample(sensor);
    assert(!r.data[Dimm1].valid());
    expect(r, Dimm2, 50);
    b.devices[1].failReg = -1;
    nowMs += 3000;
    const auto afterError = b.calls;
    r = b.sample(sensor);
    assert(!r.data[Dimm1].valid() && b.calls == afterError + 5);
    nowMs += 57000;
    r = b.sample(sensor);
    expect(r, Dimm1, 36.5);
    b.devices[1].first = 0x50;
    nowMs += 3000;
    r = b.sample(sensor);
    assert(!r.data[Dimm1].valid());
    expect(r, Dimm2, 50);
    sensor.clear();
    r = b.sample(sensor);
    expect(r, Dimm1, 50);
    assert(!r.data[Dimm2].valid());
}

void validation() {
    Bus b;
    SpdTemperature sensor(clockMs);
    for (int bad : {0, 1, 5, 0x1a, 0x31}) {
        b.install(0x50, 0x0214);
        b.devices[0].failReg = bad;
        sensor.clear();
        assert(!b.sample(sensor).any());
    }
    b.devices[0].failReg = -1;
    for (auto d : {Device{0x18,0x51}, Device{0x51,0x19}, Device{0x51,0x18,0},
                   Device{0x51,0x18,1}, Device{0x51,0x18,0xff}, Device{0x51,0x18,6},
                   Device{0x51,0x18,2,1}, Device{0x51,0x18,2,2}}) {
        b.devices[0] = d;
        sensor.clear();
        assert(!b.sample(sensor).any());
    }
    assert(!b.words); // invalid identities, unavailable or disabled sensors never reach MR49
    for (uint16_t bad : {0xffff, 0x0800, 0x1000, 0x1d00}) {
        b.devices[0] = {};
        b.install(0x50, bad);
        sensor.clear();
        assert(!b.sample(sensor).any());
    }
    b.install(0x50, 0x1fac); // -5.25 C
    b.install(0x55, 0x1ff8); // -0.5 C
    sensor.clear();
    auto r = b.sample(sensor);
    expect(r, Dimm1, -5.25);
    expect(r, Dimm2, -0.5);
    expect(r, RamHot, -0.5);
    b.install(0x52, 0x0054);
    b.install(0x53, 0x0000);
    b.install(0x57, 0x0500);
    sensor.clear();
    r = b.sample(sensor);
    expect(r, Dimm2, 5.25);
    expect(r, Dimm3, 0);
    expect(r, Dimm4, -0.5);
    expect(r, RamHot, 80); // highest across all readable modules, including #5
}

void timing() {
    Bus b;
    SpdTemperature sensor(clockMs);
    assert(!b.sample(sensor).any() && b.calls == 8);
    b.install(0x50, 0x0120);
    nowMs += 59999;
    assert(!b.sample(sensor).any() && b.calls == 8);
    ++nowMs;
    expect(b.sample(sensor), Dimm1, 18);
    b.delayMs = 25;
    nowMs += 3000;
    assert(!b.sample(sensor).any()); // slow transfer invalidates the entire snapshot
    auto calls = b.calls;
    b.delayMs = 0;
    nowMs += 3000;
    assert(!b.sample(sensor).any() && b.calls == calls);
    sensor.clear();
    expect(b.sample(sensor), Dimm1, 18);
    --nowMs;
    assert(!b.sample(sensor).any()); // backward clock does not serve stale values
}
} // namespace

int main() {
    orderedCache();
    validation();
    timing();
    std::puts("SPD5118 simulated identity, capability, timing, signed temperatures, stable ordering and cache passed.");
}

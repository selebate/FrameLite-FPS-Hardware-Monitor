#include "nvidia_live.h"
#include "mahm.h"
#include <cstdio>
#include <cstdlib>

using namespace fl;
using namespace fl::nv_live;

static void check(bool condition, const char* message) {
    if (!condition) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}

static void synthetic() {
    RailStatus rail{};
    rail.version = railV1;
    rail.microvoltsLow = 805000;
    check(volts(0,rail) == 0.805 && !volts(-1,rail), "rail units and status");
    rail.microvoltsHigh = 1;
    check(!volts(0,rail), "invalid high bits");
    rail.microvoltsHigh = 0;
    rail.microvoltsLow = 0;
    check(!volts(0,rail), "inactive rail");
    Temperatures temps{};
    temps.version = thermalV2;
    temps.mask = 4;
    temps.celsius256[1] = 42 * 256;
    temps.celsius256[7] = temps.celsius256[9] = 90 * 256;
    check(!memoryC(0,temps), "do not substitute core, hotspot or old architecture channels");
    temps.celsius256[2] = 54 * 256 + 128;
    check(memoryC(0,temps) == 54.5 && !memoryC(-3,temps), "memory units and status");
    temps.mask = 2;
    check(!memoryC(0,temps), "mask does not contain memory");
    temps.mask = 4;
    temps.celsius256[2] = -256;
    check(!memoryC(0,temps), "invalid temperature");
    Samples out;
    NvidiaLive source;
    const auto module = GetModuleHandleW(L"nvapi64.dll");
    source.sample(out, bit(GpuLoad));
    check(!out.any(), "unrequested");
    out.data[GpuVolts] = {0.95,Origin::AB};
    out.data[VramTemp] = {56,Origin::HWiNFO};
    source.sample(out,allSensors);
    check(out.data[GpuVolts].source == Origin::AB && out.data[VramTemp].source == Origin::HWiNFO &&
          GetModuleHandleW(L"nvapi64.dll") == module, "existing sources bypass initialization");
    std::puts("NVAPI synthetic checks passed");
}

static int live() {
    {
        Driver driver;
        if (!driver.open()) { std::puts("No unambiguous RTX 5090 NVAPI device"); return 2; }
        RailStatus rail{};
        Temperatures temps{};
        const int voltageRc = driver.rail(rail), memoryRc = driver.memory(temps);
        std::printf("RTX 5090 PCI 10DE:2B85 rail rc=%d uV=%u:%u, memory rc=%d mask=0x%x raw[2]=%d\n",
            voltageRc,rail.microvoltsHigh,rail.microvoltsLow,memoryRc,temps.mask,temps.celsius256[2]);
    }
    NvidiaLive source;
    constexpr Mask mask = bit(GpuVolts) | bit(VramTemp);
    Samples onlyVoltage, onlyMemory;
    source.sample(onlyVoltage,bit(GpuVolts));
    source.sample(onlyMemory,bit(VramTemp));
    check(!onlyVoltage.data[VramTemp].valid() && !onlyMemory.data[GpuVolts].valid(),
          "only the selected channel is published");
    Samples existing;
    existing.data[VramTemp] = {57,Origin::HWiNFO};
    source.sample(existing,mask);
    check(existing.data[VramTemp].source == Origin::HWiNFO && existing.data[VramTemp].value == 57,
          "real driver must not overwrite an existing source");
    unsigned haveVolts = 0, haveTemp = 0;
    for (int i = 0; i < 4; ++i) {
        if (i) Sleep(1000);
        Samples out;
        source.sample(out,mask);
        auto volts = out.data[GpuVolts], temp = out.data[VramTemp];
        std::printf("Sample %d: core rail ", i+1);
        if (volts.source == Origin::NvApi) { std::printf("%.6f V ",volts.value); ++haveVolts; }
        else std::printf("N/A ");
        if (temp.source == Origin::NvApi) { std::printf("memory %.3f C ",temp.value); ++haveTemp; }
        else std::printf("memory N/A ");
        // Optional reference only. The production path does not depend on MAHM.
        for (const auto& r : Afterburner{}.sample()) {
            if (r.gpu != 0) continue;
            if (r.source == 0x40 && r.name == "GPU voltage" && r.unit == "V")
                std::printf("MAHM %.3f V ",r.value);
            if (r.source == 0 && r.name == "GPU temperature")
                std::printf("MAHM die %.1f C ",r.value);
        }
        std::puts("");
    }
    return haveVolts && haveTemp ? 0 : 3;
}

int main(int argc, char** argv) {
    synthetic();
    return argc == 2 && !std::strcmp(argv[1],"--live") ? live() : 0;
}

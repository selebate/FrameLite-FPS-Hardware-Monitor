#include "sensor_sources.h"
#include <cassert>
#include <cstdio>
#include <limits>

namespace {
using namespace fl;
using HW = std::vector<HwReading>;
using AB = std::vector<AbReading>;
constexpr auto abGlobal = mahm::global;

void expect(const Samples& s, SensorId id, double value, Origin origin = Origin::HWiNFO) {
    const auto& reading = s.data[id];
    assert(reading.source == origin && std::abs(reading.value - value) < 1e-6);
}

const AB abRows = {
    {"CPU1 temperature", "\xB0" "C", 90, 0x80, 0},
    {"CPU temperature", "\xB0" "C", 28.875, 0x80, abGlobal},
    {"CPU clock", "MHz", 5545, 0xa0, abGlobal},
    {"CPU1 clock", "MHz", 5400, 0xa0, 0},
    {"CPU32 clock", "MHz", 5625, 0xa0, 31},
    {"CPU1 power", "W", 5.5, 0x100, 0},
    {"CPU power", "W", 37.5833, 0x100, abGlobal},
    {"GPU voltage", "V", 0.805, 0x40, 0},
    {"GPU voltage", "V", 1.1, 0x40, 1},
};

void checkAb() {
    Samples s;
    applyAfterburner(s, allSensors, abRows);
    assert(s.ab && !s.hwinfo);
    expect(s, CpuTemp, 28.875, Origin::AB);
    expect(s, CpuWatts, 37.5833, Origin::AB);
    expect(s, CpuFreq, 5545, Origin::AB);
    expect(s, CpuPeak, 5625, Origin::AB);
    expect(s, GpuVolts, 0.805, Origin::AB);
    Samples invalid;
    applyAfterburner(invalid, allSensors, {
        {"CPU power", "W", 8, 0x100, 2},
        {"CPU1 temperature", "C", 62, 0x80, 0},
        {"CPU clock", "MHz", 5590, 0xa0, 1},
        {"CPU1 clock", "MHz", 5300, 0xa0, abGlobal},
        {"CPU1 clock", "MHz", 5200, 0xf1, 0},
        {"CPU clock", "MHz", std::numeric_limits<double>::quiet_NaN(), 0xa0, abGlobal},
        {"GPU voltage", "V", 0.7, 0x40, 1},
        {"GPU voltage", "%", 0.8, 0x40, 0},
        {"GPU voltage", "V", 0.9, 0x42, 0},
    });
    assert(invalid.ab && !invalid.any());
    applyAfterburner(invalid, allSensors, {{"CPU2 clock","MHz",4400,0xa0,1}});
    expect(invalid,CpuPeak,4400,Origin::AB);
    assert(!invalid.data[CpuFreq].valid());
    applyAfterburner(invalid, allSensors, {});
    assert(!invalid.ab);
}

const auto cpu = L"CPU [#0]: AMD Ryzen 9 9950X3D: Enhanced";
const auto gpu = L"GPU [#0]: NVIDIA GeForce RTX 5090";
const HW hwRows = {
    {cpu, L"CPU Die (average)", L"°C", 46, 1},
    {cpu, L"CPU (Tctl/Tdie)", L"°C", 48, 1},
    {cpu, L"CPU Package Power", L"W", 117.25, 5},
    {cpu, L"CPU Core Power (SVI3 TFN)", L"W", 86.5, 5},
    {cpu, L"CPU Core Voltage (SVI2 TFN)", L"V", 1.04, 2},
    {cpu, L"CPU VDDCR_VDD Voltage (SVI3 TFN)", L"V", 1.095, 2},
    {cpu, L"CPU VDDCR_SOC Voltage (SVI3 TFN)", L"V", 1.21, 2},
    {L"Motherboard", L"Vcore", L"V", 1.26, 2},
    {cpu, L"Core Clocks (avg)", L"MHz", 5143.25, 6},
    {cpu, L"Core 0 Clock (perf #1/2)", L"MHz", 5670.5, 6},
    {cpu, L"Core 1 Clock", L"MHz", 4800, 6},
    {cpu, L"Core 0 T0 Effective Clock", L"MHz", 5000, 6},
    {cpu, L"Average Effective Clock", L"MHz", 1441.5, 6},
    {L"Memory Timings", L"Memory Clock", L"MHz", 2999.6, 6},
    {gpu, L"GPU Core Voltage", L"mV", 935, 2},
    {gpu, L"GPU Memory Junction Temperature", L"°C", 78.25, 1},
    {L"DDR5 DIMM [#10]: ABC", L"SPD Hub Temperature", L"°C", 44, 1},
    {L"DDR5 DIMM [#2]: XYZ", L"DIMM Temperature", L"°C", 42, 1},
    {L"DDR5 DIMM [#10]: ABC", L"DIMM Temperature", L"°C", 60, 1},
    {L"DDR5 DIMM [#0]: G", L"SPD Hub Temperature", L"°C", 41, 1},
    {L"DDR5 DIMM [#3]: H", L"SPD Hub Temperature", L"°C", 43, 1},
};

void checkHw(const HW& rows) {
    Samples s;
    applyHwInfo(s, allSensors, rows);
    assert(s.hwinfo && !s.ab);
    expect(s, CpuTemp, 48);
    expect(s, CpuWatts, 117.25);
    expect(s, CpuVolts, 1.095);
    expect(s, SocVolts, 1.21);
    expect(s, CpuFreq, 5143.25);
    expect(s, CpuPeak, 5670.5);
    expect(s, CpuEff, 1441.5);
    expect(s, RamFreq, 2999.6);
    expect(s, GpuVolts, 0.935);
    expect(s, VramTemp, 78.25);
    expect(s, Dimm1, 41);
    expect(s, Dimm2, 42);
    expect(s, Dimm3, 43);
    expect(s, Dimm4, 44);
    expect(s, RamHot, 44);
    assert(!s.data[GpuFreq].valid() && !s.data[VramFreq].valid() && !s.data[GpuTemp].valid());
}

void checkIsolation() {
    Samples s;
    applyHwInfo(s, allSensors, {
        {cpu, L"Core VIDs", L"V", 1.4, 2},
        {cpu, L"CPU Core VID", L"V", 1.4, 2},
        {cpu, L"CPU VDDCR_SOC Voltage (SVI3 TFN)", L"V", 1.22, 2},
        {cpu, L"CPU VDD_MISC Voltage (SVI3 TFN)", L"V", 1.10, 2},
        {cpu, L"CPU VDDCR_VDD Voltage (SVI3 TFN)", L"V", 1.35, 5},
        {cpu, L"CPU Core Voltage", L"V", std::numeric_limits<double>::infinity(), 2},
        {cpu, L"Core 0 T1 Effective Clock", L"MHz", 5500, 6},
        {cpu, L"Memory Controller Clock (UCLK)", L"MHz", 1500, 6},
        {gpu, L"GPU Memory Clock", L"MHz", 14000, 6},
        {gpu, L"Memory Clock", L"MHz", 14000, 6},
        {gpu, L"Memory Junction Temperature", L"°C", 68, 1},
        {gpu, L"GPU SoC Voltage (VDDCR_SOC)", L"V", 1.1, 2},
        {gpu, L"GPU Memory Voltage", L"V", 1.1, 2},
        {gpu, L"GPU 16-pin HVPWR Voltage", L"V", 12.05, 2},
        {L"GPU [#1]", L"GPU Core Voltage", L"V", 1.25, 2},
        {L"DDR5 DIMM [#0]", L"SPD Hub Temperature", L"°F", 122, 1},
    });
    expect(s, SocVolts, 1.22);
    expect(s, VramTemp, 68);
    for (unsigned i=0; i<SensorCount; ++i)
        if (i != SocVolts && i != VramTemp) assert(!s.data[i].valid());
    applyHwInfo(s, allSensors, {
        {cpu, L"CPU Core Voltage (SVI2 TFN)", L"V", 0.945, 2},
        {cpu, L"Core 0 Clock", L"MHz", 4500, 6},
        {cpu, L"Core 1 Clock", L"MHz", 5200, 6},
    });
    expect(s, CpuVolts, 0.945);
    expect(s, CpuPeak, 5200);
    expect(s, CpuFreq, 4850);
}

void priority() {
    Samples s;
    s.data[GpuVolts] = {0.925, Origin::NVML};
    applyAfterburner(s, allSensors, abRows);
    applyHwInfo(s, allSensors, hwRows);
    assert(s.ab && s.hwinfo);
    expect(s, GpuVolts, 0.925, Origin::NVML);
    expect(s, CpuTemp, 28.875, Origin::AB);
    expect(s, CpuWatts, 37.5833, Origin::AB);
    expect(s, CpuFreq, 5545, Origin::AB);
    expect(s, CpuPeak, 5625, Origin::AB);
    expect(s, CpuEff, 1441.5);
    expect(s, RamHot, 44);
    Samples filtered;
    applyAfterburner(filtered, bit(CpuPeak), abRows);
    applyHwInfo(filtered, bit(Dimm2), hwRows);
    for (unsigned i = 0; i < SensorCount; ++i)
        if (i != CpuPeak && i != Dimm2) assert(!filtered.data[i].valid());
    expect(filtered, CpuPeak, 5625, Origin::AB);
    expect(filtered, Dimm2, 42);
    Samples disabled;
    applyAfterburner(disabled, 0, abRows);
    applyHwInfo(disabled, 0, hwRows);
    assert(!disabled.any() && disabled.ab && disabled.hwinfo);
    applyHwInfo(disabled, allSensors, {});
    assert(!disabled.hwinfo);
}
}

int main() {
    checkAb();
    checkHw(hwRows);
    checkHw(HW(hwRows.rbegin(), hwRows.rend()));
    checkIsolation();
    priority();
    std::puts("Sensor source tests passed: MAHM globals, HWiNFO rails, clocks, DIMMs, VRAM, masks and source priority.");
}

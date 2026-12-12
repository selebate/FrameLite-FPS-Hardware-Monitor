#pragma once

#include "sensors.h"
#include "hwinfo.h"
#include "mahm.h"

namespace fl {
namespace sensor_detail {

// Only rank readings from this call. A source already selected by the caller
// always wins. In particular, a per-core reading must not replace a CPU total.
struct Choices {
    Samples& out;
    Mask mask;
    Origin source;
    unsigned rank[SensorCount]{};

    void put(SensorId id, double value, unsigned priority = 1) {
        auto& target = out.data[id];
        if (!(mask & bit(id)) || (target.valid() && !rank[id]) || priority <= rank[id] ||
            !std::isfinite(value)) return;
        target = {value, source};
        rank[id] = priority;
    }
};

using View = std::wstring_view;
inline std::wstring lower(View s) {
    std::wstring result(s);
    for (auto& ch : result) if (ch >= L'A' && ch <= L'Z') ch += L'a' - L'A';
    return result;
}
inline bool starts(View s, View prefix) { return s.substr(0, prefix.size()) == prefix; }
inline bool has(View s, View part) { return s.find(part) != View::npos; }

inline bool abCore(std::string_view name) {
    if (name.substr(0, 3) != "CPU") return false;
    std::size_t i = 3;
    while (i < name.size() && name[i] >= '0' && name[i] <= '9') ++i;
    return i > 3 && name.substr(i) == " clock";
}

inline bool hwCore(View name) {
    if (starts(name, L"p-core ") || starts(name, L"e-core ")) name.remove_prefix(2);
    if (!starts(name, L"core ")) return false;
    name.remove_prefix(5);
    const auto n = name.find_first_not_of(L"0123456789");
    if (n == 0 || n == View::npos) return false;
    name.remove_prefix(n);
    return name == L" clock" || starts(name, L" clock (perf ");
}

// Match only measured supply rails. VID, SoC, memory and GPU requests are
// separate signals even when the chip's name contains "core" or "VDD".
inline void cpuVoltage(Choices& pick, View name, double volts) {
    if (name == L"cpu vddcr_vdd voltage (svi3 tfn)" || name == L"vddcr_vdd voltage (svi3 tfn)")
        pick.put(CpuVolts, volts, 5);
    else if (name == L"cpu core voltage (svi3 tfn)" || name == L"cpu core voltage (svi2 tfn)")
        pick.put(CpuVolts, volts, 4);
    else if (name == L"cpu vddcr_vdd voltage" || name == L"cpu core voltage")
        pick.put(CpuVolts, volts, 3);
    else if (name == L"cpu vcore" || name == L"vcore")
        pick.put(CpuVolts, volts);
    else if (name == L"cpu vddcr_soc voltage (svi3 tfn)" || name == L"vddcr_soc voltage (svi3 tfn)")
        pick.put(SocVolts, volts, 4);
    else if (name == L"soc voltage (svi2 tfn)" || name == L"cpu soc voltage (svi2 tfn)" ||
             name == L"cpu soc voltage (svi3 tfn)" || name == L"soc voltage (svi3 tfn)")
        pick.put(SocVolts, volts, 3);
    else if (name == L"cpu vddcr_soc voltage" || name == L"vddcr_soc" || name == L"cpu soc voltage")
        pick.put(SocVolts, volts);
}

// Module numbers may be sparse or multi-digit. Sort by the number after DIMM,
// never the "5" in DDR5, sensor enumeration order, or instantaneous temperature.
inline unsigned dimmNumber(View group) {
    const auto pos = group.find(L"dimm");
    if (pos == View::npos) return UINT_MAX;
    group.remove_prefix(pos + 4);
    const auto i = group.find_first_not_of(L" [#:_-");
    if (i == View::npos || group[i] < L'0' || group[i] > L'9') return UINT_MAX;
    unsigned number = 0;
    for (auto digits = group.substr(i); !digits.empty(); digits.remove_prefix(1)) {
        if (digits[0] < L'0' || digits[0] > L'9') break;
        if (number > 10000) return UINT_MAX;
        number = number * 10 + unsigned(digits[0] - L'0');
    }
    return number;
}

struct Dimm {
    std::wstring group;
    unsigned number;
    double value;
    bool spd;
};
inline void applyDimms(Choices& pick, std::vector<Dimm>& modules) {
    std::sort(modules.begin(), modules.end(), [](const Dimm& a, const Dimm& b) {
        if (a.number != b.number) return a.number < b.number;
        if (a.group != b.group) return a.group < b.group;
        return a.spd && !b.spd;
    });
    if (modules.empty()) return;
    double hottest = modules.front().value;
    unsigned slot = 0;
    for (std::size_t i = 0; i < modules.size(); ++i) {
        const auto& module = modules[i];
        if (i && module.group == modules[i-1].group) continue;
        if (slot < 4) pick.put(SensorId(Dimm1 + slot), module.value);
        ++slot;
        if (module.value > hottest) hottest = module.value;
    }
    pick.put(RamHot, hottest);
}
} // namespace sensor_detail

inline void applyAfterburner(Samples& out, Mask mask, const std::vector<AbReading>& rows) {
    out.ab = !rows.empty();
    sensor_detail::Choices pick{out, mask, Origin::AB};
    double peak = 0;
    for (const auto& r : rows) {
        if (!std::isfinite(r.value)) continue;
        if (r.source == 0x40 && r.gpu == 0 && r.name == "GPU voltage") {
            const double volts = r.unit == "V" ? r.value : r.unit == "mV" ? r.value / 1000 : 0;
            if (volts > 0 && volts < 3) pick.put(GpuVolts, volts);
            continue;
        }
        if (r.source == 0xa0 && r.unit == "MHz" && r.value > 0 && r.value < 20000) {
            if (r.gpu == mahm::global && r.name == "CPU clock") pick.put(CpuFreq, r.value);
            else if (r.gpu != mahm::global && sensor_detail::abCore(r.name) && r.value > peak) peak = r.value;
            continue;
        }
        if (r.gpu != mahm::global) continue;
        if (r.source == 0x100 && r.name == "CPU power" && r.unit == "W" && r.value >= 0)
            pick.put(CpuWatts, r.value);
        if (r.source == 0x80 && r.name == "CPU temperature" &&
            (r.unit == "\xB0" "C" || r.unit == u8"°C" || r.unit == "C" || r.unit == u8"℃"))
            pick.put(CpuTemp, r.value);
    }
    if (peak > 0) pick.put(CpuPeak, peak);
}

inline void applyHwInfo(Samples& out, Mask mask, const std::vector<HwReading>& rows) {
    using namespace sensor_detail;
    out.hwinfo = !rows.empty();
    Choices pick{out, mask, Origin::HWiNFO};
    std::vector<Dimm> modules;
    double peak = 0, sum = 0;
    unsigned count = 0;
    for (const auto& r : rows) {
        if (!std::isfinite(r.value) ||
            (r.type != 1 && r.type != 2 && r.type != 5 && r.type != 6)) continue;
        auto name = lower(r.name);
        auto group = lower(r.group);
        const bool gpu = starts(group, L"gpu") || has(group, L"geforce") || has(group, L"radeon");
        if (gpu) {
            if (has(group, L"[#") && !has(group, L"[#0]")) continue;
            if (r.type == 2 && (name == L"gpu core voltage" || name == L"gpu voltage" ||
                                name == L"gpu core voltage (vddcr_gfx)")) {
                const double v = r.unit == L"V" ? r.value : r.unit == L"mV" ? r.value / 1000 : 0;
                if (v > 0 && v < 3) pick.put(GpuVolts, v, name == L"gpu voltage" ? 1 : 2);
            }
            if (r.type == 1 && (name == L"gpu memory junction temperature" ||
                name == L"memory junction temperature" || name == L"gpu memory junction temp") &&
                (r.unit == L"°C" || r.unit == L"C" || r.unit == L"℃"))
                pick.put(VramTemp, r.value);
            continue; // VRAM clock, memory temperature and GPU SoC are not CPU or system RAM.
        }
        const bool cpu = starts(group, L"cpu") || has(group, L"ryzen") || has(group, L"intel core");
        if (cpu && has(group, L"[#") && !has(group, L"[#0]")) continue;
        if (r.type == 2) {
            const double v = r.unit == L"V" ? r.value : r.unit == L"mV" ? r.value / 1000 : 0;
            if (v > 0 && v < 3) cpuVoltage(pick, name, v);
        } else if (r.type == 1 && (r.unit == L"°C" || r.unit == L"C" || r.unit == L"℃")) {
            if (name == L"cpu (tctl/tdie)") pick.put(CpuTemp, r.value, 4);
            else if (name == L"cpu package" || name == L"cpu package temperature") pick.put(CpuTemp, r.value, 3);
            else if (name == L"cpu die (average)" || name == L"cpu (tdie)") pick.put(CpuTemp, r.value, 2);
            else if (name == L"cpu temperature") pick.put(CpuTemp, r.value);
            else if (name == L"spd hub temperature" || name == L"dimm temperature") {
                const unsigned num = dimmNumber(group);
                modules.push_back({std::move(group), num, r.value, name == L"spd hub temperature"});
            }
        } else if (r.type == 5 && r.unit == L"W" && r.value >= 0) {
            if (name == L"cpu package power" || name == L"cpu package power (smu)") pick.put(CpuWatts, r.value, 2);
            else if (name == L"cpu power" && cpu) pick.put(CpuWatts, r.value);
        } else if (r.type == 6 && r.unit == L"MHz" && r.value >= 0 && r.value < 20000) {
            if ((name == L"memory clock" || name == L"dram clock" || name == L"memory clock (mclk)") &&
                (cpu || has(group, L"memory") || has(group, L"dram") || has(group, L"dimm")) && r.value > 0)
                pick.put(RamFreq, r.value);
            if (!cpu) continue;
            if (name == L"average effective clock") pick.put(CpuEff, r.value, 2);
            else if (name == L"core effective clocks (avg)" || name == L"core effective clocks")
                pick.put(CpuEff, r.value);
            else if (r.value > 0 && (name == L"core clocks (avg)" || name == L"average core clock" ||
                     name == L"cpu clock" || name == L"core clocks")) pick.put(CpuFreq, r.value, 2);
            else if (r.value > 0 && hwCore(name)) {
                if (r.value > peak) peak = r.value;
                sum += r.value;
                ++count;
            }
        }
    }
    if (count > 1) pick.put(CpuFreq, sum / count);
    if (peak > 0) pick.put(CpuPeak, peak);
    applyDimms(pick, modules);
}
} // namespace fl

#pragma once

#include "sensors.h"
#include <cstddef>
#include <cstring>

namespace fl {
namespace nv_live {
// Public initialization and adapter identification API:
// https://github.com/NVIDIA/nvapi/blob/main/nvapi_interface.h
// Two additional read-only calls follow the layouts and Blackwell channel mapping in
// https://github.com/LibreHardwareMonitor/LibreHardwareMonitor/blob/master/LibreHardwareMonitorLib/Interop/NvApi.cs
// https://github.com/LibreHardwareMonitor/LibreHardwareMonitor/blob/master/LibreHardwareMonitorLib/Hardware/Gpu/NvidiaGpu.cs
// These telemetry layouts are not guaranteed by the public NVIDIA SDK. Limit
// them to the tested desktop RTX 5090 ID. Never probe for other IDs or channels.
constexpr uint32_t rtx5090 = 0x2b8510de;
constexpr unsigned memoryChannel = 2;
struct RailStatus {
    uint32_t version, pad[9], microvoltsLow, microvoltsHigh, tail[7];
};
struct Temperatures {
    uint32_t version, mask;
    int32_t reserved[8], celsius256[32];
};
static_assert(sizeof(RailStatus) == 0x4c && offsetof(RailStatus, microvoltsLow) == 0x28);
static_assert(sizeof(Temperatures) == 0xa8 && offsetof(Temperatures, celsius256) == 0x28);
constexpr uint32_t railV1 = (1u << 16) | sizeof(RailStatus);
constexpr uint32_t thermalV2 = (2u << 16) | sizeof(Temperatures);

inline double volts(int status, const RailStatus& rail) {
    if (status != 0 || rail.version != railV1) return 0;
    uint64_t uv = (uint64_t(rail.microvoltsHigh) << 32) | rail.microvoltsLow;
    return uv >= 100000 && uv <= 2000000 ? static_cast<double>(uv) / 1000000.0 : 0;
}

inline double memoryC(int status, const Temperatures& temps) {
    if (status != 0 || temps.version != thermalV2 || !(temps.mask & (1u << memoryChannel))) return 0;
    // Blackwell [1] is GPU die temperature, not memory. No other channel is a fallback.
    const auto raw = temps.celsius256[memoryChannel];
    return raw > 0 && raw <= 150 * 256 ? raw / 256.0 : 0;
}

class Driver {
    using Query = void* (__cdecl*)(uint32_t);
    using Status = int (__cdecl*)();
    using Enumerate = int (__cdecl*)(void**, uint32_t*);
    using Identify = int (__cdecl*)(void*, uint32_t*, uint32_t*, uint32_t*, uint32_t*);
    using Voltage = int (__cdecl*)(void*, RailStatus*);
    using Thermal = int (__cdecl*)(void*, Temperatures*);
    HMODULE module_ = nullptr;
    Status unload_ = nullptr;
    void* device_ = nullptr;
    Voltage voltage_ = nullptr;
    Thermal thermal_ = nullptr;

    bool load() {
        wchar_t path[MAX_PATH];
        const auto length = GetSystemDirectoryW(path, _countof(path));
        constexpr wchar_t file[] = L"\\nvapi64.dll";
        if (!length || length + _countof(file) > _countof(path)) return false;
        std::memcpy(path + length, file, sizeof(file));
        module_ = LoadLibraryExW(path, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!module_) return false;
        auto query = reinterpret_cast<Query>(GetProcAddress(module_, "nvapi_QueryInterface"));
        if (!query) return false;
        auto initialize = reinterpret_cast<Status>(query(0x0150e828));
        auto unload = reinterpret_cast<Status>(query(0xd22bdd7e));
        if (!initialize || !unload || initialize() != 0) return false;
        unload_ = unload;
        auto enumerate = reinterpret_cast<Enumerate>(query(0xe5ac921f));
        auto identify = reinterpret_cast<Identify>(query(0x2ddfb66e));
        void* adapters[64]{};
        uint32_t count = 0;
        if (!enumerate || !identify || enumerate(adapters, &count) != 0 || count > _countof(adapters))
            return false;
        for (uint32_t i = 0; i < count; ++i) {
            uint32_t id = 0, subsystem = 0, revision = 0, external = 0;
            if (adapters[i] && identify(adapters[i], &id, &subsystem, &revision, &external) == 0 &&
                id == rtx5090) {
                if (device_) return false; // ambiguous duplicate model
                device_ = adapters[i];
            }
        }
        if (!device_) return false;
        voltage_ = reinterpret_cast<Voltage>(query(0x465f9bcf)); // ClientVoltRailsGetStatus
        thermal_ = reinterpret_cast<Thermal>(query(0x65fe3aad)); // GetThermalSensors
        return voltage_ || thermal_;
    }

public:
    Driver() = default;
    Driver(const Driver&) = delete;
    Driver& operator=(const Driver&) = delete;
    ~Driver() { close(); }
    bool open() {
        if (device_ || load()) return true;
        close();
        return false;
    }
    void close() {
        if (unload_) unload_();
        if (module_) FreeLibrary(module_);
        module_ = nullptr;
        unload_ = nullptr;
        device_ = nullptr;
        voltage_ = nullptr;
        thermal_ = nullptr;
    }
    int rail(RailStatus& result) const {
        result = {};
        result.version = railV1;
        return voltage_ ? voltage_(device_, &result) : -3;
    }
    int memory(Temperatures& result) const {
        result = {};
        result.version = thermalV2;
        result.mask = 1u << memoryChannel;
        return thermal_ ? thermal_(device_, &result) : -3;
    }
};
} // namespace nv_live

class NvidiaLive {
    nv_live::Driver driver_;
    ULONGLONG retry_ = 0, railRetry_ = 0, tempRetry_ = 0;
public:
    void sample(Samples& out, Mask mask) {
        if(!(mask&(bit(GpuVolts)|bit(VramTemp)))){driver_.close();return;}
        const auto now = GetTickCount64();
        if (now < retry_) return;
        const bool rail = (mask & bit(GpuVolts)) && !out.data[GpuVolts].valid() && now >= railRetry_;
        const bool memory = (mask & bit(VramTemp)) && !out.data[VramTemp].valid() && now >= tempRetry_;
        if (!rail && !memory) return;
        if (!driver_.open()) { retry_ = now + 60000; return; }
        bool invalidated = false;
        if (rail) {
            nv_live::RailStatus data{};
            const int rc = driver_.rail(data);
            const double value = nv_live::volts(rc, data);
            if (value > 0) out.data[GpuVolts] = {value, Origin::NvApi};
            else railRetry_ = now + (rc == -3 ? 60000 : 1000);
            invalidated = rc == -10; // NVAPI_HANDLE_INVALIDATED
        }
        if (memory && !invalidated) {
            nv_live::Temperatures data{};
            const int rc = driver_.memory(data);
            const double value = nv_live::memoryC(rc, data);
            if (value > 0) out.data[VramTemp] = {value, Origin::NvApi};
            else tempRetry_ = now + (rc == -3 ? 60000 : 1000);
            invalidated = rc == -10;
        }
        if (invalidated) { driver_.close(); retry_ = now + 1000; }
    }
};
} // namespace fl

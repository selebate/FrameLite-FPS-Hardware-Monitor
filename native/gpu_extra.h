#pragma once

#include "sensors.h"
#include <winternl.h>
#include <d3dkmthk.h>
#include <cstring>

namespace fl {
namespace gpu_extra {

// ABI of NVIDIA's public nvml.h. Read only NVML_FI_DEV_MEMORY_TEMP.
constexpr unsigned memoryTempId = 82;
struct Field {
    unsigned id, scope;
    int64_t timestamp, latency;
    int type, status;
    union { double d; unsigned ui; unsigned long ul; uint64_t ull; int64_t ll; int si; unsigned short us; } data;
};
struct Pci {
    char legacy[16];
    unsigned domain, bus, device, pciId, subsystem;
    char busId[32];
};
static_assert(sizeof(Field) == 40 && sizeof(Pci) == 68);

template<class T> inline T symbol(HMODULE dll, const char* name) {
    return dll ? reinterpret_cast<T>(GetProcAddress(dll, name)) : nullptr;
}
inline int memoryField(HMODULE nvml, void* device, Field& field) {
    field = {};
    field.id = memoryTempId;
    field.status = -1;
    auto read = symbol<int(*)(void*, int, Field*)>(nvml, "nvmlDeviceGetFieldValues");
    return read && device ? read(device, 1, &field) : -1;
}
inline int adapterInfo(HMODULE nvml, void* device, Pci& pci) {
    auto read = symbol<int(*)(void*, Pci*)>(nvml, "nvmlDeviceGetPciInfo_v3");
    return read && device ? read(device, &pci) : -1;
}
inline double memoryCelsius(int rc, const Field& field) {
    // A successful nvmlDeviceGetFieldValues call can return NOT_SUPPORTED for the
    // individual field. Never substitute GPU-die readings or thermal limits.
    if (rc || field.status || field.id != memoryTempId || field.scope) return 0;
    double c = 0;
    switch (field.type) {
    case 0: c = field.data.d; break;
    case 1: c = field.data.ui; break;
    case 2: c = field.data.ul; break;
    case 3: c = static_cast<double>(field.data.ull); break;
    case 4: c = static_cast<double>(field.data.ll); break;
    case 5: c = field.data.si; break;
    case 6: c = field.data.us; break;
    default: return 0;
    }
    return c > 0 && c <= 160 ? c : 0;
}

template<class T> inline LONG query(D3DKMT_HANDLE adapter, KMTQUERYADAPTERINFOTYPE type, T& data) {
    D3DKMT_QUERYADAPTERINFO args{};
    args.hAdapter = adapter;
    args.Type = type;
    args.pPrivateDriverData = &data;
    args.PrivateDriverDataSize = sizeof(data);
    return D3DKMTQueryAdapterInfo(&args);
}

inline bool matches(const D3DKMT_ADAPTERADDRESS& address, const D3DKMT_DEVICE_IDS& ids, const Pci* pci) {
    // A virtual display adapter may duplicate the physical device ID but have an
    // invalid PCI address. Reject those aliases as well as non-NVIDIA hardware.
    if (ids.VendorID != 0x10de || address.BusNumber > 255 || address.DeviceNumber > 31 ||
        address.FunctionNumber > 7) return false;
    if (!pci) return true;
    if (pci->domain || pci->bus != address.BusNumber || pci->device != address.DeviceNumber ||
        pci->pciId != (ids.DeviceID << 16 | ids.VendorID)) return false;
    if (!std::memchr(pci->busId, '\0', sizeof(pci->busId))) return false;
    const char* dot = std::strrchr(pci->busId, '.');
    return dot && dot[1] == '0' + static_cast<int>(address.FunctionNumber) && !dot[2];
}

inline double engineVolts(const D3DKMT_ADAPTERINFO& adapter) {
    D3DKMT_QUERYSTATISTICS stats{};
    stats.Type = D3DKMT_QUERYSTATISTICS_ADAPTER;
    stats.AdapterLuid = adapter.AdapterLuid;
    if (D3DKMTQueryStatistics(&stats) < 0) return 0;
    const auto count = stats.QueryResult.AdapterInformation.NodeCount;
    if (count > 256) return 0;
    for (unsigned i = 0; i < count; ++i) {
        D3DKMT_NODEMETADATA meta{};
        meta.NodeOrdinalAndAdapterIndex = i; // physical adapter 0
        if (query(adapter.hAdapter, KMTQAITYPE_NODEMETADATA, meta) < 0 ||
            meta.NodeData.EngineType != DXGK_ENGINE_TYPE_3D) continue;
        D3DKMT_NODE_PERFDATA perf{};
        perf.NodeOrdinal = i;
        if (query(adapter.hAdapter, KMTQAITYPE_NODEPERFDATA, perf) < 0) continue;
        // This is the reported 3D engine voltage in mV. Neither VoltageMax
        // nor a P-state table provides the current value. Zero is unavailable.
        if (perf.Voltage > 0 && perf.Voltage < 3000) return perf.Voltage / 1000.0;
    }
    return 0;
}

inline double voltage(HMODULE nvml, void* device) {
    // Voltage-only monitoring never loads or initializes NVML. Resolve a single
    // unambiguous physical NVIDIA adapter, or match its PCI address when available.
    Pci pci{};
    const bool known = nvml && device && adapterInfo(nvml, device, pci) == 0;
    D3DKMT_ADAPTERINFO adapters[32]{};
    D3DKMT_ENUMADAPTERS2 list{};
    list.NumAdapters = _countof(adapters);
    list.pAdapters = adapters;
    const auto status = D3DKMTEnumAdapters2(&list);
    unsigned found = 0;
    D3DKMT_ADAPTERINFO* target = nullptr;
    if (status >= 0 && list.NumAdapters <= _countof(adapters)) {
        for (unsigned i = 0; i < list.NumAdapters; ++i) {
            auto& item = adapters[i];
            D3DKMT_QUERY_DEVICE_IDS ids{};
            D3DKMT_ADAPTERADDRESS address{};
            if (query(item.hAdapter, KMTQAITYPE_PHYSICALADAPTERDEVICEIDS, ids) >= 0 &&
                query(item.hAdapter, KMTQAITYPE_ADAPTERADDRESS, address) >= 0 &&
                matches(address, ids.DeviceIds, known ? &pci : nullptr)) {
                ++found;
                target = &item;
            }
        }
    }
    const double volts = found == 1 ? engineVolts(*target) : 0;
    for (const auto& item : adapters) if (item.hAdapter) {
        D3DKMT_CLOSEADAPTER close{item.hAdapter};
        D3DKMTCloseAdapter(&close);
    }
    return volts;
}
} // namespace gpu_extra

class GpuExtra {
    ULONGLONG nextVolts_ = 0, nextTemp_ = 0;
public:
    // Optional fallback. Never replace a more specific source or retain stale samples.
    void sample(Samples& out, Mask mask, HMODULE nvml, void* device) {
        const auto now = GetTickCount64();
        if ((mask & bit(GpuVolts)) && !out.data[GpuVolts].valid() && now >= nextVolts_) {
            double volts = gpu_extra::voltage(nvml, device);
            if (volts > 0) out.data[GpuVolts] = {volts, Origin::Windows};
            else nextVolts_ = now + 60000;
        }
        if ((mask & bit(VramTemp)) && !out.data[VramTemp].valid() && nvml && device && now >= nextTemp_) {
            gpu_extra::Field field{};
            int rc = gpu_extra::memoryField(nvml, device, field);
            double degrees = gpu_extra::memoryCelsius(rc, field);
            if (degrees > 0) out.data[VramTemp] = {degrees, Origin::NVML};
            else nextTemp_ = now + (field.status == 3 || rc == 3 ? 60000 : 5000);
        }
    }
};
} // namespace fl

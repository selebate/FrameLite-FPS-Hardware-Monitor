#pragma once

#include <windows.h>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace fl {

struct AbReading {
    std::string name, unit;
    double value;
    unsigned source, gpu;
};

namespace mahm {
// MSI Afterburner SDK, MAHMSharedMemory.h, v2. The timestamp is 32-bit even on x64.
struct Header {
    uint32_t signature, version, headerSize, count, stride;
    int32_t timestamp;
    uint32_t gpuCount, gpuStride;
};
struct Entry {
    char name[260], unit[260], localizedName[260], localizedUnit[260], format[260];
    float data, minGraph, maxGraph;
    uint32_t flags, gpu, source;
};
static_assert(sizeof(Header) == 32 && sizeof(Entry) == 1324, "Unexpected MAHM layout");
constexpr uint32_t signature = 0x4d41484d, global = 0xffffffff;

inline bool text(const char (&field)[260], std::string_view& result) {
    auto end = static_cast<const char*>(std::memchr(field, 0, sizeof(field)));
    if (!end) return false;
    result = std::string_view(field, static_cast<size_t>(end - field));
    for (unsigned char ch : result) if (ch < 0x20 || ch == 0x7f) return false;
    return true;
}

inline std::vector<AbReading> decode(const void* view, size_t bytes, int64_t now) {
    if (!view || bytes < sizeof(Header)) return {};
    Header h{};
    std::memcpy(&h, view, sizeof(h));
    if (h.signature != signature || h.version >> 16 != 2 ||
        h.timestamp <= 0 || h.timestamp > now + 1 || h.timestamp < now - 5 ||
        h.headerSize < sizeof(Header) || h.headerSize > bytes ||
        h.stride < sizeof(Entry) || h.count > 16384 ||
        h.count > (bytes - h.headerSize) / h.stride) return {};
    const size_t end = h.headerSize + size_t(h.count) * h.stride;
    if (h.gpuCount && (h.gpuStride < 1304 || h.gpuCount > (bytes - end) / h.gpuStride)) return {};

    std::vector<AbReading> out;
    out.reserve(h.count);
    auto first = static_cast<const BYTE*>(view) + h.headerSize;
    for (size_t i = 0; i < h.count; ++i) {
        Entry e;
        std::memcpy(&e, first + i * h.stride, sizeof(e));
        // FLT_MAX marks unavailable readings. Graph limits are display hints, not validity bounds.
        // Only built-in GPU sources use dwGpu exclusively as an adapter index.
        // CPU1 .. CPU32 use the same field for logical CPU indices. Plugins can also reuse it.
        const bool gpuSensor = e.source < 0x50 || (e.source >= 0x60 && e.source <= 0x75) ||
                               (e.source >= 0xb0 && e.source <= 0xe3);
        if ((gpuSensor && e.gpu != global && e.gpu >= h.gpuCount) || !std::isfinite(e.data) ||
            std::fabs(e.data) == (std::numeric_limits<float>::max)()) continue;
        std::string_view name, unit;
        if (!text(e.name, name) || name.find_first_not_of(' ') == name.npos || !text(e.unit, unit)) continue;
        out.push_back({std::string(name), std::string(unit), e.data, e.source, e.gpu});
    }

    // Discard the snapshot if the producer quit or began a new polling interval.
    std::atomic_thread_fence(std::memory_order_acquire);
    Header after{};
    std::memcpy(&after, view, sizeof(after));
    if (std::memcmp(&after, &h, sizeof(h)) != 0) return {};
    return out;
}
} // namespace mahm

class Afterburner {
public:
    std::vector<AbReading> sample() const {
        // Open once per sample. No retained reference can keep a stale map alive after a crash.
        HANDLE file = OpenFileMappingW(FILE_MAP_READ, FALSE, L"MAHMSharedMemory");
        if (!file) return {};
        struct View {
            const void* data;
            ~View() { if (data) UnmapViewOfFile(data); }
        } view{MapViewOfFile(file, FILE_MAP_READ, 0, 0, 0)};
        CloseHandle(file);
        MEMORY_BASIC_INFORMATION info{};
        if (!view.data || !VirtualQuery(view.data, &info, sizeof(info)) ||
            info.State != MEM_COMMIT || info.BaseAddress != view.data ||
            (info.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return {};
        return mahm::decode(view.data, info.RegionSize, std::time(nullptr));
    }
};
} // namespace fl

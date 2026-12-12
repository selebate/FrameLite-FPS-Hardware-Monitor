#pragma once

#include <windows.h>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <string>
#include <utility>
#include <vector>

namespace fl {

struct HwReading {
    std::wstring group, name, unit;
    double value;
    unsigned type;
};

namespace hwinfo_detail {

// HWiNFO SM2 (hwisenssm2.h) uses packed fields, notably the 64-bit timestamp at
// offset 12 and the current reading at offset 284. Never dereference them unaligned.
template<class T> inline T load(const BYTE* ptr) noexcept {
    T value;
    std::memcpy(&value, ptr, sizeof(T));
    return value;
}

struct Layout {
    std::size_t groups, groupSize, groupCount, readings, readingSize, readingCount, bytes;
    bool utf8;
};

inline bool layout(const BYTE* p, std::size_t size, std::int64_t now, Layout& out) noexcept {
    if (size < 44 || now <= 0 || load<DWORD>(p) != 0x53695748) return false; // "HWiS"
    const auto version = load<DWORD>(p + 4);
    if (version != 1 && version != 2) return false;
    const bool hasPeriod = load<DWORD>(p + 8) >= 1;
    const std::size_t header = hasPeriod ? 48 : 44;
    if (size < header) return false;
    const auto stamp = load<std::int64_t>(p + 12);
    // poll_time is Unix seconds. Allow four normal polling intervals, or at
    // least eight seconds, but never accept a minute-old or future snapshot.
    const std::int64_t period = hasPeriod ? load<DWORD>(p + 44) : 0;
    const auto ageLimit = period < 2000 ? 8 : period > 15000 ? 60 : (period * 4 + 999) / 1000;
    if (stamp <= 0 || stamp > now || now - stamp >= ageLimit) return false;
    const bool wide = version == 2;
    out = {load<DWORD>(p + 20), load<DWORD>(p + 24), load<DWORD>(p + 28),
           load<DWORD>(p + 32), load<DWORD>(p + 36), load<DWORD>(p + 40), 0, wide};
    // The mapping can reserve much more than the active data. Only copy the
    // validated span, allowing larger per-record strides and inter-section gaps.
    constexpr std::size_t maxBytes = 32u * 1024 * 1024;
    if (size > maxBytes) size = maxBytes;
    if (out.groups < header || out.groups > out.readings || out.readings > size ||
        out.groupSize < (wide ? 392u : 264u) || out.readingSize < (wide ? 460u : 316u) ||
        !out.groupCount || !out.readingCount ||
        out.groupCount > (out.readings - out.groups) / out.groupSize ||
        out.readingCount > (size - out.readings) / out.readingSize) return false;
    out.bytes = out.readings + out.readingCount * out.readingSize;
    return true;
}

inline std::wstring text(const BYTE* bytes, int capacity, UINT codePage) {
    int n = 0;
    while (n < capacity && bytes[n]) ++n;
    if (!n) return {};
    wchar_t result[128];
    const int count = MultiByteToWideChar(codePage, codePage == CP_UTF8 ? MB_ERR_INVALID_CHARS : 0,
        reinterpret_cast<const char*>(bytes), n, result, 128);
    return std::wstring(result, static_cast<std::size_t>(count));
}

inline std::vector<HwReading> decode(const BYTE* data, std::size_t size, std::int64_t now) {
    Layout l{};
    if (!layout(data, size, now, l)) return {};
    std::vector<std::wstring> groups;
    groups.reserve(l.groupCount);
    for (std::size_t i = 0; i < l.groupCount; ++i)
        groups.push_back(text(data + l.groups + i * l.groupSize + 8, 128, CP_ACP));
    std::vector<HwReading> result;
    result.reserve(l.readingCount);
    for (std::size_t i = 0; i < l.readingCount; ++i) {
        const BYTE* r = data + l.readings + i * l.readingSize;
        const unsigned type = load<DWORD>(r), index = load<DWORD>(r + 4);
        if (type == 0 || type > 8) continue;
        if (index >= l.groupCount) return {}; // inconsistent descriptor table
        const double value = load<double>(r + 284);
        if (!std::isfinite(value) || groups[index].empty()) continue;
        // User labels (including the v2 UTF-8 names) can be translated or renamed.
        // Keep both original English fields, but prefer the v2 UTF-8 unit.
        auto name = text(r + 12, 128, CP_ACP);
        if (name.empty()) continue;
        std::wstring unit;
        if (l.utf8) unit = text(r + 444, 16, CP_UTF8);
        if (unit.empty()) unit = text(r + 268, 16, CP_ACP);
        result.push_back({groups[index], std::move(name), std::move(unit), value, type});
    }
    return result;
}

// Close the mapping every sample so an exited producer cannot be kept alive.
// No sensor strings are converted while the producer's mutex is owned.
struct View {
    const BYTE* data = nullptr;
    HANDLE mutex = nullptr;
    bool locked = false;
    View() = default;
    View(const View&) = delete;
    View& operator=(const View&) = delete;
    ~View() {
        if (locked) ReleaseMutex(mutex);
        if (mutex) CloseHandle(mutex);
        if (data) UnmapViewOfFile(data);
    }
};

inline bool snapshot(const wchar_t* mapName, const wchar_t* mutexName, std::int64_t now,
                     std::vector<BYTE>& buffer) {
    View view;
    const auto map = OpenFileMappingW(FILE_MAP_READ, FALSE, mapName);
    if (!map) return false;
    view.data = static_cast<const BYTE*>(MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0));
    CloseHandle(map);
    MEMORY_BASIC_INFORMATION info{};
    if (!view.data || !VirtualQuery(view.data, &info, sizeof(info)) || info.State != MEM_COMMIT ||
        info.BaseAddress != view.data || (info.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
    Layout l{};
    if (!layout(view.data, info.RegionSize, now, l)) return false;
    buffer.resize(l.bytes);
    view.mutex = OpenMutexW(SYNCHRONIZE, FALSE, mutexName);
    if (view.mutex) {
        const DWORD result = WaitForSingleObject(view.mutex, 5);
        view.locked = result == WAIT_OBJECT_0 || result == WAIT_ABANDONED;
        if (result != WAIT_OBJECT_0) return false;
    }
    // Some installations grant read-only access to the map but no mutex access.
    // In that case require all bytes, including poll_time, to match a second read.
    for (int attempt = 0; attempt < 3; ++attempt) {
        std::memcpy(buffer.data(), view.data, buffer.size());
        std::atomic_signal_fence(std::memory_order_seq_cst);
        if (view.locked || !std::memcmp(buffer.data(), view.data, buffer.size()))
            return layout(buffer.data(), buffer.size(), now, l) && l.bytes == buffer.size();
    }
    return false;
}

} // namespace hwinfo_detail

// Owned by the hardware sampling thread. No stored values are returned on failure.
class HwInfo {
    std::vector<BYTE> buffer_;
public:
    std::vector<HwReading> sample() {
        const auto now = std::time(nullptr);
        if (!hwinfo_detail::snapshot(L"Global\\HWiNFO_SENS_SM2", L"Global\\HWiNFO_SM2_MUTEX", now, buffer_) &&
            !hwinfo_detail::snapshot(L"Local\\HWiNFO_SENS_SM2", L"Local\\HWiNFO_SM2_MUTEX", now, buffer_))
            return {};
        return hwinfo_detail::decode(buffer_.data(), buffer_.size(), now);
    }
};

} // namespace fl

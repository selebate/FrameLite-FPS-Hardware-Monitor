#include "hwinfo.h"
#include <cassert>
#include <cstdio>
#include <limits>
#include <thread>

// Synthetic records only. Never create, write or lock a real HWiNFO object.
namespace {
constexpr std::int64_t now = 1800000000;
using Bytes = std::vector<BYTE>;

template<class T> void put(Bytes& bytes, std::size_t offset, T value) {
    assert(offset + sizeof(value) <= bytes.size());
    std::memcpy(bytes.data() + offset, &value, sizeof(value));
}

template<std::size_t N> void label(Bytes& bytes, std::size_t offset, const char (&value)[N]) {
    assert(offset + N <= bytes.size());
    std::memcpy(bytes.data() + offset, value, N);
}

struct Fixture {
    DWORD start, stride, readings, width;
    Bytes bytes;
    explicit Fixture(bool v2, DWORD padding = 0)
        : start(v2 ? 48 : 44), stride((v2 ? 392 : 264) + padding),
          readings(start + 2 * stride + padding), width((v2 ? 460 : 316) + padding),
          bytes(readings + width * 3) {
        label(bytes, 0, "HWiS");
        put(bytes, 4, v2 ? 2u : 1u);
        put(bytes, 8, v2 ? 1u : 0u);
        put(bytes, 12, now - 1);
        put(bytes, 20, start);
        put(bytes, 24, stride);
        put(bytes, 28, 2u);
        put(bytes, 32, readings);
        put(bytes, 36, width);
        put(bytes, 40, 3u);
        if (v2) put(bytes, 44, 2000u);
        put(bytes, start, 9001u); // sensor ID differs from its array index
        label(bytes, start + 8, "CPU [#0]");
        label(bytes, start + 136, "USER CPU");
        label(bytes, start + stride + 8, "GPU [#0]");
        label(bytes, start + stride + 136, "USER GPU");
        put(bytes, readings, 1u);
        put(bytes, readings + 4, 0u);
        label(bytes, readings + 12, "CPU (Tctl/Tdie)");
        label(bytes, readings + 140, "USER LABEL");
        label(bytes, readings + 268, "C");
        put(bytes, readings + 284, 64.375);
        put(bytes, readings + 292, 21.0);
        if (v2) {
            label(bytes, start + 264, u8"改名的处理器");
            label(bytes, readings + 316, u8"改名的温度");
            label(bytes, readings + 444, u8"°C");
        }
        put(bytes, readings + width, 5u);
        put(bytes, readings + width + 4, 1u);
        label(bytes, readings + width + 12, "GPU Power");
        label(bytes, readings + width + 268, "W");
        put(bytes, readings + width + 284, 245.5);
        put(bytes, readings + 2 * width, 8u);
        label(bytes, readings + 2 * width + 12, "Status");
        put(bytes, readings + 2 * width + 284, 0.0);
    }
};

std::vector<fl::HwReading> read(const Bytes& b) {
    return fl::hwinfo_detail::decode(b.data(), b.size(), now);
}

void verify(bool v2, DWORD padding) {
    Fixture t(v2, padding);
    auto values = read(t.bytes);
    assert(values.size() == 3);
    assert(values[0].group == L"CPU [#0]" && values[0].name == L"CPU (Tctl/Tdie)");
    assert(values[0].unit == (v2 ? L"°C" : L"C") && values[0].value == 64.375 && values[0].type == 1);
    assert(values[1].group == L"GPU [#0]" && values[1].name == L"GPU Power");
    assert(values[1].unit == L"W" && values[1].value == 245.5 && values[1].type == 5);
    assert(values[2].value == 0.0 && values[2].unit.empty() && values[2].type == 8);
    for (std::size_t n = 0; n < t.bytes.size(); ++n)
        assert(fl::hwinfo_detail::decode(t.bytes.data(), n, now).empty());
}

void invalid() {
    Fixture t(true);
    for (const auto& invalidField : std::vector<std::pair<DWORD, DWORD>>{
            {0, 0x44414544}, {4, 0}, {4, 3}, {20, 44}, {20, MAXDWORD}, {24, 391}, {24, MAXDWORD},
            {28, 0}, {28, MAXDWORD}, {32, 49}, {32, MAXDWORD}, {36, 459}, {36, MAXDWORD},
            {40, 0}, {40, MAXDWORD}, {t.readings + 4, 2}}) {
        auto b = t.bytes;
        put(b, invalidField.first, invalidField.second);
        assert(read(b).empty());
    }
    for (auto stamp : std::vector<std::int64_t>{0, -1, now - 8, now + 1, INT64_MAX, INT64_MIN}) {
        auto b = t.bytes;
        put(b, 12, stamp);
        assert(read(b).empty());
    }
    put(t.bytes, 12, now - 9);
    put(t.bytes, 44, 5000u);
    assert(read(t.bytes).size() == 3); // longer configured polling period
    put(t.bytes, 12, now - 61);
    put(t.bytes, 44, MAXDWORD);
    assert(read(t.bytes).empty());
    put(t.bytes, 12, now);
    put(t.bytes, t.readings + 284, std::numeric_limits<double>::quiet_NaN());
    put(t.bytes, t.readings + t.width + 284, std::numeric_limits<double>::infinity());
    assert(read(t.bytes).size() == 1);
    put(t.bytes, t.readings + 2 * t.width, 0u);
    assert(read(t.bytes).empty());
    put(t.bytes, t.readings + 2 * t.width, 99u);
    assert(read(t.bytes).empty());
    Fixture f(true);
    f.bytes[f.readings + 444] = 0xff; // invalid UTF-8 falls back to ANSI
    assert(read(f.bytes).at(0).unit == L"C");
    std::memset(f.bytes.data() + f.readings + 12, 'x', 128);
    assert(read(f.bytes).at(0).name.size() == 128);
}

void mapping() {
    using fl::hwinfo_detail::snapshot;
    const auto base = L"Local\\FrameLite_HwTest_" + std::to_wstring(GetCurrentProcessId());
    const auto mutexName = base + L"_Mutex";
    Fixture t(true);
    Bytes buffer;
    auto take = [&] { return snapshot(base.c_str(), mutexName.c_str(), now, buffer); };
    assert(!take());
    HANDLE h = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, 4096, base.c_str());
    assert(h && GetLastError() != ERROR_ALREADY_EXISTS);
    auto ptr = static_cast<BYTE*>(MapViewOfFile(h, FILE_MAP_WRITE, 0, 0, 4096));
    assert(ptr && !take());
    std::memcpy(ptr, t.bytes.data(), t.bytes.size());
    assert(take() && buffer == t.bytes); // no mutex
    HANDLE mutex = CreateMutexW(nullptr, TRUE, mutexName.c_str());
    assert(mutex && GetLastError() != ERROR_ALREADY_EXISTS);
    std::thread blocked([&] { assert(!take()); });
    blocked.join();
    assert(ReleaseMutex(mutex));
    std::thread unlocked([&] { assert(take() && read(buffer).size() == 3); });
    unlocked.join();
    assert(WaitForSingleObject(mutex, 100) == WAIT_OBJECT_0);
    assert(ReleaseMutex(mutex));
    std::memcpy(ptr, "DEAD", 4);
    assert(!take());
    CloseHandle(mutex);
    UnmapViewOfFile(ptr);
    CloseHandle(h);
    assert(!take());
}
}

int main() {
    verify(false, 0);
    verify(false, 7);
    verify(true, 0);
    verify(true, 11);
    invalid();
    mapping();
    std::puts("HWiNFO SM2 tests passed (v1/v2, strides, original names, UTF-8, bounds, freshness, shared view, mutex).");
}

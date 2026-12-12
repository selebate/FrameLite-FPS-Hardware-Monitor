#include "mahm.h"
#include <cstdio>
#include <cstdlib>

namespace {
using namespace fl;
using namespace fl::mahm;

void check(bool ok, const char* name) {
    if (!ok) { std::fprintf(stderr, "FAILED: %s\n", name); std::exit(1); }
}

void synthetic() {
    constexpr int now = 1780000000;
    // Synthetic ordinary memory only. No named mapping or Afterburner process is required.
    struct Fixture {
        Header header;
        uint32_t extension;
        struct Row { Entry data; uint32_t extension; } rows[3];
        BYTE gpus[2][1304];
    } f{};
    f.header = {signature, 0x20001, offsetof(Fixture, rows), 3, sizeof(Fixture::Row),
                now, 2, sizeof(f.gpus[0])};
    f.rows[0].data = Entry{"GPU voltage", "V", "localized", "unit", "", 0.975f, 0, 0, 0, 1, 0x40};
    f.rows[1].data = Entry{"CPU clock", "MHz", "", "", "", 5600.0f, 0, 1000, 0, global, 0xa0};
    f.rows[2].data = Entry{"Temp limit", "", "", "", "", 0.0f, 0, 1, 0, 0, 0x70};
    auto read = [&] { return decode(&f, sizeof(f), now); };
    const auto result = read();
    check(result.size() == 3, "global + two devices, extended stride");
    check(result[0].gpu == 1 && result[0].name == "GPU voltage" && result[0].unit == "V" &&
          result[0].source == 0x40 && std::abs(result[0].value - 0.975) < 1e-6, "original sensor data");
    check(result[1].gpu == global && result[1].value == 5600, "global clock beyond graph limit");
    check(result[2].value == 0 && result[2].unit.empty(), "zero-valued unitless sensor");
    check(decode(nullptr, sizeof(f), now).empty() && decode(&f, sizeof(Header)-1, now).empty() &&
          decode(&f, sizeof(f)-1, now).empty(), "null and truncated views");
    check(decode(&f, sizeof(f), now + 6).empty() && decode(&f, sizeof(f), now - 2).empty(), "expired and future");

    Header original = f.header;
    auto reject = [&](const char* name) { check(read().empty(), name); f.header = original; };
    f.header.signature = 0xdead; reject("marked for release");
    f.header.version = 0x10000; reject("old layout");
    f.header.headerSize = 1; reject("short header");
    f.header.headerSize = 0xffffffff; reject("header overflow");
    f.header.stride = 0; reject("zero stride");
    f.header.count = 0xffffffff; reject("entry count overflow");
    f.header.gpuStride = 0; reject("zero GPU stride");
    f.header.gpuCount = 0xffffffff; reject("GPU count overflow");

    Entry& e = f.rows[0].data;
    Entry originalEntry = e;
    e = Entry{"CPU32 clock", "MHz", "", "", "", 5500.f, 0, 0, 0, 31, 0xa0};
    check(read().size() == 3 && read()[0].gpu == 31, "per-CPU index is not a GPU index");
    e = originalEntry;
    for (float bad : {(std::numeric_limits<float>::max)(), -(std::numeric_limits<float>::max)(),
                      std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()}) {
        e.data = bad;
        check(read().size() == 2, "isolated unavailable or non-finite reading");
    }
    e.data = 1.0f;
    e.gpu = 2; check(read().size() == 2, "invalid GPU index");
    e.gpu = 0;
    std::memset(e.unit, 'x', sizeof(e.unit)); check(read().size() == 2, "unterminated unit");
    e.unit[0] = 0;
    std::memset(e.name, 'x', sizeof(e.name)); check(read().size() == 2, "unterminated name");
    e.name[0] = 0; check(read().size() == 2, "empty name");
    f.header.gpuCount = f.header.gpuStride = 0;
    check(read().size() == 1 && read()[0].gpu == global, "global only");
    std::puts("MAHM synthetic checks passed");
}

// Escape non-ASCII bytes to distinguish the original sensor unit encoding from terminal encoding.
std::string escaped(const std::string& text) {
    std::string out;
    for (unsigned char c : text) {
        if (c >= 0x20 && c < 127) out += static_cast<char>(c);
        else {
            char hex[6]{};
            std::snprintf(hex, sizeof(hex), "\\x%02X", static_cast<unsigned>(c));
            out += hex;
        }
    }
    return out;
}

int live() {
    Afterburner source;
    for (int i = 0; i < 2; ++i) {
        if (i) Sleep(1000);
        auto rows = source.sample();
        std::printf("Read-only MAHM sample %d: %zu valid readings\n", i + 1, rows.size());
        if (rows.empty()) return 2;
        for (const auto& r : rows) {
            if (i && r.name != "CPU clock" && r.name != "CPU power" &&
                r.name != "CPU temperature" && r.name != "GPU voltage") continue;
            std::printf("%08X  %04X  %-32s  %10.4f  %s\n", r.gpu, r.source,
                        escaped(r.name).c_str(), r.value, escaped(r.unit).c_str());
        }
    }
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    synthetic();
    return argc == 2 && !std::strcmp(argv[1], "--live") ? live() : 0;
}

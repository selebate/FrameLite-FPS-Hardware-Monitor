#include "energy.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <limits>

int main(int argc, char** argv) {
    using fl::energy_detail::watts;
    PDH_FMT_COUNTERVALUE v{};
    v.CStatus = PDH_CSTATUS_VALID_DATA;
    v.doubleValue = 37611;
    assert(std::abs(watts(v) - 37.611) < 1e-8);
    v.CStatus = PDH_CSTATUS_NEW_DATA;
    v.doubleValue = 201234.5;
    assert(std::abs(watts(v) - 201.2345) < 1e-8);
    v.CStatus = PDH_CSTATUS_NO_INSTANCE;
    assert(watts(v) == -1);
    v.CStatus = PDH_CSTATUS_INVALID_DATA;
    assert(watts(v) == -1);
    v.CStatus = PDH_CSTATUS_VALID_DATA;
    const double invalid[] = {0, -1, 1.0e10, std::numeric_limits<double>::infinity(),
                              std::numeric_limits<double>::quiet_NaN()};
    for (double raw : invalid) { v.doubleValue = raw; assert(watts(v) == -1); }
    std::puts("Energy Meter conversions and unavailable-value tests passed.");
    if (argc != 2 || std::strcmp(argv[1], "--live")) return 0;

    fl::EnergyMeter sensor;
    int valid = 0;
    assert(sensor.sample() == -1);
    for (int i = 1; i <= 4; ++i) {
        Sleep(1000);
        const double package = sensor.sample();
        std::printf("RAPL_Package0_PKG  #%d  %.3f W\n", i, package);
        if (package > 0) ++valid;
    }
    sensor.close();
    sensor.close();
    assert(sensor.sample() == -1);
    Sleep(1000);
    const auto resumed = sensor.sample();
    std::printf("RAPL_Package0_PKG  after reopen  %.3f W\n", resumed);
    return valid && resumed > 0 ? 0 : 2;
}

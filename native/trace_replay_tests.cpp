// Offline regression against the upstream PresentMon v1 golden ETL/CSV pairs.
// Run from the project root. No live trace, administrator privileges or game needed.
#include "trace_core.h"
#include "present_frames.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
using Key = std::pair<uint64_t, uint64_t>; // swap chain, end QPC (PID isolated per replay)
struct Gold {
    uint64_t chain, end;
    double ms;
    bool dropped;
};
struct Target {
    std::string runtime;
    std::vector<Gold> rows;
};
struct Interval { uint64_t previous; uint32_t us; };
struct Totals {
    size_t pids = 0, expected = 0, matched = 0, missing = 0, extra = 0, wrong = 0;
    size_t rejected = 0, dropped = 0, lostSessions = 0, resets = 0, unordered = 0;
    long long bias = 0, maxError = 0;

    double percent(size_t count) const {
        return expected ? 100.0 * static_cast<double>(count) / expected : 0;
    }
    void report(const char* name) const {
        std::printf("%s: pids=%zu CSV=%zu matched=%zu (%.2f%%) missing=%zu (%.2f%%) "
                    "extra=%zu (%.2f%%) wrong=%zu sumDeltaUs=%lld maxAbsDeltaUs=%lld "
                    "rejectedPresents=%zu droppedInCSV=%zu lostSessions=%zu resets=%zu unordered=%zu\n",
                    name, pids, expected, matched, percent(matched), missing, percent(missing),
                    extra, percent(extra), wrong, bias, maxError, rejected, dropped,
                    lostSessions, resets, unordered);
    }
    bool exact() const {
        return expected && matched == expected && !missing && !extra && !wrong && !rejected &&
               !lostSessions && !resets && !unordered;
    }
};

void require(bool ok, const std::string& reason) {
    if (!ok) throw std::runtime_error(reason);
}

std::map<DWORD, Target> load(const std::string& path) {
    std::ifstream file(path);
    require(file.good(), "Cannot open " + path);
    std::map<DWORD, Target> targets;
    std::string line;
    bool header = true;
    while (std::getline(file, line)) {
        if (line.empty()) continue;
        if (header && line.compare(0, 3, "\xef\xbb\xbf") == 0) line.erase(0, 3);
        std::istringstream input(line);
        std::vector<std::string> fields;
        for (std::string s; std::getline(input, s, ','); ) fields.push_back(s);
        require(fields.size() == 20, "Unexpected CSV layout in " + path);
        if (header) {
            require(fields[0] == "Application" && fields[1] == "ProcessID" &&
                    fields[2] == "SwapChainAddress" && fields[3] == "Runtime" &&
                    fields[6] == "Dropped" && fields[9] == "msBetweenPresents" &&
                    fields[19] == "QPCTime", "Unexpected column names");
            header = false;
            continue;
        }
        if (fields[0] != "Presenter.exe") continue;
        auto& t = targets[std::stoul(fields[1])];
        if (t.rows.empty()) t.runtime = fields[3];
        require(t.runtime == fields[3], "Runtime changed inside golden PID");
        const auto chain = std::stoull(fields[2], nullptr, 16);
        // These fixtures are single-chain per PID. Fail loudly if their layout
        // changes: a winner-selection test needs different ground truth.
        require(t.rows.empty() || chain == t.rows.front().chain, "Multiple chains inside golden PID");
        t.rows.push_back({chain, std::stoull(fields[19]), std::stod(fields[9]), fields[6] == "1"});
    }
    require(file.eof() && !targets.empty(), "No Presenter.exe data in " + path);
    return targets;
}

void replay(int test, DWORD pid, const Target& target, Totals& total, bool display) {
    auto path = L"build\\upstream\\Tests\\Gold\\test_case_" + std::to_wstring(test) + L".etl";
    fl::TraceCore trace;
    ULONG code = trace.open(pid, path.c_str(), display);
    require(!code, "trace.open failed code=" + std::to_string(code));
    code = trace.process();
    require(!code, "trace.process failed code=" + std::to_string(code));
    const uint64_t frequency = trace.frequency();
    require(frequency > 0, "ETL did not provide a QPC frequency");
    fl::PresentFrames frames(frequency);
    std::map<Key, Interval> actual;
    std::map<uint64_t, uint64_t> last;
    const Totals before = total;
    ++total.pids;
    total.expected += target.rows.size();
    std::printf("ETL %d %s PID=%lu freq=%llu chain=0x%llx display=%d\n", test, target.runtime.c_str(),
                pid, frequency, target.rows.front().chain, int(display));
    trace.drain([&](uint64_t chain, uint64_t qpc, bool rejected) {
        // Official v1 output ignores IsLost / PresentFailed. A CSV row marked
        // Dropped is a valid submitted frame and remains part of the comparison.
        if (rejected) {
            ++total.rejected;
            std::printf("  rejected chain=0x%llx qpc=%llu\n", chain, qpc);
            return;
        }
        auto& previous = last[chain];
        if (previous && qpc <= previous) ++total.unordered;
        frames.add(chain, qpc, [&](uint32_t us) {
            const auto ok = actual.emplace(Key{chain, qpc}, Interval{previous, us}).second;
            if (!ok) ++total.extra;
        }, [&]() { ++total.resets; });
        previous = (std::max)(previous, qpc);
    });
    trace.stop();
    if (trace.lost()) ++total.lostSessions;

    uint64_t previousGold = 0;
    for (const auto& row : target.rows) {
        if (row.dropped) ++total.dropped;
        // Restore exact integer ticks before rounding to microseconds, including
        // .5 us cases where decimal text may parse one ulp below the true value.
        const double ticks = row.ms * static_cast<double>(frequency) / 1000.0;
        require(std::isfinite(ticks) && ticks >= 1 && std::abs(ticks - std::round(ticks)) < 1e-5,
                "CSV interval is not an integer number of ETL QPC ticks");
        const auto delta = static_cast<uint64_t>(std::llround(ticks));
        const auto expectedUs = std::llround(static_cast<double>(delta) * 1e6 / static_cast<double>(frequency));
        require(row.end >= delta && (!previousGold || row.end - delta == previousGold),
                "CSV start QPC disagrees with its previous end QPC");
        previousGold = row.end;
        auto found = actual.find({row.chain, row.end});
        if (found == actual.end()) {
            ++total.missing;
            if (total.missing - before.missing <= 3)
                std::printf("  missing previous=%llu end=%llu us=%lld\n", row.end - delta, row.end, expectedUs);
            continue;
        }
        const auto value = found->second;
        actual.erase(found);
        const auto error = static_cast<long long>(value.us) - expectedUs;
        total.bias += error;
        total.maxError = (std::max)(total.maxError, std::abs(error));
        if (value.previous == row.end - delta && error == 0) ++total.matched;
        else {
            ++total.wrong;
            std::printf("  wrong end=%llu previous=%llu expectedPrevious=%llu us=%u expectedUs=%lld\n",
                        row.end, value.previous, row.end - delta, value.us, expectedUs);
        }
    }
    for (const auto& extra : actual)
        std::printf("  extra chain=0x%llx end=%llu us=%u\n", extra.first.first, extra.first.second, extra.second.us);
    total.extra += actual.size();
    std::printf("  matched=%zu/%zu missing=%zu extra=%zu wrong=%zu sessionLoss=%d confirmed=%d\n",
                total.matched - before.matched, target.rows.size(), total.missing - before.missing,
                total.extra - before.extra, total.wrong - before.wrong, int(trace.lost()), int(frames.confirmed()));
}
} // namespace

int main(int argc, char** argv) {
    try {
        const bool allDisplay = argc == 2 && std::string(argv[1]) == "--all-display";
        require(argc == 1 || allDisplay, "Usage: trace_replay_tests.exe [--all-display]");
        Totals api, other;
        for (int test : {0, 2}) {
            const std::string path = "build\\upstream\\Tests\\Gold\\test_case_" + std::to_string(test) + "_v1.csv";
            for (const auto& entry : load(path)) {
                const auto& target = entry.second;
                const bool supported = target.runtime == "DXGI" || target.runtime == "D3D9";
                require(supported || target.runtime == "Other", "Unexpected golden runtime");
                // "Other" needs kernel display events. By default verify DXGI/D3D9
                // with lightweight collection. Also exercise full tracking on request.
                replay(test, entry.first, target, supported ? api : other, allDisplay || !supported);
            }
        }
        api.report("DXGI + D3D9");
        other.report("Other");
        require(api.pids == 9 && api.expected == 154 && other.pids == 3 && other.expected == 55,
                "Unexpected test coverage");
        return api.exact() && other.exact() ? 0 : 1;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Replay failed: %s\n", e.what());
        return 2;
    }
}

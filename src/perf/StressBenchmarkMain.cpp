/**
 * @file StressBenchmarkMain.cpp
 * @brief imhotep-stress-bench: run the stress scene headless and print per-system timings as JSON
 *
 * Program contract: prints one JSON object to stdout and exits 0, or prints an error
 * to stderr and exits nonzero. Needs no display, GL context, scene file or resources.
 */

#include "perf/StressBenchmark.h"

#include <cstdlib>
#include <iostream>
#include <limits>
#include <string>

namespace
{
    const char *kUsage =
        "usage: imhotep-stress-bench [--entities N] [--ticks N] [--warmup N]\n"
        "                            [--scripted-percent P] [--tweened-percent P]\n"
        "                            [--children-per-root N] [--seed N]\n";

    /// Parse a whole decimal number in [min, max]; false on anything else.
    bool ParseBounded(const std::string &text, long long min, long long max, long long &value)
    {
        if (text.empty() || text.find_first_not_of("0123456789") != std::string::npos || text.size() > 12)
        {
            return false;
        }
        value = std::stoll(text);
        return value >= min && value <= max;
    }
}

int main(int argc, char **argv)
{
    using namespace imhotep::perf;

    StressBenchmarkConfig config;
    for (int i = 1; i < argc; ++i)
    {
        const std::string flag = argv[i];
        if (flag == "--help" || flag == "-h")
        {
            std::cout << kUsage;
            return 0;
        }
        if (i + 1 >= argc)
        {
            std::cerr << "missing value for " << flag << "\n" << kUsage;
            return 2;
        }
        const std::string text = argv[++i];
        long long value = 0;
        bool ok = false;
        if (flag == "--entities" && (ok = ParseBounded(text, 1, 200000, value)))
            config.scene.entities = static_cast<size_t>(value);
        else if (flag == "--ticks" && (ok = ParseBounded(text, 1, 100000, value)))
            config.ticks = static_cast<size_t>(value);
        else if (flag == "--warmup" && (ok = ParseBounded(text, 0, 10000, value)))
            config.warmupTicks = static_cast<size_t>(value);
        else if (flag == "--scripted-percent" && (ok = ParseBounded(text, 0, 100, value)))
            config.scene.scriptedPercent = static_cast<int>(value);
        else if (flag == "--tweened-percent" && (ok = ParseBounded(text, 0, 100, value)))
            config.scene.tweenedPercent = static_cast<int>(value);
        else if (flag == "--children-per-root" && (ok = ParseBounded(text, 0, 1000, value)))
            config.scene.childrenPerRoot = static_cast<size_t>(value);
        else if (flag == "--seed" && (ok = ParseBounded(text, 0, std::numeric_limits<uint32_t>::max(), value)))
            config.scene.seed = static_cast<uint32_t>(value);

        if (!ok)
        {
            std::cerr << "invalid option or value: " << flag << " " << text << "\n" << kUsage;
            return 2;
        }
    }

    sol::state lua;
    StressBenchmarkResult result;
    std::string error;
    const bool ran = RunStressBenchmark(config, lua, result, error);
    // Release script objects while their Lua state is still alive.
    Registry::GetInstance().Shutdown();
    if (!ran)
    {
        std::cerr << error << "\n";
        return 1;
    }

    std::cout << StressBenchmarkToJson(config, result);
    return 0;
}

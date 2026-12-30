/**
 * @file StressBenchmarkMain.cpp
 * @brief imhotep-stress-bench: run the stress scene and print per-system timings as JSON
 *
 * Program contract: prints one JSON object to stdout and exits 0, or prints an error
 * to stderr and exits nonzero. By default needs no display, GL context, scene file or
 * resources. With --render it opens a window (a display, or xvfb-run on headless Linux),
 * loads shaders and cube.obj from res/, and also times drawing. Engine logging and
 * driver messages go to stderr so stdout stays one JSON object.
 */

#include "perf/StressBenchmark.h"

#include "util/Logger.h"
#include "util/PathResolver.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <limits>
#include <string>

#ifdef _WIN32
#include <io.h>
#define IMHOTEP_DUP _dup
#define IMHOTEP_DUP2 _dup2
#define IMHOTEP_CLOSE _close
#else
#include <unistd.h>
#define IMHOTEP_DUP dup
#define IMHOTEP_DUP2 dup2
#define IMHOTEP_CLOSE close
#endif

namespace
{
    const char *kUsage =
        "usage: imhotep-stress-bench [--entities N] [--ticks N] [--warmup N]\n"
        "                            [--scripted-percent P] [--tweened-percent P]\n"
        "                            [--children-per-root N] [--seed N]\n"
        "                            [--render [--shadows] [--sprites] [--width N] [--height N]]\n";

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

    /// Point file descriptor 1 at stderr while the engine runs, so the window, GL drivers and the
    /// engine's console log can't mix text into the JSON; Restore() puts stdout back.
    class StdoutToStderr
    {
    public:
        StdoutToStderr()
        {
            std::cout.flush();
            std::fflush(stdout);
            m_saved = IMHOTEP_DUP(1);
            if (m_saved >= 0)
            {
                IMHOTEP_DUP2(2, 1);
            }
        }
        ~StdoutToStderr() { Restore(); }

        void Restore()
        {
            if (m_saved < 0)
            {
                return;
            }
            std::cout.flush();
            std::fflush(stdout);
            IMHOTEP_DUP2(m_saved, 1);
            IMHOTEP_CLOSE(m_saved);
            m_saved = -1;
        }

    private:
        int m_saved = -1;
    };

    /// res/ for an installed bundle, else the repository's res/ next to the build folder.
    std::string ResourceRoot()
    {
        if (PathResolver::IsInstalledBundle())
        {
            return PathResolver::GetResourcePath();
        }
        return (std::filesystem::path(PathResolver::GetExecutableDir()) / ".." / "res").lexically_normal().string() + "/";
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
        if (flag == "--render")
        {
            config.render.enabled = true;
            continue;
        }
        if (flag == "--shadows")
        {
            config.render.shadows = true;
            continue;
        }
        if (flag == "--sprites")
        {
            config.render.sprites = true;
            continue;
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
        else if (flag == "--width" && (ok = ParseBounded(text, 64, 7680, value)))
            config.render.width = static_cast<int>(value);
        else if (flag == "--height" && (ok = ParseBounded(text, 64, 4320, value)))
            config.render.height = static_cast<int>(value);

        if (!ok)
        {
            std::cerr << "invalid option or value: " << flag << " " << text << "\n" << kUsage;
            return 2;
        }
    }

    if (!config.render.enabled)
    {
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

    config.resourceRoot = ResourceRoot();
    StdoutToStderr quietStdout;

    // RenderSystem and resource loading log through the engine logger; keep its file out of the way.
    const std::filesystem::path logFile =
        std::filesystem::temp_directory_path() / ("imhotep-stress-bench-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".log");
    imhotep::Logger::GetInstance().SetLogLevel("warning");
    imhotep::Logger::GetInstance().Initialize(logFile.string());

    StressBenchmarkResult result;
    std::string error;
    bool ran = OpenStressRenderContext(config.render, result.render, error);
    if (ran)
    {
        sol::state lua;
        ran = RunStressBenchmark(config, lua, result, error);
        // Release script objects and render components while Lua and the GL context are alive.
        Registry::GetInstance().Shutdown();
        CloseStressRenderContext();
    }

    imhotep::Logger::GetInstance().Shutdown();
    std::error_code ignored;
    std::filesystem::remove(logFile, ignored);
    quietStdout.Restore();

    if (!ran)
    {
        std::cerr << error << "\n";
        return 1;
    }
    std::cout << StressBenchmarkToJson(config, result);
    return 0;
}

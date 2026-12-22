/**
 * @file StressBenchmark.h
 * @brief Run the stress scene headless and report per-system timings
 *
 * Steps the same CPU systems as Game::StepFrame (ScriptSystem, TweenSystem,
 * HierarchySystem) at a fixed tick, timing each call. RenderSystem needs a GL
 * context and is not measured here.
 */

#pragma once

#include "perf/StressScene.h"
#include "perf/SystemTimings.h"

#include <string>
#include <vector>

namespace imhotep::perf
{
    /**
     * @brief How to run the benchmark
     */
    struct StressBenchmarkConfig
    {
        StressSceneConfig scene;    ///< Scene to build
        size_t ticks = 300;         ///< Timed ticks
        size_t warmupTicks = 10;    ///< Untimed ticks run first
        double tickSeconds = 1.0 / 60.0; ///< Fixed delta passed to each system
    };

    /**
     * @brief Benchmark output
     */
    struct StressBenchmarkResult
    {
        StressSceneStats scene;                      ///< What was built
        double buildMs = 0.0;                        ///< Time to build the scene
        std::vector<SystemTimingSummary> systems;    ///< One entry per timed system
        SystemTimingSummary tick;                    ///< All timed systems together, per tick
        std::vector<std::pair<std::string, size_t>> systemEntities; ///< Entities each system iterates
    };

    /**
     * @brief Build the stress scene in the Registry singleton and run it
     * @param config Scene and run settings
     * @param lua Lua state that owns the scene's script objects; keep it alive until Registry::Shutdown()
     * @param result Filled on success
     * @param error Set on failure
     * @return false if the scene's Lua could not be loaded
     * @note Leaves the scene in the Registry; call Registry::Shutdown() to clear it.
     */
    bool RunStressBenchmark(const StressBenchmarkConfig &config, sol::state &lua,
                            StressBenchmarkResult &result, std::string &error);

    /**
     * @brief Serialize a result as JSON
     * @param config Settings the result came from (echoed back)
     * @param result Benchmark output
     */
    std::string StressBenchmarkToJson(const StressBenchmarkConfig &config, const StressBenchmarkResult &result);
}

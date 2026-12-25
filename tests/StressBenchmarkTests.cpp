/**
 * @file StressBenchmarkTests.cpp
 * @brief Headless checks for SystemTimings, the stress scene and the stress benchmark
 */

#include "perf/StressBenchmark.h"

#include <doctest/doctest.h>

#include <cmath>
#include <string>

namespace
{
    /// Equal to within 1e-9 for the small values used here.
    doctest::Approx Near(double expected)
    {
        return doctest::Approx(expected).epsilon(5e-11);
    }
}

TEST_CASE("SystemTimings summaries")
{
    using imhotep::perf::SystemTimings;

    const auto summary = SystemTimings::SummarizeSamples("s", {5.0, 1.0, 4.0, 2.0, 3.0});
    CHECK_MESSAGE(summary.samples == 5, "sample count");
    CHECK_MESSAGE(summary.totalMs == Near(15.0), "total");
    CHECK_MESSAGE(summary.meanMs == Near(3.0), "mean");
    CHECK_MESSAGE(summary.p50Ms == Near(3.0), "median is nearest rank");
    CHECK_MESSAGE(summary.p95Ms == Near(5.0), "p95 is nearest rank");
    CHECK_MESSAGE(summary.maxMs == Near(5.0), "max");

    const auto empty = SystemTimings::SummarizeSamples("e", {});
    CHECK_MESSAGE(empty.samples == 0, "empty summary is zero");
    CHECK_MESSAGE(empty.meanMs == 0.0, "empty summary is zero");

    SystemTimings timings;
    timings.Record("B", 1.0);
    timings.Record("A", 2.0);
    timings.Record("B", 3.0);
    { imhotep::perf::ScopedSystemTimer off(nullptr, "Off"); }
    const auto all = timings.Summarize();
    REQUIRE_MESSAGE(all.size() == 2, "null timer records nothing");
    CHECK_MESSAGE(all[0].name == "B", "first-recorded order kept");
    CHECK_MESSAGE(all[0].samples == 2, "first-recorded order kept");
    CHECK_MESSAGE(all[1].name == "A", "second system kept");
    CHECK_MESSAGE(all[1].samples == 1, "second system kept");
    timings.Clear();
    CHECK_MESSAGE(timings.Summarize().empty(), "clear drops samples");
}

TEST_CASE("Stress benchmark builds the scene and times every system")
{
    using namespace imhotep::perf;

    StressBenchmarkConfig config;
    config.scene.entities = 250;
    config.scene.scriptedPercent = 100;
    config.scene.tweenedPercent = 100;
    config.scene.childrenPerRoot = 4;
    config.ticks = 5;
    config.warmupTicks = 1;

    sol::state lua;
    StressBenchmarkResult result;
    std::string error;
    Registry &registry = Registry::GetInstance();
    REQUIRE_MESSAGE(RunStressBenchmark(config, lua, result, error), "benchmark runs: ", error);

    CHECK_MESSAGE(result.scene.entities == 250, "entity count");
    CHECK_MESSAGE(result.scene.roots == 50, "one root per five entities");
    CHECK_MESSAGE(result.scene.children == 200, "one root per five entities");
    CHECK_MESSAGE(result.scene.scripted == 250, "100 percent shares");
    CHECK_MESSAGE(result.scene.tweened == 250, "100 percent shares");
    CHECK_MESSAGE(registry.GetEntityCount() == 250, "registry holds the scene");

    REQUIRE_MESSAGE(result.systems.size() == 3, "three timed systems");
    CHECK_MESSAGE(result.systems[0].name == "ScriptSystem", "script system first");
    CHECK_MESSAGE(result.systems[1].name == "TweenSystem", "tween system second");
    CHECK_MESSAGE(result.systems[2].name == "HierarchySystem", "hierarchy system third");
    for (const auto &summary : result.systems)
    {
        CHECK_MESSAGE(summary.samples == 5, summary.name, " has one sample per timed tick");
    }
    CHECK_MESSAGE(result.tick.samples == 5, "one tick sample per timed tick");

    // Systems actually ran: scripts moved the first root, tweens grew its scale,
    // and the hierarchy wrote its world matrix.
    const EntityID first = registry.GetEntityByName("stress_0");
    const Transform &transform = registry.GetComponent<Transform>(first);
    CHECK_MESSAGE(transform.Scale.x > 1.0f, "tween changed scale");
    const WorldTransform &world = registry.GetComponent<WorldTransform>(first);
    CHECK_MESSAGE(std::fabs(world.matrix[3][0] - transform.Pos.x) < 1e-4f, "hierarchy wrote world position");

    const std::string json = StressBenchmarkToJson(config, result);
    for (const char *key : {"\"systems\"", "\"ScriptSystem\"", "\"ms_per_tick\"", "\"not_measured\"", "\"build_ms\""})
    {
        CHECK_MESSAGE(json == doctest::Contains(key), "json has ", std::string(key));
    }

    registry.Shutdown();
    CHECK_MESSAGE(registry.GetEntityCount() == 0, "shutdown clears the scene");
}

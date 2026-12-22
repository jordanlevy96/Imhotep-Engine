/**
 * @file StressBenchmarkTests.cpp
 * @brief Headless checks for SystemTimings, the stress scene and the stress benchmark
 */

#include "perf/StressBenchmark.h"

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

namespace
{
    void Require(bool condition, const std::string &message)
    {
        if (!condition)
        {
            throw std::runtime_error(message);
        }
    }

    bool Near(double a, double b)
    {
        return std::fabs(a - b) < 1e-9;
    }

    void TestSummaries()
    {
        using imhotep::perf::SystemTimings;

        const auto summary = SystemTimings::SummarizeSamples("s", {5.0, 1.0, 4.0, 2.0, 3.0});
        Require(summary.samples == 5, "sample count");
        Require(Near(summary.totalMs, 15.0), "total");
        Require(Near(summary.meanMs, 3.0), "mean");
        Require(Near(summary.p50Ms, 3.0), "median is nearest rank");
        Require(Near(summary.p95Ms, 5.0), "p95 is nearest rank");
        Require(Near(summary.maxMs, 5.0), "max");

        const auto empty = SystemTimings::SummarizeSamples("e", {});
        Require(empty.samples == 0 && empty.meanMs == 0.0, "empty summary is zero");

        SystemTimings timings;
        timings.Record("B", 1.0);
        timings.Record("A", 2.0);
        timings.Record("B", 3.0);
        { imhotep::perf::ScopedSystemTimer off(nullptr, "Off"); }
        const auto all = timings.Summarize();
        Require(all.size() == 2, "null timer records nothing");
        Require(all[0].name == "B" && all[0].samples == 2, "first-recorded order kept");
        Require(all[1].name == "A" && all[1].samples == 1, "second system kept");
        timings.Clear();
        Require(timings.Summarize().empty(), "clear drops samples");
    }

    void TestBenchmark()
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
        Require(RunStressBenchmark(config, lua, result, error), "benchmark runs: " + error);

        Require(result.scene.entities == 250, "entity count");
        Require(result.scene.roots == 50 && result.scene.children == 200, "one root per five entities");
        Require(result.scene.scripted == 250 && result.scene.tweened == 250, "100 percent shares");
        Require(registry.GetEntityCount() == 250, "registry holds the scene");

        Require(result.systems.size() == 3, "three timed systems");
        Require(result.systems[0].name == "ScriptSystem", "script system first");
        Require(result.systems[1].name == "TweenSystem", "tween system second");
        Require(result.systems[2].name == "HierarchySystem", "hierarchy system third");
        for (const auto &summary : result.systems)
        {
            Require(summary.samples == 5, summary.name + " has one sample per timed tick");
        }
        Require(result.tick.samples == 5, "one tick sample per timed tick");

        // Systems actually ran: scripts moved the first root, tweens grew its scale,
        // and the hierarchy wrote its world matrix.
        const EntityID first = registry.GetEntityByName("stress_0");
        const Transform &transform = registry.GetComponent<Transform>(first);
        Require(transform.Scale.x > 1.0f, "tween changed scale");
        const WorldTransform &world = registry.GetComponent<WorldTransform>(first);
        Require(std::fabs(world.matrix[3][0] - transform.Pos.x) < 1e-4f, "hierarchy wrote world position");

        const std::string json = StressBenchmarkToJson(config, result);
        for (const char *key : {"\"systems\"", "\"ScriptSystem\"", "\"ms_per_tick\"", "\"not_measured\"", "\"build_ms\""})
        {
            Require(json.find(key) != std::string::npos, std::string("json has ") + key);
        }

        registry.Shutdown();
        Require(registry.GetEntityCount() == 0, "shutdown clears the scene");
    }
}

int main()
{
    try
    {
        TestSummaries();
        TestBenchmark();
    }
    catch (const std::exception &e)
    {
        std::cerr << "[FAIL] " << e.what() << std::endl;
        return 1;
    }
    std::cout << "[PASS] stress benchmark tests" << std::endl;
    return 0;
}

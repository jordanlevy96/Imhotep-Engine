/**
 * @file StressBenchmark.cpp
 * @brief Headless stress run with per-system timing
 */

#include "perf/StressBenchmark.h"

#include "systems/HierarchySystem.h"
#include "systems/ScriptSystem.h"
#include "systems/TweenSystem.h"

#include <chrono>
#include <iomanip>
#include <sstream>

namespace imhotep::perf
{
    namespace
    {
        /// One game tick's CPU systems, in Game::StepFrame order, each under its own timer.
        void StepSystems(SystemTimings *timings, double tickSeconds)
        {
            {
                ScopedSystemTimer timer(timings, "ScriptSystem");
                ScriptSystem::Update(static_cast<float>(tickSeconds));
            }
            {
                ScopedSystemTimer timer(timings, "TweenSystem");
                TweenSystem::Update(static_cast<float>(tickSeconds));
            }
            {
                ScopedSystemTimer timer(timings, "HierarchySystem");
                HierarchySystem::Update();
            }
        }

        void WriteSummary(std::ostringstream &out, const SystemTimingSummary &summary)
        {
            out << "\"ms_per_tick\": {\"mean\": " << summary.meanMs << ", \"p50\": " << summary.p50Ms
                << ", \"p95\": " << summary.p95Ms << ", \"max\": " << summary.maxMs << "}, \"total_ms\": "
                << summary.totalMs << ", \"samples\": " << summary.samples;
        }
    }

    bool RunStressBenchmark(const StressBenchmarkConfig &config, sol::state &lua,
                            StressBenchmarkResult &result, std::string &error)
    {
        Registry &registry = Registry::GetInstance();
        if (!PrepareStressLua(lua, registry))
        {
            error = "stress scene Lua failed to load";
            return false;
        }

        const auto buildStart = std::chrono::steady_clock::now();
        result.scene = BuildStressScene(registry, lua, config.scene);
        result.buildMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - buildStart).count();

        result.systemEntities = {
            {"ScriptSystem", registry.GetComponentSet<ScriptComponent>().GetEntities().size()},
            {"TweenSystem", registry.GetComponentSet<Tween>().GetEntities().size()},
            {"HierarchySystem", registry.GetComponentSet<HierarchyComponent>().GetEntities().size()},
        };

        for (size_t i = 0; i < config.warmupTicks; ++i)
        {
            StepSystems(nullptr, config.tickSeconds);
        }

        SystemTimings timings;
        std::vector<double> tickSamples;
        tickSamples.reserve(config.ticks);
        for (size_t i = 0; i < config.ticks; ++i)
        {
            const auto tickStart = std::chrono::steady_clock::now();
            StepSystems(&timings, config.tickSeconds);
            tickSamples.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tickStart).count());
        }

        result.systems = timings.Summarize();
        result.tick = SystemTimings::SummarizeSamples("tick", std::move(tickSamples));
        return true;
    }

    std::string StressBenchmarkToJson(const StressBenchmarkConfig &config, const StressBenchmarkResult &result)
    {
        std::ostringstream out;
        out << std::fixed << std::setprecision(4);
        out << "{\n";
        out << "  \"benchmark\": \"stress_scene\",\n";
        out << "  \"config\": {\"entities\": " << config.scene.entities
            << ", \"scripted_percent\": " << config.scene.scriptedPercent
            << ", \"tweened_percent\": " << config.scene.tweenedPercent
            << ", \"children_per_root\": " << config.scene.childrenPerRoot
            << ", \"seed\": " << config.scene.seed
            << ", \"ticks\": " << config.ticks
            << ", \"warmup_ticks\": " << config.warmupTicks
            << ", \"tick_seconds\": " << std::setprecision(6) << config.tickSeconds << std::setprecision(4) << "},\n";
        out << "  \"scene\": {\"entities\": " << result.scene.entities
            << ", \"roots\": " << result.scene.roots
            << ", \"children\": " << result.scene.children
            << ", \"scripted\": " << result.scene.scripted
            << ", \"tweened\": " << result.scene.tweened
            << ", \"build_ms\": " << result.buildMs << "},\n";
        out << "  \"systems\": [\n";
        for (size_t i = 0; i < result.systems.size(); ++i)
        {
            const SystemTimingSummary &summary = result.systems[i];
            size_t entities = 0;
            for (const auto &[name, count] : result.systemEntities)
            {
                if (name == summary.name)
                {
                    entities = count;
                }
            }
            out << "    {\"name\": \"" << summary.name << "\", \"entities\": " << entities << ", ";
            WriteSummary(out, summary);
            out << "}" << (i + 1 < result.systems.size() ? "," : "") << "\n";
        }
        out << "  ],\n";
        out << "  \"tick\": {";
        WriteSummary(out, result.tick);
        out << "},\n";
        out << "  \"not_measured\": [\"RenderSystem (needs a GL context)\"]\n";
        out << "}\n";
        return out.str();
    }
}

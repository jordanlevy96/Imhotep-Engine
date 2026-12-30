/**
 * @file StressBenchmark.cpp
 * @brief Headless stress run with per-system timing
 */

#include "perf/StressBenchmark.h"

#include "util/Config.h"
#include "util/FrameCapture.h"

#include "components/RenderComponent.h"
#include "controllers/WindowManager.h"
#include "systems/HierarchySystem.h"
#include "systems/RenderSystem.h"
#include "systems/ScriptSystem.h"
#include "systems/TweenSystem.h"

#include <chrono>
#include <memory>
#include <iomanip>
#include <sstream>

namespace imhotep::perf
{
    namespace
    {
        /// One game tick's CPU systems, in Game::StepFrame order, each under its own timer,
        /// then (with a camera) one frame drawn through RenderSystem.
        void StepSystems(SystemTimings *timings, double tickSeconds, Camera *camera, bool shadows)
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
            if (camera == nullptr)
            {
                return;
            }
            if (shadows)
            {
                ScopedSystemTimer timer(timings, "ShadowMap");
                RenderSystem::DrawShadows(*camera);
            }
            {
                // CPU side: clear, sort the entities into batches, upload and draw them.
                ScopedSystemTimer timer(timings, "RenderSystem");
                glClearColor(kStressClearColor[0], kStressClearColor[1], kStressClearColor[2], 1.0f);
                glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
                RenderSystem::Update(camera, static_cast<float>(tickSeconds));
            }
            {
                // Drivers queue draw calls; glFinish waits until the GPU has drawn them,
                // so this is the rasterization cost RenderSystem's timer does not see.
                ScopedSystemTimer timer(timings, "GpuFinish");
                glFinish();
            }
        }

        /// Present the frame outside the timers (vsync is off) and keep the window responsive.
        void Present(Camera *camera)
        {
            if (camera != nullptr)
            {
                WindowManager &windows = WindowManager::GetInstance();
                windows.SwapBuffers();
                windows.PollEvents();
            }
        }

        /// Escape a driver string (GL_RENDERER, GL_VERSION) for a JSON string value.
        std::string JsonEscape(const std::string &text)
        {
            std::string escaped;
            for (const char c : text)
            {
                if (c == '"' || c == '\\')
                {
                    escaped += '\\';
                    escaped += c;
                }
                else if (static_cast<unsigned char>(c) >= 0x20)
                {
                    escaped += c;
                }
            }
            return escaped;
        }

        void WriteSummary(std::ostringstream &out, const SystemTimingSummary &summary)
        {
            SystemTimings::WriteSummaryJsonFields(out, summary, "ms_per_tick");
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

        std::unique_ptr<Camera> camera;
        if (config.render.enabled)
        {
            const auto attach = config.render.sprites ? AttachStressSprites : AttachStressRenderComponents;
            if (!attach(registry, config.resourceRoot, result.render, error))
            {
                return false;
            }
            camera = std::make_unique<Camera>(
                MakeStressCamera(result.render.framebufferWidth, result.render.framebufferHeight));
            if (config.render.shadows)
            {
                SceneEnvironment environment;
                environment.sunDirection = glm::normalize(glm::vec3(0.5f, -0.6f, -0.8f));
                environment.sunIntensity = 1.0f;
                RenderSystem::SetEnvironment(environment);
                RenderSystem::InitializeShadows(config.resourceRoot, Config().ShadowMapSize);
            }
        }

        result.systemEntities = {
            {"ScriptSystem", registry.GetComponentSet<ScriptComponent>().GetEntities().size()},
            {"TweenSystem", registry.GetComponentSet<Tween>().GetEntities().size()},
            {"HierarchySystem", registry.GetComponentSet<HierarchyComponent>().GetEntities().size()},
        };
        if (camera)
        {
            result.systemEntities.push_back({"ShadowMap", result.scene.entities});
            result.systemEntities.push_back({"RenderSystem", result.render.drawnEntities});
            result.systemEntities.push_back({"GpuFinish", result.render.drawnEntities});
        }

        for (size_t i = 0; i < config.warmupTicks; ++i)
        {
            StepSystems(nullptr, config.tickSeconds, camera.get(), config.render.shadows);
            Present(camera.get());
        }

        SystemTimings timings;
        std::vector<double> tickSamples;
        tickSamples.reserve(config.ticks);
        for (size_t i = 0; i < config.ticks; ++i)
        {
            const auto tickStart = std::chrono::steady_clock::now();
            StepSystems(&timings, config.tickSeconds, camera.get(), config.render.shadows);
            tickSamples.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tickStart).count());
            Present(camera.get());
        }

        if (camera)
        {
            // One more untimed frame, read back to confirm the scene is on screen.
            StepSystems(nullptr, config.tickSeconds, camera.get(), config.render.shadows);
            std::vector<std::uint8_t> rgb;
            std::string readError;
            if (FrameCapture::ReadBackBuffer(result.render.framebufferWidth, result.render.framebufferHeight, rgb, readError))
            {
                result.render.coveredPixelFraction = CoveredPixelFraction(rgb);
            }
            Present(camera.get());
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
            << ", \"tick_seconds\": " << std::setprecision(6) << config.tickSeconds << std::setprecision(4)
            << ", \"render\": " << (config.render.enabled ? "true" : "false")
            << ", \"shadows\": " << (config.render.enabled && config.render.shadows ? "true" : "false")
            << ", \"sprites\": " << (config.render.enabled && config.render.sprites ? "true" : "false") << "},\n";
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
        if (config.render.enabled)
        {
            out << "  \"render\": {\"gl_renderer\": \"" << JsonEscape(result.render.glRenderer)
                << "\", \"gl_version\": \"" << JsonEscape(result.render.glVersion)
                << "\", \"framebuffer\": [" << result.render.framebufferWidth << ", " << result.render.framebufferHeight
                << "], \"drawn_entities\": " << result.render.drawnEntities
                << ", \"light_entities\": " << result.render.lightEntities
                << ", \"covered_pixel_fraction\": " << result.render.coveredPixelFraction
                << ", \"vsync\": false},\n";
            out << "  \"not_measured\": []\n";
        }
        else
        {
            out << "  \"not_measured\": [\"RenderSystem (needs a GL context; run with --render)\"]\n";
        }
        out << "}\n";
        return out.str();
    }
}

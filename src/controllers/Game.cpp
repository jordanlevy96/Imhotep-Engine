/** @file Game.cpp Game loop and frame stepping. */

#include "controllers/Game.h"
#include "controllers/EngineCore.h"
#include "systems/HierarchySystem.h"
#include "systems/ReactiveUI.h"
#include "systems/RenderSystem.h"
#include "systems/ScriptSystem.h"
#include "systems/SkyBackgroundRenderer.h"
#include "systems/SpriteSystem.h"
#include "systems/TweenSystem.h"
#include "systems/TiledBackgroundRenderer.h"
#include "util/TransformUtils.h"
#include "util/Logger.h"
#include "util/ConfigLoader.h"
#include "util/FrameTiming.h"
#include "util/FrameCapture.h"
#include <algorithm>
#include <cmath>
#include <vector>
#include <chrono>
#include <iostream>
#include <thread>

Game &Game::GetInstance()
{
    static Game instance;
    return instance;
}

bool Game::Initialize(const std::string& configPath)
{
    std::cout << "[Game] Starting initialization..." << std::endl;

    // Load config and initialize EngineCore
    if (!m_core.Initialize(configPath, conf, &cam))
    {
        return false;
    }

    if (m_glowStrength)
    {
        SceneEnvironment environment = RenderSystem::GetEnvironment();
        auto &effects = environment.effects;
        auto bloom = std::find_if(effects.begin(), effects.end(),
                                  [](const SceneEffect &effect) { return effect.name == SceneEffect::Bloom; });
        if (bloom == effects.end())
        {
            bloom = effects.insert(effects.begin(), SceneEffect{SceneEffect::Bloom, true, {}});
        }
        bloom->enabled = true;
        bloom->settings["strength"] = *m_glowStrength;
        RenderSystem::SetEnvironment(environment);
    }

    // Get references to subsystems
    windowManager = m_core.GetWindowManager();
    htmlRenderer = m_core.GetHTMLRenderer();
    registry = m_core.GetRegistry();
    scriptManager = m_core.GetScriptManager();

    // Hold splash until HTML renderer completes first frame
    if (m_core.IsSplashActive())
    {
        double minSplashSeconds = m_testMode ? 0.0 : 1.0;
        auto splashStart = std::chrono::high_resolution_clock::now();

        LOG_INFO("[Game] Holding splash (min {:.1f}s, testMode={})", minSplashSeconds, m_testMode);

        while (!m_core.ShouldClose())
        {
            windowManager->PollEvents();

            auto elapsed = std::chrono::duration<double>(
                std::chrono::high_resolution_clock::now() - splashStart).count();

            bool rendererReady = htmlRenderer->HasCompletedFirstRender();
            bool timeReady = elapsed >= minSplashSeconds;

            if (rendererReady && timeReady)
            {
                LOG_INFO("[Game] Splash hold complete ({:.2f}s, rendererReady={})", elapsed, rendererReady);
                break;
            }

            m_core.RenderSplash();
            windowManager->SwapBuffers();

            std::this_thread::sleep_for(std::chrono::milliseconds(8));
        }

        m_core.DismissSplash();
    }

    // Initialize FPS tracking
    m_fpsUpdateTime = std::chrono::high_resolution_clock::now();

    // Keep the camera's aspect ratio in step with the window. The editor sizes
    // its camera to the scene viewport instead, so this lives in Game.
    if (m_resizeHandlerId == std::numeric_limits<size_t>::max())
    {
        m_resizeHandlerId = windowManager->RegisterInputHandler([this](const InputEvent &event)
        {
            if (event.type != InputTypes::Resize || cam == nullptr)
            {
                return false;
            }
            // Aspect ratio uses the window size, not the framebuffer size in the event.
            const glm::ivec2 windowSize(windowManager->GetSize());
            if (windowSize.x > 0 && windowSize.y > 0)
            {
                cam->SetViewport(windowSize.x, windowSize.y);
            }
            return false; // other handlers need the event too
        });
    }

    LOG_INFO("Game initialization complete");
    return true;
}

void Game::SetSimulationSpeed(SimulationSpeed speed)
{
    if (speed == SimulationSpeed::PAUSED && !IsPaused())
    {
        m_resumeSpeed = m_simSpeed;
    }
    m_simSpeed = speed;
}

void Game::Resume()
{
    if (IsPaused())
    {
        m_simSpeed = m_resumeSpeed;
    }
}

void Game::TogglePause()
{
    if (IsPaused())
    {
        Resume();
    }
    else
    {
        Pause();
    }
}

float Game::GetSimulationMultiplier() const
{
    switch (m_simSpeed)
    {
    case SimulationSpeed::PAUSED:
        return 0.0f;
    case SimulationSpeed::SLOW:
        return 0.5f;
    case SimulationSpeed::NORMAL:
        return 1.0f;
    case SimulationSpeed::FAST:
        return 2.0f;
    case SimulationSpeed::FASTER:
        return 3.0f;
    case SimulationSpeed::FASTEST:
        return 5.0f;
    case SimulationSpeed::UNCAPPED:
        return 1000.0f; // Always more than FrameTiming::MaxGameDelta lets through
    default:
        return 1.0f;
    }
}

void Game::Run()
{
    LOG_INFO("Starting main loop in {} mode", m_gameMode == GameMode::FIXED ? "FIXED" : "VARIABLE");

    if (m_gameMode == GameMode::VARIABLE && !m_frameControl)
    {
        RunVariableLoop();
    }
    else
    {
        RunFixedLoop();
    }
}

void Game::RunFrames(int count)
{
    LOG_INFO("Running {} smoke-test frames", count);

    FrameTiming timing(FrameTimingMode::FIXED, conf.targetFPS);
    windowManager->SetVSync(false);

    for (int i = 0; i < count && !m_core.ShouldClose(); i++)
    {
        StepFrame(timing);
    }

    LOG_INFO("Smoke test complete ({} frames)", count);
}

FrameStep Game::GetOneTick() const
{
    const double tickMs = 1000.0 / conf.targetFPS;
    return IsPaused() ? FrameStep{tickMs, 0.0, 0, tickMs} : FrameStep{tickMs, tickMs, 1, tickMs};
}

bool Game::CaptureFrame(const std::string &outputPath, int frames)
{
    // Exactly one simulation tick per frame, so the capture shows the same game time on any machine.
    windowManager->SetVSync(false);
    for (int i = 0; i < frames && !m_core.ShouldClose(); ++i)
    {
        windowManager->PollEvents();
        AdvanceFrame(GetOneTick());
    }
    if (m_core.ShouldClose())
    {
        std::cerr << "[FrameCapture] FAIL: window closed before the capture\n";
        return false;
    }
    Render();
    const glm::ivec2 size = windowManager->GetFramebufferSize();
    std::vector<std::uint8_t> pixels;
    std::string error;
    if (!FrameCapture::ReadBackBuffer(size.x, size.y, pixels, error) ||
        !FrameCapture::WritePNG(outputPath, size.x, size.y, pixels, error))
    {
        std::cerr << "[FrameCapture] FAIL: " << error << '\n';
        return false;
    }
    m_core.EndFrame();
    std::cout << "[FrameCapture] wrote " << outputPath << " (" << size.x << "x" << size.y << ")\n";
    return true;
}

void Game::StepFrame(FrameTiming &timing)
{
    windowManager->PollEvents();
    timing.SetSimulationMultiplier(GetSimulationMultiplier());
    timing.Update();
    int ticks = 0;
    while (timing.ShouldUpdateFixedStep())
    {
        ++ticks;
    }
    AdvanceFrame({timing.GetDelta(), timing.GetGameDelta(), ticks, timing.GetFixedDelta()});
}

int Game::PlayTicks(int ticks, const std::function<void(int)> &beforeTick)
{
    const double tickMs = 1000.0 / conf.targetFPS;
    int ticksRun = 0;
    while (ticksRun < ticks && !m_core.ShouldClose() && !IsPaused())
    {
        windowManager->PollEvents();
        beforeTick(ticksRun + 1);
        AdvanceSimulation({tickMs, tickMs, 1, tickMs});
        ++ticksRun;
    }
    return ticksRun;
}

void Game::AdvanceFrame(const FrameStep &step)
{
    AdvanceSimulation(step);
    Render();
    m_core.EndFrame();
}

void Game::AdvanceSimulation(const FrameStep &step)
{
    delta = step.realMs;
    gameDelta = 0.0;

    scriptManager->ProcessInput();

    // The frame's game time was measured before the input ran, so a pause or resume made there
    // starts with the next frame. Scripts, tweens and the sky then always cover the same time.
    const bool pausedByInput = IsPaused();
    double restMs = step.gameMs;
    for (int tick = 1; restMs > 0.0; ++tick)
    {
        if (tick <= step.ticks)
        {
            ScriptSystem::Update(step.tickMs);
        }
        const bool last = tick >= step.ticks || (IsPaused() && !pausedByInput);
        const int droppedTicks = std::max(0, step.ticks - tick); // Not 0 only when a script paused
        const double tweenMs = last ? restMs - droppedTicks * step.tickMs : step.tickMs;
        TweenSystem::Update(tweenMs);
        gameDelta += tweenMs;
        if (last)
        {
            break;
        }
        restMs -= tweenMs;
    }
    // Starts over once an hour, because a shader's floats lose their small steps in large numbers.
    m_effectSeconds = std::fmod(m_effectSeconds + gameDelta / 1000.0, 3600.0);

    SpriteSystem::AdvanceClock(gameDelta / 1000.0);

    HierarchySystem::Update();
}

void Game::EndFrame()
{
    m_core.EndFrame();
}

bool Game::ShouldClose()
{
    return m_core.ShouldClose();
}

void Game::RunFixedLoop()
{
    LOG_INFO("Starting FIXED loop ({} ticks per second)", conf.targetFPS);

    FrameTiming timing(FrameTimingMode::FIXED, conf.targetFPS);
    timing.SetVSync(true); // Enable VSync for fixed-speed games
    windowManager->SetVSync(true);

    while (!m_core.ShouldClose())
    {
        const FrameCommand command = m_frameControl ? m_frameControl() : FrameCommand::Run;
        if (command == FrameCommand::Run)
        {
            StepFrame(timing);
            TrackFPS();
            continue;
        }
        windowManager->PollEvents();
        if (command == FrameCommand::Tick)
        {
            AdvanceFrame(GetOneTick());
        }
        else if (command == FrameCommand::Redraw)
        {
            Render();
            m_core.EndFrame();
        }
        timing.Reset(); // The time that passes here is not the game's.
    }

    LOG_INFO("Exited FIXED main loop");
}

void Game::RunVariableLoop()
{
    LOG_INFO("Starting VARIABLE loop (decoupled sim/render)");

    // Initialize frame timing with variable speed (60 FPS sim, conf.targetFPS render)
    FrameTiming timing(FrameTimingMode::VARIABLE, 60.0, conf.targetFPS);
    timing.SetVSync(false); // We control frame timing
    windowManager->SetVSync(false);

    while (!m_core.ShouldClose())
    {
        // CRITICAL: Poll events first so window appears and responds
        windowManager->PollEvents();

        timing.SetSimulationMultiplier(GetSimulationMultiplier());
        timing.Update();
        int ticks = 0;
        while (timing.ShouldUpdateSimulation())
        {
            ++ticks;
        }
        AdvanceSimulation({timing.GetDelta(), timing.GetGameDelta(), ticks, timing.GetFixedDelta()});

        // Render at capped framerate (decoupled from simulation)
        if (timing.ShouldRenderFrame())
        {
            Render();
            m_core.EndFrame();
            TrackFPS();
        }

        // Sleep to avoid spinning CPU
        auto frameElapsed = timing.GetFrameElapsedMS();
        if (frameElapsed < 1.0)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }

    LOG_INFO("Exited VARIABLE main loop");
}

void Game::Render()
{
    // Ensure window scaling is up to date
    const glm::ivec2 framebuffer = windowManager->GetFramebufferSize();
    RenderSystem::DrawShadows(*cam, TiledBackgroundRenderer::GetInstance().GetShadowGroundHeight());
    glViewport(0, 0, framebuffer.x, framebuffer.y);
    m_sceneTarget.Begin({0, 0, framebuffer.x, framebuffer.y}, conf.AntiAliasing,
                        RenderSystem::GetEnvironment().effects, static_cast<float>(m_effectSeconds));

    // 0. Clear (sky is rendered as a fullscreen pass if enabled)
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    // 0.25 Sky background (optional)
    // The sky moves with game time: it stops in a pause and speeds up with the game.
    SkyBackgroundRenderer::GetInstance().Render(cam, static_cast<float>(gameDelta));

    // 0.5 Procedural tiled background (optional)
    TiledBackgroundRenderer::GetInstance().Render(cam, static_cast<float>(delta));

    // 1. Game Objects
    RenderSystem::Update(cam, delta);
    m_sceneTarget.End();

    // 2. UI
    htmlRenderer->Render();
}

void Game::TrackFPS()
{
    m_frameCount++;
    auto now = std::chrono::high_resolution_clock::now();
    m_fpsTime = std::chrono::duration_cast<std::chrono::milliseconds>(
                    now - m_fpsUpdateTime)
                    .count();

    // Update immediately after first 10 frames (to replace initial "0" values quickly)
    // Then update every second thereafter
    if ((m_frameCount == 10 && m_fpsTime < 1000.0) || m_fpsTime >= 1000.0)
    {
        int currentFPS = (int)(m_frameCount / (m_fpsTime / 1000.0));
        double currentFrameTime = m_fpsTime / m_frameCount;

        // Get reactive UI and Lua state
        ReactiveUI &reactiveUI = ReactiveUI::GetInstance();
        auto luaState = reactiveUI.GetLuaState();

        if (luaState)
        {
            // Update Lua state values - LuaUIState handles dirty flag
            luaState->SetValue("data.fps", currentFPS);
            luaState->SetValue("data.frameTime", std::to_string(currentFrameTime).substr(0, 5));

            // BackgroundTiles stats (updated by renderer during Render())
            const auto bgStats = TiledBackgroundRenderer::GetInstance().GetLastStats();
            luaState->SetValue("data.bg_tilesSelected", bgStats.selectedTiles);
            luaState->SetValue("data.bg_tilesCandidates", bgStats.visibleCandidates);
            luaState->SetValue("data.bg_cacheResident", bgStats.residentTiles);
            luaState->SetValue("data.bg_uploads", bgStats.uploadsThisFrame);
            luaState->SetValue("data.bg_pending", bgStats.pendingUploads);
            luaState->SetValue("data.bg_cacheHits", bgStats.cacheHits);
            luaState->SetValue("data.bg_cacheMisses", bgStats.cacheMisses);
            luaState->SetValue("data.bg_evictions", bgStats.evictions);

            // Update game mode and speed info
            const char *modeName = (m_gameMode == GameMode::FIXED) ? "FIXED" : "VARIABLE";
            luaState->SetValue("data.gameMode", std::string(modeName));

            const char *speedName;
            switch (m_simSpeed)
            {
            case SimulationSpeed::PAUSED:
                speedName = "PAUSED";
                break;
            case SimulationSpeed::SLOW:
                speedName = "SLOW";
                break;
            case SimulationSpeed::NORMAL:
                speedName = "NORMAL";
                break;
            case SimulationSpeed::FAST:
                speedName = "FAST";
                break;
            case SimulationSpeed::FASTER:
                speedName = "FASTER";
                break;
            case SimulationSpeed::FASTEST:
                speedName = "FASTEST";
                break;
            case SimulationSpeed::UNCAPPED:
                speedName = "UNCAPPED";
                break;
            default:
                speedName = "UNKNOWN";
                break;
            }

            float multiplier = GetSimulationMultiplier();
            std::string multiplierStr = (m_simSpeed == SimulationSpeed::UNCAPPED) ? "MAX" : std::to_string(multiplier).substr(0, 3) + "x";

            luaState->SetValue("data.simSpeed", std::string(speedName));
            luaState->SetValue("data.simMultiplier", multiplierStr);

            // GetRenderedHTML only re-renders if Lua state is dirty
            htmlRenderer->UpdateHTML(reactiveUI.GetRenderedHTML());
        }

        m_frameCount = 0;
        m_fpsUpdateTime = now;
    }
}

void Game::CloseWindow()
{
    windowManager->CloseWindow();
}

void Game::Shutdown()
{
    LOG_INFO("[Game] Shutting down");

    if (m_resizeHandlerId != std::numeric_limits<size_t>::max() && windowManager && windowManager->HasWindow())
    {
        windowManager->UnregisterInputHandler(m_resizeHandlerId);
    }
    m_resizeHandlerId = std::numeric_limits<size_t>::max();

    if (windowManager && windowManager->HasWindow())
    {
        m_sceneTarget.Shutdown();
    }
    m_core.Shutdown();
    LOG_INFO("[Game] Shutdown complete");
}

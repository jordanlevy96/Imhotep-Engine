/** @file VaporQubeTests.cpp VaporQube click test and deterministic scenario capture. */

#include "games/vaporqube/VaporQubeTests.h"
#include "controllers/Game.h"
#include "systems/ReactiveUI.h"
#include "systems/ScriptSystem.h"
#include "systems/TweenSystem.h"
#include "systems/HierarchySystem.h"
#include "systems/TiledBackgroundRenderer.h"
#include "util/FrameTiming.h"
#include "util/Logger.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <limits>
#include <set>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

namespace VaporQube
{

bool RunClickTest(Game &game)
{
    LOG_INFO("[ClickTest] Starting click event integration test");

    FrameTiming timing(FrameTimingMode::FIXED, game.conf.targetFPS);
    game.windowManager->SetVSync(false);

    // Phase 1: Run frames until interactive elements are populated
    int x, y, w, h;
    bool found = false;
    const int maxWarmupFrames = 60;

    for (int i = 0; i < maxWarmupFrames && !game.ShouldClose(); i++)
    {
        game.StepFrame(timing);

        // Check if START GAME button is available
        if (game.htmlRenderer->TryFindInteractiveElementBoundsByHandler("click", "onStartGame", x, y, w, h))
        {
            found = true;
            LOG_INFO("[ClickTest] Found 'onStartGame' button after {} frames: ({},{}) {}x{}", i + 1, x, y, w, h);
            break;
        }
    }

    if (!found)
    {
        LOG_ERROR("[ClickTest] FAIL: 'onStartGame' button not found after {} frames", maxWarmupFrames);
        return false;
    }

    // Phase 2: Validate bounding box is reasonable
    if (w <= 0 || h <= 0)
    {
        LOG_ERROR("[ClickTest] FAIL: Button has invalid dimensions: {}x{}", w, h);
        return false;
    }

    LOG_INFO("[ClickTest] PASS: Button bounds are valid ({}x{})", w, h);

    // Phase 3: Verify pre-state (game not started)
    ReactiveUI &reactiveUI = ReactiveUI::GetInstance();
    auto luaState = reactiveUI.GetLuaState();
    if (!luaState)
    {
        LOG_ERROR("[ClickTest] FAIL: LuaUIState is null");
        return false;
    }

    sol::object preValue = luaState->GetValue("data.gameStarted");
    if (preValue.valid() && preValue.is<bool>() && preValue.as<bool>() == true)
    {
        LOG_ERROR("[ClickTest] FAIL: data.gameStarted was already true before click");
        return false;
    }

    LOG_INFO("[ClickTest] PASS: data.gameStarted is false before click");

    // Phase 4: Simulate click at center of button
    // TryFindInteractiveElementBoundsByHandler returns framebuffer coords.
    // HandleClickEvent expects window coords and converts internally.
    // Reverse the framebuffer→window scale to get correct window coords.
    const glm::vec2 windowSize = game.windowManager->GetSize();
    const glm::vec2 framebuffer(game.windowManager->GetFramebufferSize());

    float centerFbX = x + w / 2.0f;
    float centerFbY = y + h / 2.0f;
    float windowX = centerFbX * windowSize.x / framebuffer.x;
    float windowY = centerFbY * windowSize.y / framebuffer.y;

    LOG_INFO("[ClickTest] Clicking at window ({:.0f},{:.0f}) → fb ({:.0f},{:.0f})", windowX, windowY, centerFbX, centerFbY);

    bool handled = game.htmlRenderer->HandleClickEvent(windowX, windowY, 0);
    if (!handled)
    {
        LOG_ERROR("[ClickTest] FAIL: HandleClickEvent returned false (click not consumed)");
        return false;
    }

    LOG_INFO("[ClickTest] PASS: Click was handled by an interactive element");

    // Phase 5: Run a few more frames to let state propagate
    for (int i = 0; i < 5 && !game.ShouldClose(); i++)
    {
        game.StepFrame(timing);
    }

    // Phase 6: Verify post-state (game started)
    sol::object postValue = luaState->GetValue("data.gameStarted");
    if (!postValue.valid() || !postValue.is<bool>() || postValue.as<bool>() != true)
    {
        LOG_ERROR("[ClickTest] FAIL: data.gameStarted is not true after click");
        return false;
    }

    LOG_INFO("[ClickTest] PASS: data.gameStarted is true after click");
    LOG_INFO("[ClickTest] All assertions passed");
    return true;
}

bool RunScenarioTest(Game &game, std::uint32_t seed, const std::string &captureDirectory,
                     const std::vector<int> &captureTicks, int captureVideoFrames)
{
    if (!game.IsTestMode() || !game.scriptManager || !game.windowManager || !game.windowManager->HasWindow())
    {
        LOG_ERROR("[ScenarioTest] Requires initialized Game test mode and a live window");
        std::cerr << "[ScenarioTest] FAIL: initialized test-mode window is required\n";
        return false;
    }

    sol::state &lua = game.scriptManager->GetLuaState();
    sol::table math = lua["math"];
    sol::protected_function randomSeed = math["randomseed"];
    sol::protected_function_result seedResult = randomSeed(static_cast<lua_Integer>(seed));
    if (!seedResult.valid())
    {
        LOG_ERROR("[ScenarioTest] Could not set Lua random seed {}", seed);
        std::cerr << "[ScenarioTest] FAIL: could not set the Lua random seed\n";
        return false;
    }

    sol::table sceneModules = lua["SceneModules"];
    sol::table gameModule = sceneModules["game"];
    sol::table grid = lua["GameGrid"];
    if (!gameModule.valid() || !grid.valid())
    {
        LOG_ERROR("[ScenarioTest] VaporQube game or grid script is not loaded");
        std::cerr << "[ScenarioTest] FAIL: VaporQube game/grid scripts are unavailable\n";
        return false;
    }

    struct TestInputOverrideGuard
    {
        WindowManager &window;
        explicit TestInputOverrideGuard(WindowManager &manager) : window(manager)
        {
            window.EnableTestInputOverrides(true);
        }
        ~TestInputOverrideGuard()
        {
            window.EnableTestInputOverrides(false);
        }
    } inputOverride(*game.windowManager);

    constexpr float simulationStepMs = 1000.0f / 60.0f;
    int tick = 0;
    std::string captureError;
    std::filesystem::path resolvedCaptureDirectory;
    std::set<int> requestedCaptureTicks;
    std::set<int> capturedTicks;
    int capturedVideoFrames = 0;
    std::size_t totalCaptureBytes = 0;
    int acknowledgedUIScore = -1;
    std::uint64_t acknowledgedUIRevision = 0;
    constexpr std::size_t maxCaptureCount = 4;
    constexpr std::size_t maxCaptureBytes = 16 * 1024 * 1024;
    constexpr std::size_t maxTotalCaptureBytes = 64 * 1024 * 1024;
    constexpr std::size_t maxVideoBytes = 128 * 1024 * 1024;
    auto fail = [&](const std::string &message)
    {
        const std::string detail = captureError.empty() ? message : "capture failed: " + captureError;
        LOG_ERROR("[ScenarioTest] FAIL seed={} tick={}: {}", seed, tick, detail);
        std::cerr << "[ScenarioTest] FAIL seed=" << seed << " tick=" << tick << ": " << detail << '\n';
        return false;
    };
    const bool captureRequested = !captureTicks.empty() || captureVideoFrames > 0;
    if ((!captureDirectory.empty()) != captureRequested || captureTicks.size() > maxCaptureCount ||
        captureVideoFrames < 0 || captureVideoFrames > 300 ||
        (!captureTicks.empty() && captureVideoFrames > 0))
    {
        return fail("capture requires an existing output directory and either up to four selected ticks or up to 300 video frames");
    }
    if (!captureDirectory.empty())
    {
        std::error_code error;
        resolvedCaptureDirectory = std::filesystem::canonical(captureDirectory, error);
        if (error || !std::filesystem::is_directory(resolvedCaptureDirectory))
        {
            return fail("capture output directory does not exist or cannot be resolved");
        }
        for (int captureTick : captureTicks)
        {
            if (captureTick < 1 || captureTick > 5 || !requestedCaptureTicks.insert(captureTick).second)
            {
                return fail("capture ticks must be unique values from 1 through 5");
            }
        }
    }

    auto synchronizeCaptureUIAtTick = [&](int captureTick)
    {
        if (requestedCaptureTicks.find(captureTick) == requestedCaptureTicks.end() &&
            !(captureVideoFrames > 0 && captureTick <= captureVideoFrames))
        {
            return true;
        }
        auto uiState = ReactiveUI::GetInstance().GetLuaState();
        if (!uiState)
        {
            captureError = "reactive UI state is unavailable";
            return false;
        }
        const int expectedScore = grid["score"].get<int>();
        const sol::object scoreValue = uiState->GetValue("data.score");
        const sol::object startedValue = uiState->GetValue("data.gameStarted");
        if (!scoreValue.valid() || !scoreValue.is<int>() || scoreValue.as<int>() != expectedScore ||
            !startedValue.valid() || !startedValue.is<bool>() || !startedValue.as<bool>())
        {
            captureError = "HUD state does not match the running game and current score";
            return false;
        }

        const std::string renderedHTML = ReactiveUI::GetInstance().GetRenderedHTML();
        const std::size_t scoreLabel = renderedHTML.find("SCORE</span>");
        const std::size_t scoreValueTag = scoreLabel == std::string::npos ? std::string::npos :
            renderedHTML.find("class=\"stat-value\">", scoreLabel);
        const std::size_t scoreValueTagEnd = scoreValueTag == std::string::npos ? std::string::npos :
            renderedHTML.find('>', scoreValueTag);
        const std::size_t scoreStart = scoreValueTagEnd == std::string::npos ? std::string::npos :
            scoreValueTagEnd + 1;
        const std::size_t scoreEnd = scoreStart == std::string::npos ? std::string::npos :
            renderedHTML.find("</span>", scoreStart);
        if (scoreEnd == std::string::npos)
        {
            captureError = "rendered HUD has no score value element";
            return false;
        }
        std::string renderedScore = renderedHTML.substr(scoreStart, scoreEnd - scoreStart);
        renderedScore.erase(std::remove_if(renderedScore.begin(), renderedScore.end(),
                                           [](unsigned char character) { return std::isspace(character); }),
                            renderedScore.end());
        if (renderedScore != std::to_string(expectedScore) ||
            renderedHTML.find("START GAME") != std::string::npos)
        {
            captureError = "rendered HUD HTML does not show the current score in the running-game view";
            return false;
        }

        acknowledgedUIRevision = game.htmlRenderer->LoadHTMLAndGetRevision(renderedHTML);
        if (!game.htmlRenderer->WaitForHTMLRevision(acknowledgedUIRevision, std::chrono::milliseconds(2000)))
        {
            captureError = "UI render thread did not acknowledge the requested frame within 2000 ms";
            return false;
        }
        acknowledgedUIScore = expectedScore;
        return true;
    };

    auto captureFramebufferAtTick = [&](int captureTick)
    {
        if (requestedCaptureTicks.find(captureTick) == requestedCaptureTicks.end())
        {
            return true;
        }
        const glm::ivec2 size = game.windowManager->GetFramebufferSize();
        const int width = size.x;
        const int height = size.y;
        if (width <= 0 || height <= 0 ||
            static_cast<std::size_t>(width) > std::numeric_limits<std::size_t>::max() /
                                                   static_cast<std::size_t>(height) / 3)
        {
            captureError = "framebuffer dimensions are invalid";
            return false;
        }
        const std::size_t pixelBytes = static_cast<std::size_t>(width) *
                                       static_cast<std::size_t>(height) * 3;
        constexpr std::size_t ppmHeaderAllowance = 64;
        if (pixelBytes > maxCaptureBytes - ppmHeaderAllowance ||
            pixelBytes + ppmHeaderAllowance > maxTotalCaptureBytes - totalCaptureBytes)
        {
            captureError = "requested captures exceed the 16 MiB per-image or 64 MiB total limit";
            return false;
        }

        const std::string filename = "scenario-seed-" + std::to_string(seed) +
                                     "-tick-" + std::to_string(captureTick) + ".ppm";
        const std::filesystem::path outputPath = resolvedCaptureDirectory / filename;
        std::error_code filesystemError;
        if (std::filesystem::exists(outputPath, filesystemError) || filesystemError)
        {
            captureError = "capture destination already exists or cannot be checked: " + outputPath.string();
            return false;
        }

        GLint previousReadBuffer = GL_BACK;
        GLint previousPackAlignment = 4;
        glGetIntegerv(GL_READ_BUFFER, &previousReadBuffer);
        glGetIntegerv(GL_PACK_ALIGNMENT, &previousPackAlignment);
        while (glGetError() != GL_NO_ERROR)
        {
        }
        std::vector<unsigned char> pixels(pixelBytes);
        glReadBuffer(GL_BACK);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
        const GLenum readError = glGetError();
        glPixelStorei(GL_PACK_ALIGNMENT, previousPackAlignment);
        glReadBuffer(static_cast<GLenum>(previousReadBuffer));
        if (readError != GL_NO_ERROR)
        {
            captureError = "OpenGL glReadPixels failed with error " + std::to_string(readError);
            return false;
        }

        std::size_t nonBlackPixels = 0;
        const unsigned char firstRed = pixels[0];
        const unsigned char firstGreen = pixels[1];
        const unsigned char firstBlue = pixels[2];
        bool hasColorVariation = false;
        for (std::size_t index = 0; index < pixelBytes; index += 3)
        {
            const unsigned char red = pixels[index];
            const unsigned char green = pixels[index + 1];
            const unsigned char blue = pixels[index + 2];
            if (red != 0 || green != 0 || blue != 0)
            {
                ++nonBlackPixels;
            }
            if (red != firstRed || green != firstGreen || blue != firstBlue)
            {
                hasColorVariation = true;
            }
        }
        if (nonBlackPixels < 100 || !hasColorVariation)
        {
            captureError = "captured framebuffer is blank or has no color variation";
            return false;
        }

        const std::string outputFilename = outputPath.string();
        std::FILE *output = std::fopen(outputFilename.c_str(), "wbx");
        if (!output)
        {
            captureError = "cannot create capture file without overwriting: " + outputPath.string();
            return false;
        }
        const std::string header = "P6\n" + std::to_string(width) + " " +
                                   std::to_string(height) + "\n255\n";
        bool writeSucceeded = std::fwrite(header.data(), 1, header.size(), output) == header.size();
        const std::size_t rowBytes = static_cast<std::size_t>(width) * 3;
        for (int row = height - 1; writeSucceeded && row >= 0; --row)
        {
            writeSucceeded = std::fwrite(pixels.data() + static_cast<std::size_t>(row) * rowBytes,
                                         1, rowBytes, output) == rowBytes;
        }
        if (std::fclose(output) != 0)
        {
            writeSucceeded = false;
        }
        if (!writeSucceeded)
        {
            std::filesystem::remove(outputPath, filesystemError);
            captureError = "failed while writing capture file: " + outputPath.string();
            return false;
        }

        totalCaptureBytes += pixelBytes + ppmHeaderAllowance;
        capturedTicks.insert(captureTick);
        std::cout << "[ScenarioCapture] path=" << outputPath.string() << " width=" << width
                  << " height=" << height << " format=PPM-P6 readback=GL_BACK-pre-swap nonBlackPixels="
                  << nonBlackPixels << " colorVariation=1 bytes=" << pixelBytes
                  << " uiScore=" << acknowledgedUIScore << " uiRevision=" << acknowledgedUIRevision << '\n';
        return true;
    };
    auto captureVideoFrameAtTick = [&](int captureTick)
    {
        if (captureVideoFrames == 0 || captureTick > captureVideoFrames)
        {
            return true;
        }

        const glm::ivec2 size = game.windowManager->GetFramebufferSize();
        const int width = size.x;
        const int height = size.y;
        if (width <= 0 || height <= 0 ||
            static_cast<std::size_t>(width) > std::numeric_limits<std::size_t>::max() /
                                                   static_cast<std::size_t>(height) / 3)
        {
            captureError = "video framebuffer dimensions are invalid";
            return false;
        }
        const std::size_t pixelBytes = static_cast<std::size_t>(width) *
                                       static_cast<std::size_t>(height) * 3;
        if (pixelBytes > maxCaptureBytes)
        {
            captureError = "video frames exceed the 16 MiB per-frame readback limit";
            return false;
        }

        GLint previousReadBuffer = GL_BACK;
        GLint previousPackAlignment = 4;
        glGetIntegerv(GL_READ_BUFFER, &previousReadBuffer);
        glGetIntegerv(GL_PACK_ALIGNMENT, &previousPackAlignment);
        while (glGetError() != GL_NO_ERROR)
        {
        }
        std::vector<unsigned char> pixels(pixelBytes);
        glReadBuffer(GL_BACK);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
        const GLenum readError = glGetError();
        glPixelStorei(GL_PACK_ALIGNMENT, previousPackAlignment);
        glReadBuffer(static_cast<GLenum>(previousReadBuffer));
        if (readError != GL_NO_ERROR)
        {
            captureError = "video glReadPixels failed with error " + std::to_string(readError);
            return false;
        }

        const int videoWidth = width / 2;
        const int videoHeight = height / 2;
        if (videoWidth <= 0 || videoHeight <= 0)
        {
            captureError = "video framebuffer is too small to downsample";
            return false;
        }
        std::vector<unsigned char> downsampled(static_cast<std::size_t>(videoWidth) *
                                               static_cast<std::size_t>(videoHeight) * 3);
        for (int y = 0; y < videoHeight; ++y)
        {
            for (int x = 0; x < videoWidth; ++x)
            {
                for (int channel = 0; channel < 3; ++channel)
                {
                    unsigned int sum = 0;
                    for (int row = 0; row < 2; ++row)
                    {
                        for (int column = 0; column < 2; ++column)
                        {
                            const int sourceX = x * 2 + column;
                            const int sourceY = height - 1 - (y * 2 + row);
                            const std::size_t sourceIndex =
                                (static_cast<std::size_t>(sourceY) * static_cast<std::size_t>(width) +
                                 static_cast<std::size_t>(sourceX)) * 3 + static_cast<std::size_t>(channel);
                            sum += pixels[sourceIndex];
                        }
                    }
                    const std::size_t destinationIndex =
                        (static_cast<std::size_t>(y) * static_cast<std::size_t>(videoWidth) +
                         static_cast<std::size_t>(x)) * 3 + static_cast<std::size_t>(channel);
                    downsampled[destinationIndex] = static_cast<unsigned char>(sum / 4);
                }
            }
        }
        std::vector<unsigned char> jpeg;
        auto appendJpeg = [](void *context, void *data, int size)
        {
            auto *output = static_cast<std::vector<unsigned char> *>(context);
            const auto *bytes = static_cast<const unsigned char *>(data);
            output->insert(output->end(), bytes, bytes + size);
        };
        if (!stbi_write_jpg_to_func(appendJpeg, &jpeg, videoWidth, videoHeight, 3,
                                    downsampled.data(), 85) || jpeg.empty())
        {
            captureError = "could not encode video frame as JPEG";
            return false;
        }
        if (jpeg.size() > maxVideoBytes - totalCaptureBytes)
        {
            captureError = "video capture exceeds the 128 MiB output limit";
            return false;
        }

        const std::string filename = "scenario-seed-" + std::to_string(seed) + "-frame-";
        const std::string frameNumber = std::to_string(captureTick);
        const std::filesystem::path outputPath = resolvedCaptureDirectory /
            (filename + std::string(4 - std::min<std::size_t>(4, frameNumber.size()), '0') +
             frameNumber + ".jpg");
        std::error_code filesystemError;
        if (std::filesystem::exists(outputPath, filesystemError) || filesystemError)
        {
            captureError = "video frame destination already exists or cannot be checked: " + outputPath.string();
            return false;
        }
        std::FILE *output = std::fopen(outputPath.string().c_str(), "wbx");
        if (!output)
        {
            captureError = "cannot create video frame without overwriting: " + outputPath.string();
            return false;
        }
        const bool writeSucceeded = std::fwrite(jpeg.data(), 1, jpeg.size(), output) == jpeg.size();
        if (std::fclose(output) != 0 || !writeSucceeded)
        {
            std::filesystem::remove(outputPath, filesystemError);
            captureError = "failed while writing video frame: " + outputPath.string();
            return false;
        }
        totalCaptureBytes += jpeg.size();
        ++capturedVideoFrames;
        return true;
    };
    auto refreshCaptureBackgroundStats = [&]()
    {
        const auto stats = TiledBackgroundRenderer::GetInstance().GetLastStats();
        if (stats.pendingUploads != 0 || stats.residentTiles < stats.selectedTiles)
        {
            captureError = "gameplay-camera background cache became incomplete before capture";
            return false;
        }
        auto uiState = ReactiveUI::GetInstance().GetLuaState();
        if (!uiState)
        {
            captureError = "reactive UI state is unavailable while refreshing background telemetry";
            return false;
        }
        uiState->SetValue("data.bg_tilesSelected", stats.selectedTiles);
        uiState->SetValue("data.bg_tilesCandidates", stats.visibleCandidates);
        uiState->SetValue("data.bg_cacheResident", stats.residentTiles);
        uiState->SetValue("data.bg_uploads", stats.uploadsThisFrame);
        uiState->SetValue("data.bg_pending", stats.pendingUploads);
        uiState->SetValue("data.bg_cacheHits", stats.cacheHits);
        uiState->SetValue("data.bg_cacheMisses", stats.cacheMisses);
        uiState->SetValue("data.bg_evictions", stats.evictions);
        const auto revision = game.htmlRenderer->LoadHTMLAndGetRevision(ReactiveUI::GetInstance().GetRenderedHTML());
        if (!game.htmlRenderer->WaitForHTMLRevision(revision, std::chrono::milliseconds(2000)))
        {
            captureError = "UI render thread did not acknowledge refreshed background statistics";
            return false;
        }
        game.Render();
        return true;
    };
    auto queueKey = [&](const std::string &key)
    {
        InputEvent event;
        event.type = InputTypes::Key;
        event.input = key;
        event.action = InputActions::Press;
        game.scriptManager->AddInputEventToQueue(event);
    };
    auto step = [&](bool advanceScenarioTick = true)
    {
        if (game.ShouldClose())
        {
            return false;
        }
        game.windowManager->PollEvents();
        if (game.ShouldClose())
        {
            return false;
        }

        game.scriptManager->ProcessInput();
        game.delta = game.gameDelta = simulationStepMs;
        ScriptSystem::Update(simulationStepMs);
        TweenSystem::Update(simulationStepMs);
        HierarchySystem::Update();
        if (advanceScenarioTick)
        {
            ++tick;
            if (!synchronizeCaptureUIAtTick(tick))
            {
                return false;
            }
        }
        game.Render();
        const bool captureThisTick = advanceScenarioTick &&
            (requestedCaptureTicks.find(tick) != requestedCaptureTicks.end() ||
             (captureVideoFrames > 0 && tick <= captureVideoFrames));
        if (captureThisTick && !refreshCaptureBackgroundStats())
        {
            return false;
        }
        if (advanceScenarioTick &&
            (!captureFramebufferAtTick(tick) || !captureVideoFrameAtTick(tick)))
        {
            return false;
        }
        game.EndFrame();
        return true;
    };
    auto activePiece = [&]() -> sol::table
    {
        sol::object active = grid["activeTetrimino"];
        return active.valid() && active.get_type() == sol::type::table ? active.as<sol::table>() : sol::table();
    };
    auto positionOf = [&](const sol::table &piece, glm::vec2 &position)
    {
        sol::protected_function getPosition = piece["getGridPosition"];
        if (!getPosition.valid())
        {
            return false;
        }
        sol::protected_function_result result = getPosition(piece);
        if (!result.valid())
        {
            return false;
        }
        position = result.get<glm::vec2>();
        return true;
    };
    auto waitBeforeVideoAction = [&]()
    {
        constexpr int pauseTicks = 45;
        for (int pauseTick = 0; pauseTick < pauseTicks; ++pauseTick)
        {
            if (!step())
            {
                return false;
            }
        }
        return true;
    };

    LOG_INFO("[ScenarioTest] Starting VaporQube start/move/rotate/drop scenario (seed={}, 5 fixed ticks)", seed);
    queueKey("ENTER");
    // ENTER establishes the gameplay camera in GameGrid.setupPlayfield(). For captures,
    // render that state once without consuming a scenario tick, then warm the cache for
    // the resulting camera before any frame is recorded.
    if (!step(!captureRequested))
    {
        return fail("window closed before game start");
    }
    if (!gameModule["isStarted"].get<bool>())
    {
        return fail("ENTER did not start the game");
    }

    sol::table piece = activePiece();
    glm::vec2 initialPosition(0.0f);
    if (!piece.valid() || !positionOf(piece, initialPosition))
    {
        return fail("starting the game did not create a readable active piece");
    }

    if (captureRequested)
    {
        bool backgroundReady = false;
        constexpr int maxBackgroundWarmupFrames = 30;
        for (int warmupFrame = 0; warmupFrame < maxBackgroundWarmupFrames; ++warmupFrame)
        {
            if (game.ShouldClose())
            {
                return fail("window closed while preparing the gameplay background for capture");
            }
            game.windowManager->PollEvents();
            if (game.ShouldClose())
            {
                return fail("window closed while preparing the gameplay background for capture");
            }

            game.delta = game.gameDelta = simulationStepMs;
            game.Render();
            game.EndFrame();

            const auto stats = TiledBackgroundRenderer::GetInstance().GetLastStats();
            if (stats.pendingUploads == 0 && stats.residentTiles >= stats.selectedTiles)
            {
                backgroundReady = true;
                break;
            }
        }
        if (!backgroundReady)
        {
            captureError = "gameplay-camera background tile cache did not finish uploading within 30 warm-up frames";
            return fail("cannot capture before the procedural background is ready");
        }
    }

    if (captureVideoFrames > 0 && !waitBeforeVideoAction())
    {
        return fail("window closed while waiting before held movement");
    }

    game.windowManager->SetTestKeyPressed("RIGHT", true);
    if (!step())
    {
        return fail("window closed during held movement");
    }
    game.windowManager->SetTestKeyPressed("RIGHT", false);
    if (!step())
    {
        return fail("window closed after held movement");
    }

    glm::vec2 movedPosition(0.0f);
    if (!positionOf(piece, movedPosition) || movedPosition.x != initialPosition.x + 1.0f)
    {
        return fail("held RIGHT polling did not move the active piece exactly one column");
    }

    if (captureVideoFrames > 0 && !waitBeforeVideoAction())
    {
        return fail("window closed while waiting before rotation");
    }

    const int initialRotation = piece["rotationState"].get<int>();
    queueKey("X");
    if (!step())
    {
        return fail("window closed during rotation");
    }
    const int rotatedState = piece["rotationState"].get<int>();
    if (rotatedState == initialRotation)
    {
        return fail("X did not advance the active piece rotation state");
    }

    if (captureVideoFrames > 0 && !waitBeforeVideoAction())
    {
        return fail("window closed while waiting before hard drop");
    }

    queueKey("SPACE");
    if (!step())
    {
        return fail("window closed during hard drop");
    }
    const int score = grid["score"].get<int>();
    if (!gameModule["isStarted"].get<bool>() || gameModule["isGameOver"].get<bool>() || score <= 0)
    {
        return fail("hard drop did not leave a running game with a positive score");
    }

    sol::table constants = sceneModules["constants"];
    sol::table board = grid["grid"];
    const int width = constants["GRID_WIDTH"].get<int>();
    const int height = constants["GRID_HEIGHT"].get<int>();
    const int emptyCell = constants["GRID_EMPTY_CELL"].get<int>();
    int occupiedCells = 0;
    for (int x = 0; x < width; ++x)
    {
        sol::table column = board.raw_get<sol::table>(x);
        for (int y = 0; y < height; ++y)
        {
            const sol::object cell = column.raw_get<sol::object>(y);
            if (cell.valid() && cell.as<int>() != emptyCell)
            {
                ++occupiedCells;
            }
        }
    }
    if (occupiedCells <= 0)
    {
        return fail("hard drop did not write locked cells to the board");
    }
    while (tick < captureVideoFrames)
    {
        if (!step())
        {
            return fail("window closed while capturing the video sequence");
        }
    }
    if (capturedTicks.size() != requestedCaptureTicks.size())
    {
        return fail("not all requested scenario ticks were captured");
    }
    if (capturedVideoFrames != captureVideoFrames)
    {
        return fail("not all requested video frames were captured");
    }

    LOG_INFO("[ScenarioTest] PASS seed={} ticks={} start=1 movedColumns=1 rotation={} score={} occupiedCells={}",
             seed, tick, rotatedState, score, occupiedCells);
    std::cout << "[ScenarioTest] PASS seed=" << seed << " ticks=" << tick
              << " movedColumns=1 rotation=" << rotatedState << " score=" << score
              << " occupiedCells=" << occupiedCells << " videoFrames=" << capturedVideoFrames << '\n';
    return true;
}

} // namespace VaporQube

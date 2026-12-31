/**
 * @file main.cpp (editor)
 * @brief Imhotep Editor entry point
 *
 * Program contract: --scene <file.yaml> opens that scene at the start, and --game <folder> the start scene of a game
 * that has its own folder. With both, the scene is one of that game. Accepts an optional --mcp-snapshot-socket path and an optional
 * --log-level name, initializes the Editor, runs its event loop, and shuts it down before returning.
 * With --render-capture <file.ppm> [--render-capture-select <object name>] [--render-capture-frames <n>]
 * it instead renders a fixed number of frames, saves the last one and exits (used by render tests). With
 * --render-capture-tab tables, the name is a data table's.
 * --simulate-pixel-ratio <1..4> lays the UI out as if the window were on a Retina/HiDPI display (for tests).
 */

#include "controllers/WindowManager.h"
#include "editor/Editor.h"
#include "util/CrashHandler.h"
#include "util/Logger.h"
#include "util/ResourceFolders.h"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>

int main(int argc, char *argv[])
{
    imhotep::CrashHandler::Install();

    // Flush and stop the logger on every return path, before static destructors run.
    struct LoggerShutdown
    {
        ~LoggerShutdown() { imhotep::Logger::GetInstance().Shutdown(); }
    } loggerShutdown;

    std::string snapshotIpcEndpoint;
    std::string scenePath;
    std::string gamePath;
    std::string renderCapturePath;
    std::string renderCaptureSelect;
    std::string renderCaptureTab;
    int renderCaptureFrames = 30;
    float pixelRatio = 0.0f;
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        if (arg == "--mcp-snapshot-socket" && i + 1 < argc)
        {
            snapshotIpcEndpoint = argv[++i];
        }
        else if (arg == "--scene" && i + 1 < argc)
        {
            scenePath = argv[++i];
        }
        else if (arg == "--game" && i + 1 < argc)
        {
            gamePath = argv[++i];
        }
        else if (arg == "--render-capture" && i + 1 < argc)
        {
            renderCapturePath = argv[++i];
        }
        else if (arg == "--render-capture-select" && i + 1 < argc)
        {
            renderCaptureSelect = argv[++i];
        }
        else if (arg == "--render-capture-tab" && i + 1 < argc)
        {
            renderCaptureTab = argv[++i];
        }
        else if (arg == "--render-capture-frames" && i + 1 < argc)
        {
            renderCaptureFrames = std::atoi(argv[++i]);
        }
        else if (arg == "--simulate-pixel-ratio" && i + 1 < argc &&
                 (pixelRatio = static_cast<float>(std::atof(argv[i + 1]))) >= 1.0f && pixelRatio <= 4.0f)
        {
            ++i;
        }
        else if (arg == "--log-level" && i + 1 < argc && imhotep::Logger::GetInstance().SetLogLevel(argv[i + 1]))
        {
            ++i;
        }
        else
        {
            std::cerr << "Usage: imhotep-editor [--game <folder>] [--scene <file.yaml>] [--mcp-snapshot-socket <absolute-private-socket-path>] "
                         "[--log-level <trace_l3|trace_l2|trace_l1|debug|info|warning|error|critical|off>] "
                         "[--render-capture <file.ppm> [--render-capture-select <object name>] [--render-capture-tab <light|effects|code|ui|tables>] "
                         "[--render-capture-frames <1..600>]] [--simulate-pixel-ratio <1..4>]\n";
            return 2;
        }
    }
    if ((renderCapturePath.empty() && (!renderCaptureSelect.empty() || !renderCaptureTab.empty() || renderCaptureFrames != 30)) ||
        renderCaptureFrames < 1 || renderCaptureFrames > 600)
    {
        std::cerr << "--render-capture-select, -tab and -frames (1..600) need --render-capture\n";
        return 2;
    }

    if (!gamePath.empty())
    {
        if (!ResourceFolders::IsGame(gamePath))
        {
            std::cerr << "No game in " << gamePath << ": it needs a " << ResourceFolders::GameConfig << '\n';
            return 2;
        }
        if (scenePath.empty())
        {
            scenePath = gamePath;
        }
        else if (!std::filesystem::exists(scenePath))
        {
            scenePath = ResourceFolders(gamePath, "../res/").Find(scenePath);
        }
    }

    // Initialize logger with separate file for editor (must be done before EngineCore initialization)
    imhotep::Logger::GetInstance().Initialize("../logs/imhotep-editor.log");

    WindowManager::GetInstance().SetSimulatedPixelRatio(pixelRatio);
    Editor &editor = Editor::GetInstance();

    if (!editor.Initialize(snapshotIpcEndpoint, scenePath))
    {
        std::cerr << "Editor initialization failed" << std::endl;
        return 1;
    }

    if (!renderCapturePath.empty())
    {
        const bool captured = editor.RunRenderCapture(renderCapturePath, renderCaptureSelect, renderCaptureTab,
                                                      renderCaptureFrames);
        editor.Shutdown();
        return captured ? 0 : 1;
    }

    editor.Run();
    editor.Shutdown();

    LOG_INFO("Editor exited cleanly");
    return 0;
}

/**
 * @file main.cpp (editor)
 * @brief Imhotep Editor entry point
 * @lines ~50
 *
 * Program contract: accepts an optional --mcp-snapshot-socket path and an optional
 * --log-level name, initializes the Editor, runs its event loop, and shuts it down before returning.
 */

#include "editor/Editor.h"
#include "util/CrashHandler.h"
#include "util/Logger.h"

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
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        if (arg == "--mcp-snapshot-socket" && i + 1 < argc)
        {
            snapshotIpcEndpoint = argv[++i];
        }
        else if (arg == "--log-level" && i + 1 < argc && imhotep::Logger::GetInstance().SetLogLevel(argv[i + 1]))
        {
            ++i;
        }
        else
        {
            std::cerr << "Usage: imhotep-editor [--mcp-snapshot-socket <absolute-private-socket-path>] "
                         "[--log-level <trace_l3|trace_l2|trace_l1|debug|info|warning|error|critical|off>]\n";
            return 2;
        }
    }

    // Initialize logger with separate file for editor (must be done before EngineCore initialization)
    imhotep::Logger::GetInstance().Initialize("../logs/imhotep-editor.log");

    Editor &editor = Editor::GetInstance();

    if (!editor.Initialize(snapshotIpcEndpoint))
    {
        std::cerr << "Editor initialization failed" << std::endl;
        return 1;
    }

    editor.Run();
    editor.Shutdown();

    LOG_INFO("Editor exited cleanly");
    return 0;
}

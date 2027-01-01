#include <controllers/Game.h>
#include <controllers/EditorHost.h>
#include <controllers/PlayRun.h>
#include "games/vaporqube/VaporQubeTests.h"
#include "util/CrashHandler.h"
#include "util/Logger.h"
#include "util/PathResolver.h"
#include "util/SourceText.h"
#include <algorithm>
#include <cstring>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace
{
    const char *kPlayUsage = "Usage: imhotep [--game <folder>] [--config <path>] [--scene <scene in the game or res/>] --play <ticks 1..216000>"
                             " [--play-seed <uint32>] [--play-log <file>]\n";

    /// Parse a whole decimal number in [min, max]; false on anything else.
    template <typename T>
    bool ParseNumber(const std::string &text, T min, T max, T &value)
    {
        const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
        return result.ec == std::errc{} && result.ptr == text.data() + text.size() && value >= min && value <= max;
    }

    /// Play run with only the report on stdout (or in logPath); engine startup chatter goes to stderr.
    int Play(const PlayRunOptions &options, const std::string &logPath)
    {
        std::ofstream file;
        if (!logPath.empty())
        {
            file.open(logPath);
            if (!file)
            {
                std::cerr << "Cannot write the play log: " << logPath << '\n';
                return 2;
            }
        }
        std::streambuf *stdoutBuffer = std::cout.rdbuf(std::cerr.rdbuf());
        std::ostream report(logPath.empty() ? stdoutBuffer : file.rdbuf());
        const bool passed = RunPlay(Game::GetInstance(), options, report);
        // Stop the logger while the report it writes to is still open.
        imhotep::Logger::GetInstance().Shutdown();
        std::cout.rdbuf(stdoutBuffer);
        return passed ? 0 : 1;
    }
}

int main(int argc, char* argv[])
{
    imhotep::CrashHandler::Install();

    EditorHost editor; // Before the logger's end, because errors go to it.

    // Flush and stop the logger on every return path, before static destructors run.
    struct LoggerShutdown
    {
        ~LoggerShutdown() { imhotep::Logger::GetInstance().Shutdown(); }
    } loggerShutdown;

    // Check for flags
    bool smokeTest = false;
    bool clickTest = false;
    bool scenarioTest = false;
    bool scenarioSeedProvided = false;
    std::uint32_t scenarioSeed = 1;
    std::string scenarioCaptureDirectory;
    std::vector<int> scenarioCaptureTicks;
    int scenarioVideoFrames = 0;
    std::string configPath;
    std::string scenePath;
    std::string gamePath;
    std::string captureFramePath;
    int captureFrames = 30;
    PlayRunOptions playOptions;
    std::string playLogPath;
    bool play = false;
    bool playOptionGiven = false;
    bool logLevelGiven = false;
    float glowStrength = -1.0f; // Below 0: the scene decides
    int viewMemory = -1; // Handles from the editor, for a game that plays in its view
    int viewSocket = -1;
    for (int i = 1; i < argc; i++)
    {
        if (std::strcmp(argv[i], "--smoke-test") == 0)
        {
            smokeTest = true;
        }
        else if (std::strcmp(argv[i], "--click-test") == 0)
        {
            clickTest = true;
        }
        else if (std::strcmp(argv[i], "--scenario-test") == 0)
        {
            scenarioTest = true;
        }
        else if (std::strcmp(argv[i], "--scenario-seed") == 0)
        {
            if (i + 1 >= argc)
            {
                std::cerr << "Usage: imhotep --scenario-test [--scenario-seed <uint32>] [--config <path>]\n";
                return 2;
            }
            const std::string value = argv[++i];
            std::uint32_t parsedSeed = 0;
            const auto result = std::from_chars(value.data(), value.data() + value.size(), parsedSeed);
            if (result.ec != std::errc{} || result.ptr != value.data() + value.size())
            {
                std::cerr << "Usage: imhotep --scenario-test [--scenario-seed <uint32>] [--config <path>]\n";
                return 2;
            }
            scenarioSeed = parsedSeed;
            scenarioSeedProvided = true;
        }
        else if (std::strcmp(argv[i], "--scenario-capture-dir") == 0)
        {
            if (i + 1 >= argc || scenarioCaptureDirectory.size() != 0)
            {
                std::cerr << "Usage: imhotep --scenario-test [--scenario-seed <uint32>] [--scenario-capture-dir <existing-dir> --scenario-capture-tick <1..5> ...] [--config <path>]\n";
                return 2;
            }
            scenarioCaptureDirectory = argv[++i];
        }
        else if (std::strcmp(argv[i], "--scenario-capture-tick") == 0)
        {
            if (i + 1 >= argc)
            {
                std::cerr << "Usage: imhotep --scenario-test [--scenario-seed <uint32>] [--scenario-capture-dir <existing-dir> --scenario-capture-tick <1..5> ...] [--config <path>]\n";
                return 2;
            }
            const std::string value = argv[++i];
            int parsedTick = 0;
            const auto result = std::from_chars(value.data(), value.data() + value.size(), parsedTick);
            if (result.ec != std::errc{} || result.ptr != value.data() + value.size() ||
                parsedTick < 1 || parsedTick > 5 || scenarioCaptureTicks.size() >= 4)
            {
                std::cerr << "Capture ticks must be unique values from 1 to 5 (maximum four captures).\n";
                return 2;
            }
            if (std::find(scenarioCaptureTicks.begin(), scenarioCaptureTicks.end(), parsedTick) !=
                scenarioCaptureTicks.end())
            {
                std::cerr << "Capture ticks must be unique values from 1 to 5 (maximum four captures).\n";
                return 2;
            }
            scenarioCaptureTicks.push_back(parsedTick);
        }
        else if (std::strcmp(argv[i], "--scenario-capture-video-frames") == 0)
        {
            if (i + 1 >= argc || scenarioVideoFrames != 0)
            {
                std::cerr << "Usage: imhotep --scenario-test --scenario-capture-dir <existing-dir> --scenario-capture-video-frames <1..300> [--config <path>]\n";
                return 2;
            }
            const std::string value = argv[++i];
            const auto result = std::from_chars(value.data(), value.data() + value.size(), scenarioVideoFrames);
            if (result.ec != std::errc{} || result.ptr != value.data() + value.size() ||
                scenarioVideoFrames < 1 || scenarioVideoFrames > 300)
            {
                std::cerr << "Video capture frame count must be between 1 and 300.\n";
                return 2;
            }
        }
        else if (std::strcmp(argv[i], "--log-level") == 0)
        {
            if (i + 1 >= argc || !imhotep::Logger::GetInstance().SetLogLevel(argv[i + 1]))
            {
                std::cerr << "Usage: imhotep --log-level <trace_l3|trace_l2|trace_l1|debug|info|warning|error|critical|off>\n";
                return 2;
            }
            logLevelGiven = true;
            ++i;
        }
        else if (std::strcmp(argv[i], "--config") == 0 && i + 1 < argc)
        {
            configPath = argv[++i];
        }
        else if (std::strcmp(argv[i], "--game") == 0 && i + 1 < argc)
        {
            gamePath = argv[++i];
        }
        else if (std::strcmp(argv[i], "--scene") == 0 && i + 1 < argc)
        {
            scenePath = argv[++i];
        }
        else if (std::strcmp(argv[i], "--glow") == 0)
        {
            // strtof, because Apple's standard library has no from_chars for floats on older macOS.
            char *end = nullptr;
            glowStrength = i + 1 < argc ? std::strtof(argv[++i], &end) : -1.0f;
            if (end == nullptr || end == argv[i] || *end != '\0' || !std::isfinite(glowStrength) || glowStrength < 0.0f)
            {
                std::cerr << "Usage: imhotep --glow <strength, 0 or more>\n";
                return 2;
            }
        }
        else if (std::strcmp(argv[i], "--capture-frame") == 0 && i + 1 < argc)
        {
            captureFramePath = argv[++i];
        }
        else if (std::strcmp(argv[i], "--capture-frames") == 0 && i + 1 < argc)
        {
            const std::string value = argv[++i];
            const auto result = std::from_chars(value.data(), value.data() + value.size(), captureFrames);
            if (result.ec != std::errc{} || result.ptr != value.data() + value.size() || captureFrames < 1 ||
                captureFrames > 600)
            {
                std::cerr << "Usage: imhotep [--scene <res-relative scene>] --capture-frame <file.png> [--capture-frames <1..600>]\n";
                return 2;
            }
        }
        else if (std::strcmp(argv[i], "--play") == 0)
        {
            // 216000 ticks are an hour of game time at 60 Hz.
            if (i + 1 >= argc || !ParseNumber(argv[++i], 1, 216000, playOptions.ticks))
            {
                std::cerr << kPlayUsage;
                return 2;
            }
            play = true;
        }
        else if (std::strcmp(argv[i], "--play-seed") == 0)
        {
            if (i + 1 >= argc || !ParseNumber<std::uint32_t>(argv[++i], 0, UINT32_MAX, playOptions.seed))
            {
                std::cerr << kPlayUsage;
                return 2;
            }
            playOptionGiven = true;
        }
        else if (std::strcmp(argv[i], "--play-log") == 0 && i + 1 < argc)
        {
            playLogPath = argv[++i];
            playOptionGiven = true;
        }
        // The editor's Play passes these two (PlaySession).
        else if (std::strcmp(argv[i], "--editor-view") == 0)
        {
            if (i + 2 >= argc || !ParseNumber(argv[i + 1], 3, 1024, viewMemory) || !ParseNumber(argv[i + 2], 3, 1024, viewSocket))
            {
                std::cerr << "--editor-view is for the editor, which passes two handles with it.\n";
                return 2;
            }
            i += 2;
        }
        else if (std::strcmp(argv[i], "--drafts") == 0 && i + 1 < argc)
        {
            try
            {
                SourceText::ReadDrafts(argv[++i]);
            }
            catch (const std::exception &error)
            {
                std::cerr << "Cannot read the unsaved files: " << error.what() << '\n';
                return 2;
            }
        }
    }

    const bool scenarioCaptureRequested = !scenarioCaptureDirectory.empty() || !scenarioCaptureTicks.empty() ||
                                          scenarioVideoFrames != 0;
    const bool hasTickCaptures = !scenarioCaptureTicks.empty();
    const bool hasVideoCapture = scenarioVideoFrames > 0;
    if ((scenarioSeedProvided && !scenarioTest) || (scenarioTest && (smokeTest || clickTest)) ||
        (scenarioCaptureRequested && (!scenarioTest || scenarioCaptureDirectory.empty() ||
                                      hasTickCaptures == hasVideoCapture)))
    {
        std::cerr << "Scenario testing is a separate test mode. Use --scenario-capture-tick <1..5> (up to four), or --scenario-capture-video-frames <1..300>, with --scenario-capture-dir <existing-dir>.\n";
        return 2;
    }

    const bool frameCapture = !captureFramePath.empty();
    if (frameCapture && (smokeTest || clickTest || scenarioTest))
    {
        std::cerr << "--capture-frame is its own mode; do not combine it with --smoke-test, --click-test or --scenario-test.\n";
        return 2;
    }

    if ((playOptionGiven && !play) || (play && (smokeTest || clickTest || scenarioTest || frameCapture || logLevelGiven)))
    {
        // A log level above error would hide the errors that decide a play run's result.
        std::cerr << "--play is its own mode; do not combine it with --log-level or the test and capture modes.\n" << kPlayUsage;
        return 2;
    }

    if (!gamePath.empty())
    {
        if (!ResourceFolders::IsGame(gamePath))
        {
            std::cerr << "No game in " << gamePath << ": it needs a " << ResourceFolders::GameConfig << '\n';
            return 2;
        }
        const std::string folder = std::filesystem::canonical(gamePath).generic_string();
        Game::GetInstance().conf.GamePath = folder;
        if (configPath.empty())
        {
            configPath = ResourceFolders(folder).Find(ResourceFolders::GameConfig);
        }
    }

    // Resolve config path if not explicitly specified
    if (configPath.empty())
    {
        // IMHOTEP_GAME_CONFIG is set by CMake; fallback uses PathResolver for both modes
        const char *gameConfig = "games/vaporqube/conf/settings.yaml";
#ifdef IMHOTEP_GAME_CONFIG
        gameConfig = IMHOTEP_GAME_CONFIG;
#endif
        configPath = PathResolver::GetResourcePath() + gameConfig;
    }

    if (play)
    {
        // Lua's print() logs at debug. This also overrides IMHOTEP_LOG_LEVEL.
        imhotep::Logger::GetInstance().SetLogLevel("debug");
        playOptions.configPath = configPath;
        playOptions.scenePath = scenePath;
        return Play(playOptions, playLogPath);
    }

    Game &game = Game::GetInstance();

    if (smokeTest || clickTest || scenarioTest || frameCapture)
    {
        game.SetTestMode(true);
    }
    if (!scenePath.empty())
    {
        game.SetSceneOverride(scenePath);
    }
    if (glowStrength >= 0.0f)
    {
        game.SetGlowStrength(glowStrength);
    }
    if (scenarioTest)
    {
        // Seed before the scene loads so its setup (e.g. background props) repeats exactly.
        game.SetRandomSeed(scenarioSeed);
    }

    const bool inEditor = viewMemory >= 0;
    if (inEditor)
    {
        std::string error;
        if (!editor.Join(viewMemory, viewSocket, error))
        {
            std::cerr << error << '\n';
            return 1;
        }
        WindowManager::GetInstance().SetHost(&editor);
        imhotep::Logger::GetInstance().AddSink(editor.MakeErrorSink());
        game.SetFrameControl([&editor]() { return editor.NextFrame(); });
        game.SetTestMode(true); // Whoever presses Play doesn't want to look at the splash screen.
    }

    if (!game.Initialize(configPath))
    {
        return 1;
    }

    if (frameCapture)
    {
        const bool captured = game.CaptureFrame(captureFramePath, captureFrames);
        game.Shutdown();
        return captured ? 0 : 1;
    }
    if (scenarioTest)
    {
        const bool passed = VaporQube::RunScenarioTest(game, scenarioSeed, scenarioCaptureDirectory,
                                                     scenarioCaptureTicks, scenarioVideoFrames);
        game.Shutdown();
        return passed ? 0 : 1;
    }
    else if (clickTest)
    {
        bool passed = VaporQube::RunClickTest(game);
        game.Shutdown();
        return passed ? 0 : 1;
    }
    else if (smokeTest)
    {
        game.RunFrames(10);
    }
    else
    {
        if (inEditor)
        {
            // Again, because the first time came before the game listened.
            WindowManager::GetInstance().SendResize(WindowManager::GetInstance().GetFramebufferSize());
        }
        game.Run();
    }

    game.Shutdown();
    return 0;
}

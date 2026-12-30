/** @file EditorPlayTests.cpp Play process lifecycle tests. */
#include "editor/PlaySession.h"
#include "editor/SceneSession.h"
#include "support/TestFiles.h"

#include <doctest/doctest.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <thread>
#if defined(__APPLE__) || defined(__linux__)
#include <signal.h>
#endif

namespace fs = std::filesystem;

namespace
{
    /// This executable, which also plays the part of the game (see RunFakeRuntime).
    std::string g_binary;

    /// Stand-in for the game: exercises real spawn, arguments, environment and working directory.
    int RunFakeRuntime(const char *configPath, const char *game = nullptr)
    {
        const auto config = YAML::LoadFile(configPath);
        if (std::getenv("USER_SETTINGS_PATH")) return 91;
        const auto scenePath = fs::path(game ? game : "../res") / config["game"]["scenePath"].as<std::string>();
        if (!fs::exists(scenePath)) return 92;
        if (config["game"]["custom"].as<std::string>() != "preserved") return 93;
        const auto scene = YAML::LoadFile(scenePath.string());
        if (scene["scene"]["objects"].size() != 5 || scene["scripts"].size() != 5) return 94;
        if (scene["scripts"][0].as<std::string>() != "games/vaporqube/scripts/GameConstants.lua" ||
            scene["scripts"][4].as<std::string>() != "games/vaporqube/scripts/GameInput.lua") return 95;
        if (scene["scene"]["objects"][1]["components"][0]["script"].as<std::string>() !=
            "games/vaporqube/scripts/GameGrid.lua") return 96;
        if (scene["scene"]["objects"][4]["components"][0]["models"].as<std::string>() !=
            "pyramid.obj,octahedron.obj,tetrahedron.obj,cube.obj") return 97;
        std::cout << "Fake runtime configuration accepted" << std::endl;
        if (config["game"]["templateName"].as<std::string>() == "Wait")
        {
#if defined(__APPLE__) || defined(__linux__)
            signal(SIGTERM, SIG_IGN); // Exercise bounded Stop escalation.
#endif
            for (;;) std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        return 7; // A startup failure must reach the Editor, with captured output.
    }

    /// A small project folder with a game config and an authored copy of the VaporQube scene.
    struct PlayFixture
    {
        TemporaryDirectory directory{"imhotep-play-test"};
        const fs::path &root = directory.Path();
        const std::string resources = (root / "res").string();
        const std::string build = (root / "build").string();
        const fs::path configPath = root / "res/game.yaml";
        const std::string scene = (root / "res/scene.yaml").string();
        const fs::path referenceScene = fs::path(IMHOTEP_SOURCE_DIR) / "res/games/vaporqube/scenes/Scene.yaml";
        const std::string referenceBytes = ReadFile(referenceScene);
        SceneSession authoredSession;
        std::string authored;
        PlaySession session;

        PlayFixture()
        {
            fs::create_directory(resources);
            fs::create_directory(build);
            for (const auto *file : {"hud.html", "hud.css", "hud.lua"})
            {
                WriteFile(root / "res" / file, "");
            }
            WriteFile(configPath, Config("Test"));
            REQUIRE_MESSAGE(authoredSession.Open(referenceScene.string()), "reference scene open failed");
            const auto light = YAML::Load(referenceBytes)["scene"]["objects"][0]["transform"]["pos"];
            REQUIRE_MESSAGE(authoredSession.SetPosition("light", 1.25, light["y"].as<double>(), light["z"].as<double>()),
                            "authored position edit failed");
            REQUIRE_MESSAGE(authoredSession.Save(scene), "authored Save As failed");
            authored = ReadFile(scene);
        }

        /// The fake runtime exits at once for "Test" and runs until stopped for "Wait".
        static std::string Config(const std::string &templateName)
        {
            return "game: {htmlPath: hud.html, cssPath: hud.css, luaStatePath: hud.lua, templateName: " + templateName +
                   ", custom: preserved}\nwindow: {windowWidth: 800}\n";
        }

        bool Start(PlaySession &play) { return play.Start(scene, false, g_binary, build); }
    };
}

int main(int argc, char **argv)
{
    if (argc == 3 && std::string(argv[1]) == "--config")
    {
        return RunFakeRuntime(argv[2]);
    }
    if (argc == 5 && std::string(argv[1]) == "--config" && std::string(argv[3]) == "--game")
    {
        return RunFakeRuntime(argv[2], argv[4]);
    }
    g_binary = fs::absolute(argv[0]).string();
    return doctest::Context(argc, argv).run();
}

TEST_CASE_FIXTURE(PlayFixture, "Save As changes only the edited field")
{
    auto expectedScene = YAML::Clone(YAML::Load(referenceBytes));
    expectedScene["scene"]["objects"][0]["transform"]["pos"]["x"] = 1.25;
    CHECK_MESSAGE(YAML::Dump(expectedScene) == YAML::Dump(YAML::Load(authored)),
                  "Save As changed VaporQube authored content");
    REQUIRE_MESSAGE(authoredSession.Open(scene), "authored scene reopen failed");
    CHECK_MESSAGE(!authoredSession.IsDirty(), "reopened authored scene is not clean or complete");
    CHECK_MESSAGE(authoredSession.Snapshot()["scene"]["objects"].size() == 5,
                  "reopened authored scene is not clean or complete");
}

TEST_CASE_FIXTURE(PlayFixture, "Play refuses to start without a config, a saved scene and a runtime")
{
    CHECK_MESSAGE(!Start(session), "Play accepted no configuration");
    REQUIRE_MESSAGE(session.SelectConfig(resources, "game.yaml"), "valid config rejected");
    CHECK_MESSAGE(!session.SelectConfig(resources, "../build/missing.yaml"), "outside config accepted");
    CHECK_MESSAGE(session.GetConfigPath() == "game.yaml", "failed selection lost config");
    CHECK_MESSAGE(!session.Start(scene, true, g_binary, build), "dirty scene played");
    CHECK_MESSAGE(!session.Start(scene, false, "/missing/runtime", build), "missing runtime accepted");
}

#if defined(__APPLE__) || defined(__linux__)
TEST_CASE_FIXTURE(PlayFixture, "Play runs the game on the authored scene and reports its exit")
{
    REQUIRE_MESSAGE(session.SelectConfig(resources, "game.yaml"), "valid config rejected");
    setenv("USER_SETTINGS_PATH", "/must-not-reach-child", 1);
    REQUIRE_MESSAGE(Start(session), "spawn failed");
    CHECK_MESSAGE(!Start(session), "second child started");
    for (int i = 0; i < 200 && session.IsRunning(); ++i)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        session.Poll();
    }
    CHECK_MESSAGE(!session.IsRunning(), "exit code not reported");
    CHECK_MESSAGE(session.GetStatus() == doctest::Contains("code 7"), "exit code not reported");
    CHECK_MESSAGE(ReadFile(session.GetLogPath()) == doctest::Contains("configuration accepted"),
                  "child output not captured");
    auto generated = YAML::LoadFile((fs::path(session.GetLogPath()).parent_path() / "settings.yaml").string());
    CHECK_MESSAGE(generated["game"]["scenePath"].as<std::string>() == "scene.yaml",
                  "Play config did not target the authored copy");
    CHECK_MESSAGE(ReadFile(scene) == authored, "normal Play exit changed authored scene");
    CHECK_MESSAGE(std::getenv("USER_SETTINGS_PATH") != nullptr, "parent environment changed");
}

TEST_CASE_FIXTURE(PlayFixture, "Play runs a game from its own folder, with the rest from res/")
{
    const fs::path game = root / "game";
    fs::create_directories(game / "conf");
    fs::create_directories(game / "scenes");
    WriteFile(game / "conf/settings.yaml", Config("Test")); // Its HUD files are in res/.
    fs::rename(scene, game / "scenes/Main.yaml");
    const ResourceFolders folders(game.string(), resources);
    REQUIRE_MESSAGE(session.SelectConfig(folders, ResourceFolders::GameConfig), session.GetStatus());
    CHECK(session.IsSelected(folders, ResourceFolders::GameConfig));
    CHECK_MESSAGE(!session.IsSelected(resources, ResourceFolders::GameConfig), "another game's config counts as selected");
    CHECK_MESSAGE(!session.Start(referenceScene.string(), false, g_binary, build), "a scene from elsewhere played");
    CHECK(session.GetStatus() == doctest::Contains("Save the scene in its game's folder"));
    REQUIRE_MESSAGE(session.Start((game / "scenes/Main.yaml").string(), false, g_binary, build), session.GetStatus());
    for (int i = 0; i < 200 && session.IsRunning(); ++i)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        session.Poll();
    }
    CHECK_MESSAGE(session.GetStatus() == doctest::Contains("code 7"), session.GetStatus());
    CHECK_MESSAGE(fs::path(session.GetLogPath()).parent_path().parent_path() == fs::canonical(build), "Play wrote into the game's folder");
}

TEST_CASE_FIXTURE(PlayFixture, "Stop ends a running game and leaves the source files alone")
{
    WriteFile(configPath, Config("Wait"));
    REQUIRE_MESSAGE(session.SelectConfig(resources, "game.yaml"), "valid config rejected");
    REQUIRE_MESSAGE(Start(session), "restart failed");
    for (int i = 0; i < 200 && ReadFile(session.GetLogPath()).empty(); ++i)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    CHECK_MESSAGE(!session.SelectConfig(resources, "game.yaml"), "running config switched");
    session.Stop();
    CHECK_MESSAGE(!session.IsRunning(), "Stop retained child");
    session.Stop(); // Idempotent, no stale PID signal.
    CHECK_MESSAGE(ReadFile(scene) == authored, "Stop changed authored scene");
    CHECK_MESSAGE(ReadFile(configPath) == doctest::Contains("templateName: Wait"), "Play overwrote selected config");
    {
        PlaySession scoped;
        REQUIRE_MESSAGE(scoped.SelectConfig(resources, "game.yaml"), "scoped selection failed");
        REQUIRE_MESSAGE(Start(scoped), "scoped launch failed");
    } // Destruction must stop and reap its owned child.
    CHECK_MESSAGE(ReadFile(scene) == authored, "Play changed source documents");
    CHECK_MESSAGE(ReadFile(configPath) == Config("Wait"), "Play changed source documents");
    CHECK_MESSAGE(ReadFile(referenceScene) == referenceBytes, "Play changed the supplied reference scene");
}

TEST_CASE_FIXTURE(PlayFixture, "Play refuses a config whose HUD file is gone")
{
    REQUIRE_MESSAGE(session.SelectConfig(resources, "game.yaml"), "valid config rejected");
    fs::remove(root / "res/hud.lua");
    CHECK_MESSAGE(!Start(session), "deleted HUD reference accepted");
}
#endif

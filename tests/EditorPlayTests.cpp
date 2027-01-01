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
    int RunFakeRuntime(const char *configPath, const char *game, const char *drafts)
    {
        if (drafts)
        {
            // Says what it got, for the test to read.
            for (const auto &draft : YAML::LoadFile(drafts))
            {
                std::cout << "draft " << draft.first.as<std::string>() << ": " << draft.second.as<std::string>() << std::endl;
            }
            std::cout << "scene " << YAML::LoadFile(configPath)["game"]["scenePath"].as<std::string>() << std::endl;
            return 0;
        }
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

        PlayRequest Request() const
        {
            PlayRequest request;
            request.scenePath = scene;
            request.executable = g_binary;
            request.workingDirectory = build;
            return request;
        }
        bool Start(PlaySession &play) { return play.Start(Request()); }

        /// Waits until the game has ended by itself.
        void Finish()
        {
            for (int i = 0; i < 200 && session.IsRunning(); ++i)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                session.Poll();
            }
        }
    };
}

int main(int argc, char **argv)
{
    if (argc > 1 && std::string(argv[1]) == "--config")
    {
        const char *game = nullptr;
        const char *drafts = nullptr;
        for (int i = 3; i + 1 < argc; i += 2)
        {
            (std::string(argv[i]) == "--game" ? game : drafts) = argv[i + 1];
        }
        return RunFakeRuntime(argv[2], game, drafts);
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

TEST_CASE_FIXTURE(PlayFixture, "Play refuses to start without a config, a scene and a runtime")
{
    CHECK_MESSAGE(!Start(session), "Play accepted no configuration");
    REQUIRE_MESSAGE(session.SelectConfig(resources, "game.yaml"), "valid config rejected");
    CHECK_MESSAGE(!session.SelectConfig(resources, "../build/missing.yaml"), "outside config accepted");
    CHECK_MESSAGE(session.GetConfigPath() == "game.yaml", "failed selection lost config");
    PlayRequest request = Request();
    request.scenePath = (root / "res/none.yaml").string();
    CHECK_MESSAGE(!session.Start(request), "missing scene played");
    request = Request();
    request.executable = "/missing/runtime";
    CHECK_MESSAGE(!session.Start(request), "missing runtime accepted");
}

#if defined(__APPLE__) || defined(__linux__)
TEST_CASE_FIXTURE(PlayFixture, "Play runs the game on the authored scene and reports its exit")
{
    REQUIRE_MESSAGE(session.SelectConfig(resources, "game.yaml"), "valid config rejected");
    setenv("USER_SETTINGS_PATH", "/must-not-reach-child", 1);
    REQUIRE_MESSAGE(Start(session), "spawn failed");
    CHECK_MESSAGE(!Start(session), "second child started");
    Finish();
    CHECK_MESSAGE(!session.IsRunning(), "exit code not reported");
    CHECK_MESSAGE(session.GetStatus() == doctest::Contains("code 7"), "exit code not reported");
    CHECK(session.HasFailed());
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
    PlayRequest request = Request();
    request.scenePath = (game / "scenes/Main.yaml").string();
    REQUIRE_MESSAGE(session.Start(request), session.GetStatus());
    Finish();
    CHECK_MESSAGE(session.GetStatus() == doctest::Contains("code 7"), session.GetStatus());
    CHECK_MESSAGE(fs::path(session.GetLogPath()).parent_path().parent_path() == fs::canonical(build), "Play wrote into the game's folder");
}

TEST_CASE_FIXTURE(PlayFixture, "What isn't saved goes to the game beside the files")
{
    REQUIRE(session.SelectConfig(resources, "game.yaml"));
    PlayRequest request = Request();
    request.sceneText = "name: \"Quotes: 'and' \\\\ #\"\n";
    request.drafts["/somewhere/page.html"] = "<p>\n\ttwo lines</p>  \n";
    REQUIRE_MESSAGE(session.Start(request), session.GetStatus());
    Finish();
    CHECK_FALSE(session.HasFailed());
    std::string output = ReadFile(session.GetLogPath());
    CHECK(output == doctest::Contains("scene scene.yaml\n"));
    CHECK(output == doctest::Contains("draft " + (root / "res").string() + "/scene.yaml: " + *request.sceneText));
    CHECK(output == doctest::Contains("draft /somewhere/page.html: " + request.drafts.begin()->second));
    CHECK_MESSAGE(ReadFile(scene) == authored, "Play wrote into the scene");

    // A scene that is outside of the resources, or has no file, gets a name there without a file.
    const fs::path first = fs::path(session.GetLogPath()).parent_path();
    request = Request();
    request.scenePath = referenceScene.string();
    REQUIRE_MESSAGE(session.Start(request), session.GetStatus());
    Finish();
    output = ReadFile(session.GetLogPath());
    CHECK(output == doctest::Contains("scene scenes/not-saved-yet.yaml"));
    CHECK(output == doctest::Contains("/scenes/not-saved-yet.yaml: " + referenceBytes));
    CHECK_FALSE(fs::exists(root / "res/scenes"));
    CHECK_MESSAGE(!fs::exists(first), "the folder of the game before stays");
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
    CHECK_FALSE(session.HasFailed());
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

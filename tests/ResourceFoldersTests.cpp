/** @file ResourceFoldersTests.cpp Where a game's files are looked up. */
#include "support/TestFiles.h"
#include "util/ResourceFolders.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace
{
    /// An engine's res/ and a game's folder next to it, with one shader in both.
    struct TwoFolders
    {
        TemporaryDirectory directory{"imhotep-folders-test"};
        const fs::path root = fs::canonical(directory.Path());
        const std::string engine = (root / "engine/res").generic_string() + "/";
        const std::string game = (root / "game").generic_string();
        const ResourceFolders resources{game, engine};

        TwoFolders()
        {
            for (const char *file : {"engine/res/shaders/Both.shader", "engine/res/shaders/Engine.shader", "engine/res/scenes/Test.yaml",
                                     "game/shaders/Both.shader", "game/shaders/Game.shader", "game/scenes/Main.yaml",
                                     "game/conf/settings.yaml", "secret.shader"})
            {
                fs::create_directories((root / file).parent_path());
                WriteFile(root / file, "");
            }
        }
    };
}

TEST_CASE_FIXTURE(TwoFolders, "A game's file goes before the engine's, and the engine has the rest")
{
    CHECK(resources.Find("shaders/Both.shader") == game + "/shaders/Both.shader");
    CHECK(resources.Find("shaders/Engine.shader") == engine + "shaders/Engine.shader");
    CHECK_MESSAGE(resources.Find("shaders/None.shader") == game + "/shaders/None.shader", "an error should name the game's folder");
    CHECK(resources.List("shaders", ".shader") == std::vector<std::string>{"Both", "Engine", "Game"});

    const ResourceFolders alone(engine);
    CHECK(alone.Find("shaders/Both.shader") == engine + "shaders/Both.shader");
    CHECK(alone.Find("shaders/None.shader") == engine + "shaders/None.shader");
    CHECK(alone.List("shaders", ".shader") == std::vector<std::string>{"Both", "Engine"});
    CHECK(alone.List("models", ".obj").empty());
}

TEST_CASE_FIXTURE(TwoFolders, "Only files of the right type inside the folder count")
{
    CHECK(resources.Has("shaders", "Game.shader", ".shader"));
    CHECK(resources.Has("shaders", "Engine.shader", ".shader"));
    CHECK(resources.Has("", "shaders/Engine.shader", ".shader"));
    CHECK_FALSE(resources.Has("shaders", "None.shader", ".shader"));
    CHECK_FALSE(resources.Has("shaders", "Game.shader", ".obj"));
    CHECK_FALSE(resources.Has("shaders", "../../secret.shader", ".shader"));
    CHECK_FALSE(resources.Has("shaders", (root / "secret.shader").string(), ".shader"));
    CHECK_FALSE(resources.Has("shaders", "", ".shader"));
}

TEST_CASE_FIXTURE(TwoFolders, "A path knows its game by the folder with conf/settings.yaml")
{
    CHECK(ResourceFolders::IsGame(game));
    CHECK_FALSE(ResourceFolders::IsGame(engine));
    CHECK(ResourceFolders::GameAround(game + "/scenes/Main.yaml", engine) == game);
    CHECK(ResourceFolders::GameAround(game + "/scenes/NotYet.yaml", engine) == game);
    CHECK(ResourceFolders::GameAround(game, engine) == game);
    CHECK(ResourceFolders::GameAround(game + "/", engine) == game);
    CHECK(ResourceFolders::GameAround(engine + "scenes/Test.yaml", engine).empty());
    CHECK(ResourceFolders::GameAround((root / "secret.shader").string(), engine).empty());
    CHECK(ResourceFolders::GameAround("", engine).empty());

    // A game that keeps the engine in a folder of its own, and one in the engine's res/ as VaporQube is.
    CHECK(ResourceFolders::GameAround(engine + "scenes/Test.yaml", engine).empty());
    fs::create_directories(root / "conf");
    WriteFile(root / "conf/settings.yaml", "");
    CHECK(ResourceFolders::GameAround(engine + "scenes/Test.yaml", engine).empty());
    fs::create_directories(engine + "games/inside/conf");
    WriteFile(engine + "games/inside/conf/settings.yaml", "");
    CHECK(ResourceFolders::GameAround(engine + "games/inside/conf/settings.yaml", engine).empty());
}

TEST_CASE_FIXTURE(TwoFolders, "A file's name finds that same file again")
{
    CHECK(resources.NameOf(game + "/scenes/Main.yaml") == "scenes/Main.yaml");
    CHECK(resources.NameOf(engine + "scenes/Test.yaml") == "scenes/Test.yaml");
    CHECK_MESSAGE(resources.NameOf(engine + "shaders/Both.shader").empty(), "this name would find the game's file");
    CHECK(resources.NameOf((root / "secret.shader").string()).empty());
    CHECK(resources.NameOf(game + "/scenes").empty());
    CHECK(resources.NameOf(game + "/scenes/None.yaml").empty());
}

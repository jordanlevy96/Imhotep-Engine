/** @file EditorRuntimeContractTests.cpp Runtime scene-loading contract tests. */
#include "controllers/Game.h"
#include "controllers/ScriptManager.h"
#include "editor/PlaySession.h"
#include "editor/SceneDocument.h"
#include "support/GlmToString.h"
#include "support/LoggedTestMain.h"
#include "support/RegistryFixture.h"
#include "support/TestFiles.h"
#include "systems/SceneLoader.h"
#include "util/ConfigLoader.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

namespace fs = std::filesystem;

namespace
{
    void BindEngineFunctions()
    {
        auto &lua = ScriptManager::GetInstance().GetLuaState();
        lua.open_libraries(sol::lib::base, sol::lib::math, sol::lib::table, sol::lib::string);
        // Native value constructors used at module load time; no window/graphics/Python initialization.
        lua.new_usertype<glm::vec2>("Vec2", sol::constructors<glm::vec2(float, float)>(), "x", &glm::vec2::x,
                                     "y", &glm::vec2::y);
        lua.new_usertype<glm::vec3>("Vec3", sol::constructors<glm::vec3(float, float, float)>(),
                                     "x", &glm::vec3::x, "y", &glm::vec3::y, "z", &glm::vec3::z);
        lua.set_function("vec2", [](float x, float y) { return glm::vec2(x, y); });
        lua.set_function("vec3", [](float x, float y, float z) { return glm::vec3(x, y, z); });
        for (const auto *name : {"log_info", "log_debug", "log_trace", "log_warn", "log_error"})
        {
            lua.set_function(name, [](sol::variadic_args) {});
        }
    }

    /// The real VaporQube scene, and a private resource folder for scenes that must fail.
    struct RuntimeContractFixture : RegistryFixture
    {
        TemporaryDirectory directory{"imhotep-runtime-contract"};
        const fs::path &root = directory.Path();
        const fs::path resources = fs::path(IMHOTEP_SOURCE_DIR) / "res";
        const fs::path referencePath = resources / "games/vaporqube/scenes/Scene.yaml";
        const std::string referenceBytes = ReadFile(referencePath);
        const YAML::Node reference = YAML::Load(referenceBytes);

        RuntimeContractFixture()
        {
            fs::create_directories(root / "res/scenes");
            fs::create_directory(root / "build");
            Game::GetInstance().conf.ResourcePath = (root / "res").string() + "/";
        }

        void CopyResource(const std::string &path) const
        {
            fs::create_directories((root / "res" / path).parent_path());
            fs::copy_file(resources / path, root / "res" / path, fs::copy_options::overwrite_existing);
        }

        void CopySceneScripts() const
        {
            for (const auto &script : reference["scripts"])
            {
                CopyResource(script.as<std::string>());
            }
        }
    };
}

int main(int argc, char **argv)
{
    BindEngineFunctions();
    return RunLoggedTests(argc, argv, "logs/editor-runtime-contract.log");
}

TEST_CASE_FIXTURE(RuntimeContractFixture, "The real VaporQube modules load and initialize")
{
    Game::GetInstance().conf.ResourcePath = resources.string() + "/";
    auto &lua = ScriptManager::GetInstance().GetLuaState();
    SceneLoader loader;
    REQUIRE_MESSAGE(loader.LoadScripts("games/vaporqube/scenes/Scene.yaml"), "real VaporQube module startup failed");
    CHECK_MESSAGE(loader.IsLoaded(), "wrong shared module count");
    CHECK_MESSAGE(loader.GetModules().size() == 5, "wrong shared module count");
    for (const auto *role : {"constants", "data", "entity", "game", "input"})
        CHECK_MESSAGE(lua["SceneModules"][role].get<sol::object>().is<sol::table>(), "missing initialized module role");
    for (const auto &module : loader.GetModules())
    {
        if (module.roleString == "entity" || module.roleString == "input")
        {
            INFO("module role: ", module.roleString);
            CHECK_MESSAGE(module.isInitialized, "shared module init failed");
            CHECK_MESSAGE(module.initOrder >= 0, "shared module init failed");
        }
    }
    CHECK_MESSAGE(loader.GetContext()->HasCapability("ui"), "capabilities lost");
    CHECK_MESSAGE(loader.GetContext()->HasCapability("input"), "capabilities lost");
}

TEST_CASE_FIXTURE(RuntimeContractFixture, "Partial transforms mean the same to the editor and the runtime")
{
    const std::string partialTransformScene =
        "scene:\n  objects:\n    - name: partial-transform\n"
        "      transform:\n        pos: {x: 12}\n        rotation: {z: 90}\n        scale: {y: 2}\n        color: {b: 0.25}\n";
    std::ofstream(root / "res/partial-transform.yaml") << partialTransformScene;
    SceneDocument authoredPartialTransform;
    REQUIRE_MESSAGE(authoredPartialTransform.Load((root / "res/partial-transform.yaml").string()),
                    "authoring rejected supported partial transform maps");
    REQUIRE_MESSAGE(registry.LoadScene("partial-transform.yaml"), "runtime rejected supported partial transform maps");
    const auto partialId = registry.GetEntityByName("partial-transform");
    REQUIRE_MESSAGE(partialId != ENTITY_NULL, "runtime did not create partial transform entity");
    const auto &partialTransform = registry.GetComponent<Transform>(partialId);
    CHECK_MESSAGE(partialTransform.Pos == glm::vec3(12.0f, 0.0f, 0.0f),
                  "runtime partial transform defaults differ from authored semantics");
    CHECK_MESSAGE(partialTransform.Scale == glm::vec3(1.0f, 2.0f, 1.0f),
                  "runtime partial transform defaults differ from authored semantics");
    const glm::vec3 right = partialTransform.Rotation * glm::vec3(1.0f, 0.0f, 0.0f);
    CHECK_MESSAGE(glm::length(right - glm::vec3(0.0f, 1.0f, 0.0f)) < 1e-5f, "a quarter turn around Z must point right up");
    CHECK_MESSAGE(partialTransform.Color == glm::vec4(1.0f, 1.0f, 0.25f, 1.0f),
                  "runtime partial transform defaults differ from authored semantics");
}

TEST_CASE_FIXTURE(RuntimeContractFixture, "A missing render resource fails the scene load and leaves no entity")
{
    // Render resource constructors report malformed/missing files with runtime_error.
    // A scene load must report false and roll back entities instead of unwinding startup.
    std::ofstream(root / "res/bad-resource.yaml")
        << "scene:\n  objects:\n    - name: bad-resource\n"
           "      components: [{type: RenderComponent, shader: missing.shader, model: missing.obj}]\n";
    bool resourceFailureEscaped = false;
    bool resourceSceneLoaded = false;
    try
    {
        resourceSceneLoaded = registry.LoadScene("bad-resource.yaml");
    }
    catch (const std::exception &)
    {
        resourceFailureEscaped = true;
    }
    CHECK_MESSAGE(!resourceFailureEscaped, "runtime resource error escaped scene loading");
    CHECK_MESSAGE(!resourceSceneLoaded, "runtime resource error escaped scene loading");
    CHECK_MESSAGE(registry.GetEntityByName("bad-resource") == ENTITY_NULL,
                  "failed runtime resource load left a partial entity behind");
}

TEST_CASE_FIXTURE(RuntimeContractFixture, "Missing capabilities and module dependencies are rejected")
{
    CopySceneScripts();
    auto invalid = YAML::Clone(reference);
    invalid["capabilities"]["input"] = false;
    std::ofstream(root / "res/invalid.yaml") << invalid;
    {
        SceneLoader loader;
        CHECK_MESSAGE(!loader.LoadScripts("invalid.yaml"), "missing input capability accepted");
    }
    invalid = YAML::Clone(reference);
    invalid["strict"] = true;
    invalid["scripts"].remove(0); // constants role is required by dependent modules.
    std::ofstream(root / "res/invalid.yaml") << invalid;
    {
        SceneLoader loader;
        CHECK_MESSAGE(!loader.LoadScripts("invalid.yaml"), "missing dependency accepted in strict mode");
    }
}

TEST_CASE_FIXTURE(RuntimeContractFixture, "Play starts the real game on the authored scene and changes no source file")
{
    CopySceneScripts();
    const auto sourceConfig = resources / "games/vaporqube/conf/settings.yaml";
    const auto configBytes = ReadFile(sourceConfig);
    auto config = YAML::Load(configBytes);
    for (const auto *key : {"htmlPath", "cssPath", "luaStatePath"})
    {
        CopyResource(config["game"][key].as<std::string>());
    }
    const auto authored = root / "res/scenes/authored.yaml";
    std::ofstream(authored) << referenceBytes;
    // This malformed numeric field guarantees the real executable stops before InitializeWindow.
    config["window"]["windowWidth"] = "invalid-width-for-headless-rejection";
    std::ofstream(root / "res/game.yaml") << config;
    const auto authoredConfigBytes = ReadFile(root / "res/game.yaml");
    PlaySession play;
    PlayRequest request;
    request.scenePath = authored.string();
    request.executable = IMHOTEP_PLAY_EXECUTABLE;
    request.workingDirectory = (root / "build").string();
    REQUIRE_MESSAGE(play.SelectConfig((root / "res").string(), "game.yaml"), "fixture selection failed");
    REQUIRE_MESSAGE(play.Start(request),
                    "real executable spawn failed");
    for (int i = 0; i < 500 && play.IsRunning(); ++i)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        play.Poll();
    }
    CHECK_MESSAGE(!play.IsRunning(), "real config failure did not exit with 1");
    CHECK_MESSAGE(play.GetStatus() == doctest::Contains("code 1"), "real config failure did not exit with 1");
    const auto runtimeOutput = ReadFile(play.GetLogPath());
    CHECK_MESSAGE(runtimeOutput == doctest::Contains("YAML parsing error"),
                  "failure was not before window initialization");
    CHECK_MESSAGE(runtimeOutput != doctest::Contains("Initializing subsystems"),
                  "failure was not before window initialization");
    const auto generatedPath = fs::path(play.GetLogPath()).parent_path() / "settings.yaml";
    auto generated = YAML::LoadFile(generatedPath.string());
    CHECK_MESSAGE(generated["game"]["scenePath"].as<std::string>() == "scenes/authored.yaml",
                  "Play pointed at the wrong scene");
    for (const auto *key : {"htmlPath", "cssPath", "luaStatePath", "templateName"})
        CHECK_MESSAGE(generated["game"][key].as<std::string>() == config["game"][key].as<std::string>(),
                      "Play changed HUD configuration");
    generated["window"]["windowWidth"] = 1400;
    std::ofstream(root / "valid-generated.yaml") << generated;
    Config loaded;
    REQUIRE_MESSAGE(ConfigLoader::LoadConfig((root / "valid-generated.yaml").string(), loaded),
                    "real config loader rejected corrected generated config");
    CHECK_MESSAGE(loaded.ScenePath == "scenes/authored.yaml", "runtime config paths changed");
    CHECK_MESSAGE(loaded.ResourcePath == "../res/", "runtime config paths changed");
    CHECK_MESSAGE(ReadFile(authored) == referenceBytes, "Play mutated authored input");
    CHECK_MESSAGE(ReadFile(root / "res/game.yaml") == authoredConfigBytes, "Play mutated authored input");
    CHECK_MESSAGE(ReadFile(referencePath) == referenceBytes, "reference files changed");
    CHECK_MESSAGE(ReadFile(sourceConfig) == configBytes, "reference files changed");
}

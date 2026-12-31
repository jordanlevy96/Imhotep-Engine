/** @file EditorUIStateTests.cpp Editor UI state tests. */
#include "controllers/ScriptManager.h"
#include "support/LoggedTestMain.h"
#include "support/TestFiles.h"
#include "systems/ReactiveUI.h"

#include <memory>
#include <string>

namespace
{
    /// The editor page bound to a fresh UI state with six scene modules.
    struct EditorPageFixture
    {
        ReactiveUI &ui = ReactiveUI::GetInstance();
        std::shared_ptr<LuaUIState> state = std::make_shared<LuaUIState>();
        int selectedIndex = -1;

        EditorPageFixture()
        {
            auto &lua = ScriptManager::GetInstance().GetLuaState();
            lua.open_libraries(sol::lib::base, sol::lib::math, sol::lib::string, sol::lib::table);
            REQUIRE_MESSAGE(state->LoadStateFile(std::string(IMHOTEP_SOURCE_DIR) + "/res/ui/state/editor.lua"),
                            "state load failed");
            auto methods = state->GetValue("methods").as<sol::table>();
            methods["focusInput"] = [this](sol::table, std::string field) { state->SetValue("data.focusedField", field); };
            methods["moveSceneModuleUp"] = [this](sol::table, int index) { selectedIndex = index; };
            auto modules = lua.create_table();
            for (int i = 0; i < 6; ++i)
            {
                auto module = lua.create_table();
                module["index"] = i;
                module["path"] = "Module" + std::to_string(i) + ".lua";
                modules[i + 1] = module;
            }
            state->SetValue("data.scene.modules", modules);
            ui.BindLuaState(state);
            ui.RegisterTemplateWithDirectives("editor", ReadFile(std::string(IMHOTEP_SOURCE_DIR) + "/res/ui/editor.html"));
        }

        ~EditorPageFixture() { ui.UnbindLuaState(); }
    };
}

int main(int argc, char **argv)
{
    return RunLoggedTests(argc, argv, "logs/editor-ui-state-tests.log");
}

TEST_CASE_FIXTURE(EditorPageFixture, "The scene tab shows by default and wraps the scene path")
{
    const auto rendered = ui.GetRenderedHTML();
    const auto sceneFilePosition = rendered.find("Scene file");
    const auto scenePathPosition = rendered.find("../", sceneFilePosition);
    const auto scenePathEnd = rendered.find("EditorTest.yaml", scenePathPosition);
    CHECK_MESSAGE(rendered == doctest::Contains("Scene Hierarchy"), "default sidebar tab incorrect");
    CHECK_MESSAGE(rendered != doctest::Contains("Shared Lua modules"), "default sidebar tab incorrect");
    REQUIRE_MESSAGE(sceneFilePosition != std::string::npos,
                    "scene path is not broken onto lines within the left panel");
    REQUIRE_MESSAGE(scenePathPosition != std::string::npos,
                    "scene path is not broken onto lines within the left panel");
    REQUIRE_MESSAGE(scenePathEnd != std::string::npos, "scene path is not broken onto lines within the left panel");
    CHECK_MESSAGE(rendered.substr(scenePathPosition, scenePathEnd - scenePathPosition) == doctest::Contains("\n"),
                  "scene path is not broken onto lines within the left panel");
}

TEST_CASE_FIXTURE(EditorPageFixture, "The modules tab pages its list and its buttons dispatch")
{
    state->SetValue("data.focusedField", "data.scene.name");
    ui.DispatchEvent("click", "setSceneSidebarTab('modules')", {});
    CHECK_MESSAGE(state->GetValue("data.focusedField").as<std::string>().empty(), "tab switch retained hidden focus");
    auto rendered = ui.GetRenderedHTML();
    CHECK_MESSAGE(rendered == doctest::Contains("Module4.lua"), "module page is not bounded");
    CHECK_MESSAGE(rendered != doctest::Contains("Module5.lua"), "module page is not bounded");
    CHECK_MESSAGE(rendered != doctest::Contains("Scene Hierarchy"), "module page is not bounded");
    bool dispatched = false;
    for (const auto &[id, handlers] : ui.GetEventHandlers())
    {
        const auto click = handlers.find("click");
        if (click != handlers.end() && click->second == "moveSceneModuleUp(4)")
        {
            ui.DispatchEvent("click", click->second, {});
            dispatched = true;
            break;
        }
    }
    CHECK_MESSAGE(dispatched, "rendered module handler did not dispatch its index");
    CHECK_MESSAGE(selectedIndex == 4, "rendered module handler did not dispatch its index");
    ui.DispatchEvent("click", "nextModulePage", {});
    rendered = ui.GetRenderedHTML();
    CHECK_MESSAGE(rendered == doctest::Contains("Module5.lua"), "next module page failed");
    CHECK_MESSAGE(rendered != doctest::Contains("Module0.lua"), "next module page failed");
}

TEST_CASE_FIXTURE(EditorPageFixture, "The game tab replaces the modules tab")
{
    ui.DispatchEvent("click", "setSceneSidebarTab('modules')", {});
    ui.DispatchEvent("click", "setSceneSidebarTab('game')", {});
    const auto rendered = ui.GetRenderedHTML();
    CHECK_MESSAGE(rendered == doctest::Contains("In its own window"), "game tab failed");
    CHECK_MESSAGE(rendered != doctest::Contains("Shared Lua modules"), "game tab failed");
}

TEST_CASE_FIXTURE(EditorPageFixture, "Script settings show one group at a time, in place of the transform")
{
    const auto handlerExists = [&](const std::string &event, const std::string &handler)
    {
        ui.GetRenderedHTML();
        for (const auto &[id, handlers] : ui.GetEventHandlers())
        {
            const auto found = handlers.find(event);
            if (found != handlers.end() && found->second == handler) return true;
        }
        return false;
    };
    auto &lua = ScriptManager::GetInstance().GetLuaState();
    state->SetValue("data.selectedEntityId", 1);
    CHECK(handlerExists("click", "focusInput('data.inspector.scaleX')"));
    CHECK_FALSE(handlerExists("click", "setAssignmentMode('settings')"));

    state->SetValue("data.controls.all", lua.script(R"(return {
        { kind = "slider", key = "height", group = "Shape", label = "Height", hint = "", channel = "", value = "3", percent = "30.0" },
        { kind = "slider", key = "width", group = "Shape", label = "Width", hint = "", channel = "", value = "4", percent = "40.0", authored = true },
        { kind = "choice", key = "look", group = "Look", label = "Look", hint = "", channel = "", value = "a",
          options = { { id = "look=a", label = "A", on = true }, { id = "look=b", label = "B" } } },
    })").get<sol::table>());
    ui.DispatchEvent("click", "startControls", {});
    ui.DispatchEvent("click", "refreshControls", {});
    CHECK(handlerExists("mousedown", "grabControl(\"height\")"));
    CHECK(handlerExists("click", "resetControl(\"width\")"));
    CHECK_FALSE(handlerExists("click", "resetControl(\"height\")"));
    CHECK_FALSE(handlerExists("click", "chooseControl(\"look=b\")"));
    CHECK_FALSE(handlerExists("click", "focusInput('data.inspector.scaleX')"));

    ui.DispatchEvent("click", "scrollControls(1)", {});
    CHECK_FALSE(handlerExists("mousedown", "grabControl(\"height\")"));
    CHECK(handlerExists("click", "scrollControls(-1)"));
    ui.DispatchEvent("click", "showControlGroup('Look')", {});
    CHECK(handlerExists("click", "chooseControl(\"look=b\")"));
    CHECK_FALSE(handlerExists("mousedown", "grabControl(\"width\")"));

    ui.DispatchEvent("click", "setAssignmentMode('mesh')", {});
    CHECK(handlerExists("click", "focusInput('data.inspector.scaleX')"));
}

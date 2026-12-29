/** @file TerrainPanelTests.cpp The terrain sliders with the real TiledBackground.lua and a stand-in for the renderer. */

#include "controllers/ScriptManager.h"
#include "support/LoggedTestMain.h"
#include "support/TestFiles.h"
#include "systems/ReactiveUI.h"

#include <filesystem>
#include <memory>
#include <string>

namespace
{
    const std::string Resources = std::string(IMHOTEP_SOURCE_DIR) + "/res/";

    /// The panel as the terrain demo starts it. Configured holds what the ground was last told, Configures how often.
    struct PanelFixture
    {
        TemporaryDirectory folder{"terrain-panel"};
        sol::state &lua = ScriptManager::GetInstance().GetLuaState();
        ReactiveUI &ui = ReactiveUI::GetInstance();
        std::shared_ptr<LuaUIState> state;

        PanelFixture()
        {
            std::filesystem::create_directories(folder.Path() / "scripts/backgrounds");
            lua["GameManager"] = lua.create_table_with("conf", lua.create_table_with("resPath", folder.Path().generic_string() + "/"));
            lua.script(R"(
                Configures = 0
                BackgroundTiles = {
                    Configure = function(settings)
                        Configures = Configures + 1
                        Configured = {}
                        for name, value in pairs(settings) do Configured[name] = value end
                    end,
                    Enable = function() end
                }
                log_error = error
                log_warning = error
                SetUIValue = function() end
            )");
            Start();
        }

        ~PanelFixture() { ui.UnbindLuaState(); }

        void Start(const std::string &terrain = "folds")
        {
            lua.script_file(Resources + "scripts/backgrounds/TiledBackground.lua");
            lua["TiledBackground"]["terrain"] = terrain;
            lua.script("TiledBackground:ready()");

            state = std::make_shared<LuaUIState>();
            REQUIRE(state->LoadStateFile(Resources + "ui/state/terrain.lua"));
            ui.BindLuaState(state);
            lua.script("TerrainPanel.methods.pick(TerrainPanel, TiledBackground.terrain); TerrainPanel.apply()");
        }

        void Send(const std::string &type, const std::string &handler, float across = 0.0f)
        {
            ReactiveUI::EventData event{};
            event.across = across;
            event.eventType = type;
            ui.DispatchEvent(type, handler, event);
        }

        void Apply() { lua.script("TerrainPanel.apply()"); }

        double Ground(const std::string &setting) { return lua["Configured"][setting].get<double>(); }
        std::string Source() { return lua["Configured"]["mountainSource"]; }
    };
}

int main(int argc, char **argv)
{
    ScriptManager::GetInstance().GetLuaState().open_libraries(sol::lib::base, sol::lib::math, sol::lib::string,
                                                              sol::lib::table, sol::lib::io);
    return RunLoggedTests(argc, argv, "logs/terrain-panel-tests.log");
}

TEST_CASE_FIXTURE(PanelFixture, "A drag changes one setting, once per frame, and stops at the ends")
{
    const int before = lua["Configures"];

    Send("mousedown", "grab('mountainHeight')", 0.5f);
    Send("mousemove", "drag($event)", 0.6f);
    Send("mousemove", "drag($event)", 0.7f);
    CHECK(Ground("mountainHeight") == 240.0);
    Apply();
    CHECK(Ground("mountainHeight") == 350.0);
    CHECK(Ground("mountainDetail") == doctest::Approx(0.88));
    CHECK(lua["Configures"].get<int>() == before + 1);

    Send("mousemove", "drag($event)", 1.8f);
    Apply();
    CHECK(Ground("mountainHeight") == 500.0);

    Send("mouseup", "release");
    Send("mousemove", "drag($event)", 0.1f);
    Apply();
    CHECK(Ground("mountainHeight") == 500.0);
}

TEST_CASE_FIXTURE(PanelFixture, "A look is one press away and brings all its settings back")
{
    Send("mousedown", "grab('mountainSideOffsetX')", 1.0f);
    Send("mouseup", "release");

    Send("click", "pick('peaks')");
    Apply();
    CHECK(Source() == "peaks");
    CHECK(Ground("mountainHeight") == 200.0);
    CHECK(Ground("mountainSideOffsetX") == 60.0);

    Send("click", "pick('folds')");
    Apply();
    CHECK(Source() == "folds");
    CHECK(Ground("mountainHeight") == 240.0);
}

TEST_CASE_FIXTURE(PanelFixture, "Only save keeps a look, and it is there the next time")
{
    const auto file = folder.Path() / "scripts/backgrounds/TerrainMine.lua";

    Send("click", "pick('mine')");
    CHECK(state->EvaluateAsString("data.note") == "Nothing saved yet.");

    Send("click", "pick('peaks')");
    Send("mousedown", "grab('mountainDetail')", 0.25f);
    Send("mouseup", "release");
    CHECK_FALSE(std::filesystem::exists(file));
    Send("click", "save");
    REQUIRE(std::filesystem::exists(file));

    Start();
    CHECK(Source() == "folds");
    CHECK(Ground("mountainDetail") == doctest::Approx(0.88));

    Start("mine");
    CHECK(Source() == "peaks");
    CHECK(lua["Configured"]["mountainOcclusion"].get<bool>());
    CHECK(Ground("mountainDetail") == doctest::Approx(0.25));
    CHECK(Ground("mountainHeight") == 200.0);
}

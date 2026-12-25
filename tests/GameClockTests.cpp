/** @file GameClockTests.cpp Pause and game speed: how frames turn into script ticks and tween time, and the Lua API. */

#include "controllers/Game.h"
#include "support/LoggedTestMain.h"
#include "support/RegistryFixture.h"
#include "util/FrameTiming.h"

#include <cmath>
#include <string>
#include <utility>

namespace
{
    constexpr double TickMs = 1000.0 / 60.0;

    /// Game with the Lua bindings and no window. `Order` collects "s" per script tick; tweens and input add theirs.
    struct GameFixture : RegistryFixture
    {
        Game &game = Game::GetInstance();
        sol::state &lua = ScriptManager::GetInstance().GetLuaState();
        FrameTiming timing{FrameTimingMode::FIXED, 60.0};
        double tweenMs = 0.0;

        GameFixture()
        {
            static const bool bound = [this]
            {
                lua.open_libraries(sol::lib::base, sol::lib::table);
                LuaBindings::RegisterEnums(lua);
                LuaBindings::RegisterTypes(lua);
                return true;
            }();
            (void)bound;
            game.registry = &registry;
            game.scriptManager = &ScriptManager::GetInstance();
            game.SetSimulationSpeed(SimulationSpeed::NORMAL);
            lua["GameManager"] = &game;
            lua["HandleInput"] = sol::lua_nil;
            lua.script("Order = ''; Ticks = 0; OnTick = function() end");

            const EntityID script = registry.RegisterEntity("clock-script");
            ScriptComponent component("ClockScript", lua.script(
                "return { ready = function() end, process = function(self, delta) Ticks = Ticks + 1; Order = Order .. 's'; OnTick(delta) end }")
                .get<sol::table>());
            registry.RegisterComponent(script, component);

            const EntityID tweened = registry.RegisterEntity("clock-tween");
            Tween tween([this](unsigned int, glm::vec3 value)
                        {
                            tweenMs = value.x;
                            lua["Order"] = lua["Order"].get<std::string>() + "t";
                        },
                        glm::vec3(0.0f), glm::vec3(100000.0f), 100000.0f, TRANS_LINEAR); // Value = its elapsed ms
            tween.isActive = true;
            registry.RegisterComponent(tweened, tween);
        }

        /// One frame of @p realMs, the way Game::StepFrame runs it.
        void Frame(double realMs)
        {
            timing.SetSimulationMultiplier(game.GetSimulationMultiplier());
            timing.Advance(realMs);
            int ticks = 0;
            while (timing.ShouldUpdateFixedStep())
            {
                ++ticks;
            }
            game.AdvanceSimulation({timing.GetDelta(), timing.GetGameDelta(), ticks, timing.GetFixedDelta()});
        }

        int Ticks() { return lua["Ticks"].get<int>(); }
        std::string Order() { return lua["Order"].get<std::string>(); }
    };
}

int main(int argc, char **argv)
{
    const int result = RunLoggedTests(argc, argv, "game_clock_tests.log");
    ScriptManager::GetInstance().Shutdown();
    return result;
}

TEST_CASE_FIXTURE(GameFixture, "Ten seconds of frames are ten seconds of ticks and tweens at any frame rate")
{
    for (const double hz : {30.0, 59.94, 60.0, 120.0, 144.0})
    {
        CAPTURE(hz);
        const int ticksBefore = Ticks();
        const double tweenBefore = tweenMs;
        for (int frame = 0; frame < static_cast<int>(hz * 10.0 + 0.5); ++frame)
        {
            Frame(1000.0 / hz);
        }
        CHECK(Ticks() - ticksBefore == doctest::Approx(600).epsilon(0.002));
        CHECK(tweenMs - tweenBefore == doctest::Approx(10000.0).epsilon(0.002));
    }
}

TEST_CASE_FIXTURE(GameFixture, "Speeds run more ticks of the same length")
{
    lua.script("OnTick = function(delta) TickLength = delta end");
    const std::pair<SimulationSpeed, double> cases[] = {
        {SimulationSpeed::SLOW, 0.5}, {SimulationSpeed::NORMAL, 1.0}, {SimulationSpeed::FAST, 2.0},
        {SimulationSpeed::FASTER, 3.0}, {SimulationSpeed::FASTEST, 5.0}};
    for (const auto &speedCase : cases)
    {
        const double multiplier = speedCase.second; // A plain variable: lambdas can't capture structured bindings in C++17
        CAPTURE(multiplier);
        game.SetSimulationSpeed(speedCase.first);
        const int ticksBefore = Ticks();
        const double tweenBefore = tweenMs;
        for (int frame = 0; frame < 300; ++frame)
        {
            Frame(TickMs);
        }
        CHECK(Ticks() - ticksBefore == doctest::Approx(300 * multiplier).epsilon(0.01));
        CHECK(tweenMs - tweenBefore == doctest::Approx(5000.0 * multiplier).epsilon(0.01));
        CHECK(lua["TickLength"].get<double>() == doctest::Approx(TickMs));
    }
}

TEST_CASE_FIXTURE(GameFixture, "Tweens advance between the ticks of a fast frame")
{
    Frame(TickMs + 0.001);
    CHECK(Order() == "st");
    game.SetSimulationSpeed(SimulationSpeed::FASTER);
    Frame(TickMs + 0.001);
    CHECK(Order() == "st" "ststst");
}

TEST_CASE_FIXTURE(GameFixture, "A pause stops ticks and tweens; input keeps running and can end it")
{
    lua.script("InputFrames = 0; HandleInput = function() InputFrames = InputFrames + 1; "
               "if InputFrames == 50 then GameManager:Resume() end end");
    game.SetSimulationSpeed(SimulationSpeed::FAST);
    game.Pause();
    for (int frame = 0; frame < 49; ++frame)
    {
        Frame(TickMs);
    }
    CHECK(Ticks() == 0);
    CHECK(tweenMs == 0.0);
    CHECK(game.delta == doctest::Approx(TickMs)); // Real time, so the camera still moves

    Frame(TickMs); // Input resumes; the next frame is the first with game time, and brings no backlog
    CHECK(game.GetSimulationSpeed() == SimulationSpeed::FAST);
    CHECK(Ticks() == 0);
    Frame(TickMs + 0.001);
    CHECK(Ticks() == 2);
}

TEST_CASE_FIXTURE(GameFixture, "A pause made by a script ends the frame after its own tick")
{
    lua.script("OnTick = function() if Ticks == 2 then GameManager:Pause() end end");
    game.SetSimulationSpeed(SimulationSpeed::FASTEST);
    Frame(TickMs + 0.001);
    CHECK(Order() == "stst");
    CHECK(tweenMs == doctest::Approx(2 * TickMs).epsilon(0.001));
    Frame(TickMs);
    CHECK(Ticks() == 2);

    game.Resume();
    Frame(TickMs + 0.001);
    CHECK(Ticks() == 7);
}

TEST_CASE_FIXTURE(GameFixture, "Pausing again and again keeps scripts, tweens and the sky together")
{
    // 144 Hz, so most frames hold only part of a tick. Input and scripts both pause; input resumes.
    lua.script("InputFrames = 0; HandleInput = function() InputFrames = InputFrames + 1; "
               "if InputFrames % 3 == 0 then GameManager:TogglePause() end end; "
               "OnTick = function() if Ticks % 7 == 0 then GameManager:Pause() end end");
    game.SetSimulationSpeed(SimulationSpeed::FASTER);
    double skyMs = 0.0;
    for (int frame = 0; frame < 3000; ++frame)
    {
        Frame(1000.0 / 144.0);
        skyMs += game.gameDelta;
    }
    CHECK(Ticks() > 500);
    CHECK(std::abs(tweenMs - Ticks() * TickMs) < 1.1 * TickMs); // Never more than the part of a tick still waiting
    CHECK(skyMs == doctest::Approx(tweenMs).epsilon(0.0001));
}

TEST_CASE_FIXTURE(GameFixture, "A stall adds at most a quarter second of game time")
{
    Frame(10000.0);
    CHECK(Ticks() == doctest::Approx(15).epsilon(0.1));
    CHECK(tweenMs == doctest::Approx(FrameTiming::MaxGameDelta));
    Frame(TickMs);
    CHECK(Ticks() <= 17); // No backlog left

    const int before = Ticks();
    game.SetSimulationSpeed(SimulationSpeed::UNCAPPED);
    for (int frame = 0; frame < 10; ++frame)
    {
        Frame(TickMs);
    }
    CHECK(Ticks() - before == doctest::Approx(150).epsilon(0.02));
}

TEST_CASE_FIXTURE(GameFixture, "Lua sets the speed and pauses")
{
    lua.script("GameManager:SetSimulationSpeed(SimulationSpeed.FASTER)");
    CHECK(game.GetSimulationSpeed() == SimulationSpeed::FASTER);
    CHECK(lua.script("return GameManager:GetSimulationMultiplier()").get<double>() == 3.0);
    CHECK(lua.script("return GameManager:GetSimulationSpeed() == SimulationSpeed.FASTER").get<bool>());

    lua.script("GameManager:TogglePause()");
    CHECK(game.IsPaused());
    lua.script("GameManager:Pause()"); // Pausing twice still remembers the speed
    CHECK(lua.script("return GameManager:IsPaused()").get<bool>());
    lua.script("GameManager:TogglePause()");
    CHECK(game.GetSimulationSpeed() == SimulationSpeed::FASTER);

    lua.script("GameManager:Pause(); GameManager:SetSimulationSpeed(SimulationSpeed.NORMAL)"); // Picking a speed ends a pause
    CHECK(game.GetSimulationSpeed() == SimulationSpeed::NORMAL);

    for (const std::string wrong : {"SimulationSpeed.FASTTT", "7", "-1", "'FAST'", ""})
    {
        CAPTURE(wrong);
        const auto result = lua.safe_script("GameManager:SetSimulationSpeed(" + wrong + ")", sol::script_pass_on_error);
        CHECK(!result.valid());
        CHECK(game.GetSimulationSpeed() == SimulationSpeed::NORMAL);
    }
}

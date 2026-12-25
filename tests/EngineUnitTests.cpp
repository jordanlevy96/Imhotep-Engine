/**
 * @file EngineUnitTests.cpp
 * @brief C++ unit tests for engine subsystems (no graphics required)
 *
 * Tests ExpressionCache (Lua expression compilation/evaluation)
 * and FrameTiming (frame timing, accumulators, simulation speed).
 */

#include "systems/ExpressionCache.h"
#include "controllers/Registry.h"
#include "support/LoggedTestMain.h"
#include "systems/SceneModule.h"
#include "util/FrameTiming.h"

#include <chrono>
#include <string>
#include <thread>

namespace
{
    std::string FixturePath(const std::string &name)
    {
        return std::string(IMHOTEP_SOURCE_DIR) + "/tests/fixtures/" + name;
    }
}

int main(int argc, char **argv)
{
    return RunLoggedTests(argc, argv, "logs/engine-unit-tests.log");
}

namespace
{
    struct ExpressionCacheFixture
    {
        sol::state lua;
        ExpressionCacheFixture() { lua.open_libraries(sol::lib::base, sol::lib::math, sol::lib::string); }
    };
}

TEST_CASE_FIXTURE(ExpressionCacheFixture, "ExpressionCache: initialize")
{
    ExpressionCache cache;
    CHECK(!cache.IsInitialized());
    cache.Initialize(&lua);
    CHECK(cache.IsInitialized());
    CHECK(cache.Size() == 0);
}

TEST_CASE_FIXTURE(ExpressionCacheFixture, "ExpressionCache: compile and cache hit")
{
    ExpressionCache cache;
    cache.Initialize(&lua);

    uint32_t id1 = cache.GetOrCompile("1 + 2");
    CHECK(id1 != UINT32_MAX);
    CHECK(cache.Size() == 1);

    uint32_t id2 = cache.GetOrCompile("1 + 2");
    CHECK(id1 == id2); // Cache hit — same ID

    uint32_t id3 = cache.GetOrCompile("3 + 4");
    CHECK(id3 != id1); // Different expression — new ID
    CHECK(cache.Size() == 2);

    auto [hits, misses] = cache.GetStats();
    CHECK(hits == 1);   // One cache hit (second "1 + 2")
    CHECK(misses == 2); // Two cache misses (first "1 + 2" + "3 + 4")
}

TEST_CASE_FIXTURE(ExpressionCacheFixture, "ExpressionCache: evaluate integer expression")
{
    ExpressionCache cache;
    cache.Initialize(&lua);

    sol::table env = lua.create_table();
    env["x"] = 10;
    env["y"] = 20;

    uint32_t id = cache.GetOrCompile("x + y");
    std::string result = cache.EvaluateAsString(id, env);
    CHECK(result == "30");
}

TEST_CASE_FIXTURE(ExpressionCacheFixture, "ExpressionCache: evaluate string expression")
{
    ExpressionCache cache;
    cache.Initialize(&lua);

    sol::table env = lua.create_table();
    env["name"] = "Tetris";

    uint32_t id = cache.GetOrCompile("name");
    std::string result = cache.EvaluateAsString(id, env);
    CHECK(result == "Tetris");
}

TEST_CASE_FIXTURE(ExpressionCacheFixture, "ExpressionCache: evaluate boolean expression")
{
    ExpressionCache cache;
    cache.Initialize(&lua);

    sol::table env = lua.create_table();
    env["score"] = 100;

    uint32_t id = cache.GetOrCompile("score > 50");
    CHECK(cache.EvaluateAsBool(id, env));

    uint32_t id2 = cache.GetOrCompile("score < 50");
    CHECK(!cache.EvaluateAsBool(id2, env));
}

TEST_CASE_FIXTURE(ExpressionCacheFixture, "ExpressionCache: evaluate double expression")
{
    ExpressionCache cache;
    cache.Initialize(&lua);

    sol::table env = lua.create_table();
    env["pi"] = 3.14159;

    uint32_t id = cache.GetOrCompile("pi");
    std::string result = cache.EvaluateAsString(id, env);
    CHECK(result == "3.14");
}

TEST_CASE_FIXTURE(ExpressionCacheFixture, "ExpressionCache: large whole numbers format without overflow")
{
    ExpressionCache cache;
    cache.Initialize(&lua);

    sol::table env = lua.create_table();
    env["big"] = 12345678901.0;
    env["neg"] = -42;

    CHECK(cache.EvaluateAsString(cache.GetOrCompile("big"), env) == "12345678901");
    CHECK(cache.EvaluateAsString(cache.GetOrCompile("neg"), env) == "-42");
    CHECK(cache.EvaluateAsString(cache.GetOrCompile("1/0"), env) == "inf");
}

TEST_CASE_FIXTURE(ExpressionCacheFixture, "ExpressionCache: invalid expressions are cached as failures")
{
    ExpressionCache cache;
    cache.Initialize(&lua);

    CHECK(cache.GetOrCompile("data.items[") == UINT32_MAX);
    auto [hits1, misses1] = cache.GetStats();
    CHECK(cache.GetOrCompile("data.items[") == UINT32_MAX);
    auto [hits2, misses2] = cache.GetStats();
    CHECK(misses2 == misses1);
    CHECK(hits2 == hits1 + 1);
    CHECK(cache.Size() == 0);
}

TEST_CASE_FIXTURE(ExpressionCacheFixture, "ExpressionCache: runtime errors return nil")
{
    ExpressionCache cache;
    cache.Initialize(&lua);

    sol::table env = lua.create_table();
    uint32_t id = cache.GetOrCompile("missing.field");
    CHECK(cache.EvaluateAsString(id, env) == "");
    CHECK(!cache.EvaluateAsBool(id, env));

    env["missing"] = lua.create_table_with("field", "ok");
    CHECK(cache.EvaluateAsString(id, env) == "ok");

    sol::table other = lua.create_table_with("missing", lua.create_table_with("field", "other"));
    CHECK(cache.EvaluateAsString(id, other) == "other");
}

TEST_CASE_FIXTURE(ExpressionCacheFixture, "ExpressionCache: evaluate nested table access (data.score pattern)")
{
    ExpressionCache cache;
    cache.Initialize(&lua);

    sol::table env = lua.create_table();
    sol::table data = lua.create_table();
    data["score"] = 42;
    data["level"] = 5;
    env["data"] = data;

    uint32_t id = cache.GetOrCompile("data.score");
    std::string result = cache.EvaluateAsString(id, env);
    CHECK(result == "42");

    uint32_t id2 = cache.GetOrCompile("data.level > 3");
    CHECK(cache.EvaluateAsBool(id2, env));
}

TEST_CASE_FIXTURE(ExpressionCacheFixture, "ExpressionCache: invalid expression returns UINT32_MAX")
{
    ExpressionCache cache;
    cache.Initialize(&lua);

    uint32_t id = cache.GetOrCompile("!!!invalid syntax");
    CHECK(id == UINT32_MAX);
}

TEST_CASE_FIXTURE(ExpressionCacheFixture, "ExpressionCache: evaluate with invalid ID")
{
    ExpressionCache cache;
    cache.Initialize(&lua);

    sol::table env = lua.create_table();
    std::string result = cache.EvaluateAsString(999, env);
    CHECK(result == "");

    bool boolResult = cache.EvaluateAsBool(999, env);
    CHECK(!boolResult);
}

TEST_CASE_FIXTURE(ExpressionCacheFixture, "ExpressionCache: dependency analysis")
{
    ExpressionCache cache;
    cache.Initialize(&lua);

    uint32_t id = cache.GetOrCompile("data.score");
    const auto& deps = cache.GetDependencies(id);
    CHECK(deps.count("data.score") > 0);
    CHECK(deps.count("data") > 0);
}

TEST_CASE_FIXTURE(ExpressionCacheFixture, "ExpressionCache: clear resets cache")
{
    ExpressionCache cache;
    cache.Initialize(&lua);

    cache.GetOrCompile("1 + 1");
    cache.GetOrCompile("2 + 2");
    CHECK(cache.Size() == 2);

    cache.Clear();
    CHECK(cache.Size() == 0);

    auto [hits, misses] = cache.GetStats();
    CHECK(hits == 0);
    CHECK(misses == 0);
}

TEST_CASE_FIXTURE(ExpressionCacheFixture, "ExpressionCache: not initialized returns error")
{
    ExpressionCache cache;
    // Don't call Initialize
    uint32_t id = cache.GetOrCompile("1 + 1");
    CHECK(id == UINT32_MAX);
}

TEST_CASE("FrameTiming: fixed delta calculation")
{
    FrameTiming timing(FrameTimingMode::FIXED, 60.0);
    CHECK(timing.GetFixedDelta() == doctest::Approx(1000.0 / 60.0));

    FrameTiming timing30(FrameTimingMode::FIXED, 30.0);
    CHECK(timing30.GetFixedDelta() == doctest::Approx(1000.0 / 30.0));
}

TEST_CASE("FrameTiming: fixed step accumulation")
{
    FrameTiming timing(FrameTimingMode::FIXED, 60.0);

    // Before any Update(), accumulator is 0 — no steps
    CHECK(!timing.ShouldUpdateFixedStep());

    // Sleep to build up time, then Update
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    timing.Update();

    // Should have accumulated ~20ms, enough for one 16.67ms step
    CHECK(timing.ShouldUpdateFixedStep());
}

TEST_CASE("FrameTiming: ShouldUpdateFixedStep returns false in VARIABLE mode")
{
    FrameTiming timing(FrameTimingMode::VARIABLE, 60.0);
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    timing.Update();
    CHECK(!timing.ShouldUpdateFixedStep());
}

TEST_CASE("FrameTiming: variable mode simulation accumulation")
{
    FrameTiming timing(FrameTimingMode::VARIABLE, 60.0, 60.0);
    timing.SetSimulationMultiplier(1.0f);

    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    timing.Update();

    // At 1x speed, ~20ms accumulated, one 16.67ms sim step
    CHECK(timing.ShouldUpdateSimulation());
}

TEST_CASE("FrameTiming: paused simulation (multiplier = 0)")
{
    FrameTiming timing(FrameTimingMode::VARIABLE, 60.0, 60.0);
    timing.SetSimulationMultiplier(0.0f);

    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    timing.Update();

    // Paused — no simulation updates
    CHECK(!timing.ShouldUpdateSimulation());
}

TEST_CASE("FrameTiming: ShouldRenderFrame in variable mode")
{
    FrameTiming timing(FrameTimingMode::VARIABLE, 60.0, 60.0);

    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    timing.Update();

    // ~20ms elapsed >= 16.67ms render frame time
    CHECK(timing.ShouldRenderFrame());
}

TEST_CASE("FrameTiming: ShouldRenderFrame always true in FIXED mode")
{
    FrameTiming timing(FrameTimingMode::FIXED, 60.0);
    CHECK(timing.ShouldRenderFrame());
}

TEST_CASE("FrameTiming: simple mode has a delta only, no accumulators")
{
    FrameTiming timing(FrameTimingMode::SIMPLE);

    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    timing.Update();

    // Delta should be roughly 10ms (allow variance for scheduling)
    CHECK(timing.GetDelta() >= 0.0);
    // No fixed step in SIMPLE mode
    CHECK(!timing.ShouldUpdateFixedStep());
    // Always renders in non-VARIABLE modes
    CHECK(timing.ShouldRenderFrame());
}

TEST_CASE("FrameTiming: reset clears accumulators")
{
    FrameTiming timing(FrameTimingMode::FIXED, 60.0);

    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    timing.Update();
    CHECK(timing.ShouldUpdateFixedStep());

    timing.Reset();

    // After reset, accumulator should be 0
    CHECK(!timing.ShouldUpdateFixedStep());
}

TEST_CASE("FrameTiming: simulation multiplier getter/setter")
{
    FrameTiming timing(FrameTimingMode::VARIABLE, 60.0);

    CHECK(timing.GetSimulationMultiplier() == doctest::Approx(1.0f));

    timing.SetSimulationMultiplier(2.0f);
    CHECK(timing.GetSimulationMultiplier() == doctest::Approx(2.0f));

    timing.SetSimulationMultiplier(0.0f);
    CHECK(timing.GetSimulationMultiplier() == doctest::Approx(0.0f));
}

TEST_CASE("FrameTiming: fractions of a millisecond are kept")
{
    for (const FrameTimingMode mode : {FrameTimingMode::FIXED, FrameTimingMode::VARIABLE})
    {
        FrameTiming timing(mode, 60.0);
        int ticks = 0;
        for (int frame = 0; frame < 6000; ++frame) // 0.9 ms frames used to add nothing at all
        {
            timing.Advance(0.9);
            while (timing.ShouldUpdateFixedStep() || timing.ShouldUpdateSimulation())
            {
                ++ticks;
            }
        }
        CHECK(ticks >= 323); // 5.4 s at 60 ticks per second
        CHECK(ticks <= 324);
    }
}

TEST_CASE("FrameTiming: game time follows the speed, up to a limit per frame")
{
    CHECK(FrameTiming::GameDelta(10.0, 2.0) == doctest::Approx(20.0));
    CHECK(FrameTiming::GameDelta(10.0, 0.0) == 0.0);
    CHECK(FrameTiming::GameDelta(5000.0, 1.0) == FrameTiming::MaxGameDelta);

    FrameTiming timing(FrameTimingMode::FIXED, 60.0);
    timing.SetSimulationMultiplier(3.0f);
    timing.Advance(10.0);
    CHECK(timing.GetDelta() == doctest::Approx(10.0));
    CHECK(timing.GetGameDelta() == doctest::Approx(30.0));
}

TEST_CASE("FrameTiming: VSync getter/setter")
{
    FrameTiming timing(FrameTimingMode::FIXED, 60.0);

    timing.SetVSync(true);
    CHECK(timing.IsVSyncEnabled());

    timing.SetVSync(false);
    CHECK(!timing.IsVSyncEnabled());
}

// Regression for: hang caused by sol::table queue = lua["EventQueue"] when
// EventQueue is nil (not yet initialized during splash screen event polling).
// The direct assignment panics via sol::default_at_panic → std::terminate →
// abort() when thrown from a GLFW/Cocoa callback (noexcept context).
//
// Fix: use sol::optional<sol::table> — safely returns nullopt instead of panicking.
namespace
{
    struct EventQueueFixture
    {
        sol::state lua;
        EventQueueFixture() { lua.open_libraries(sol::lib::base, sol::lib::table); }
    };
}

TEST_CASE_FIXTURE(EventQueueFixture, "EventQueue: nil global gives nullopt, no panic")
{
    // EventQueue not set — simulates state before ScriptManager::Initialize()
    sol::optional<sol::table> queue = lua["EventQueue"];
    CHECK(!queue.has_value());
}

TEST_CASE_FIXTURE(EventQueueFixture, "EventQueue: a table global has a value and accepts entries")
{
    lua["EventQueue"] = lua.create_table();

    sol::optional<sol::table> queue = lua["EventQueue"];
    REQUIRE(queue.has_value());

    sol::table event = lua.create_table();
    event["type"] = "mousemove";
    queue->add(event);
    CHECK(queue->size() == 1);
}

TEST_CASE_FIXTURE(EventQueueFixture, "EventQueue: a non-table global gives nullopt, no panic")
{
    lua["EventQueue"] = 42; // overwrite with a non-table

    sol::optional<sol::table> queue = lua["EventQueue"];
    CHECK(!queue.has_value());
}

// Registering a second tween must update in place, not duplicate iteration.
TEST_CASE("SparseSet: adding a tween again replaces it")
{
    constexpr EntityID tweenEntityId = 7;
    SparseSet<Tween> tweens;
    auto noop = [](unsigned int, glm::vec3) {};
    Tween first(noop, glm::vec3(0.0f), glm::vec3(1.0f), 1.0f, TRANS_LINEAR);
    Tween replacement(noop, glm::vec3(2.0f), glm::vec3(3.0f), 2.0f, TRANS_SINE);

    tweens.AddComponent(tweenEntityId, first);
    tweens.AddComponent(tweenEntityId, replacement);

    CHECK(tweens.GetEntities().size() == 1);
    CHECK(tweens.GetEntities()[0] == tweenEntityId);
    CHECK(tweens.GetComponent(tweenEntityId).Duration == doctest::Approx(2.0f));
    CHECK(tweens.GetComponent(tweenEntityId).Type == TRANS_SINE);

    tweens.RemoveComponent(tweenEntityId);
    CHECK(!tweens.HasComponent(tweenEntityId));
    CHECK(tweens.GetEntities().size() == 0);

    tweens.AddComponent(tweenEntityId, first);
    CHECK(tweens.HasComponent(tweenEntityId));
    CHECK(tweens.GetEntities().size() == 1);
}

// Script systems iterate the entity list, so replacing a script must retain
// exactly one entity entry and expose the replacement component.
TEST_CASE("SparseSet: adding a script again replaces it")
{
    constexpr EntityID scriptEntityId = 11;
    sol::state lua;
    lua.open_libraries(sol::lib::base);
    sol::table firstTable = lua.create_table();
    firstTable.set_function("ready", [](sol::table) {});
    sol::table replacementTable = lua.create_table();
    replacementTable.set_function("ready", [](sol::table) {});

    ScriptComponent first("first", firstTable);
    ScriptComponent replacement("replacement", replacementTable);
    SparseSet<ScriptComponent> scripts;

    scripts.AddComponent(scriptEntityId, first);
    scripts.AddComponent(scriptEntityId, replacement);

    CHECK(scripts.GetEntities().size() == 1);
    CHECK(scripts.GetEntities()[0] == scriptEntityId);
    CHECK(scripts.GetComponent(scriptEntityId).Name == "replacement");

    scripts.RemoveComponent(scriptEntityId);
    CHECK(!scripts.HasComponent(scriptEntityId));
    CHECK(scripts.GetEntities().size() == 0);

    scripts.AddComponent(scriptEntityId, first);
    CHECK(scripts.HasComponent(scriptEntityId));
    CHECK(scripts.GetEntities().size() == 1);
    CHECK(scripts.GetComponent(scriptEntityId).Name == "first");
}

namespace
{
    struct SceneModuleFixture
    {
        sol::state lua;
        SceneModuleFixture() { lua.open_libraries(sol::lib::base, sol::lib::table); }
    };
}

TEST_CASE_FIXTURE(SceneModuleFixture, "SceneModule: valid script succeeds")
{
    SceneModule module = SceneModuleLoader::Load(lua, FixturePath("scene_module_valid.lua"));
    CHECK(module.loadSucceeded);
    CHECK(module.loadError.empty());
    CHECK(module.returnValue.valid());
}

TEST_CASE_FIXTURE(SceneModuleFixture, "SceneModule: syntax error fails")
{
    SceneModule module = SceneModuleLoader::Load(lua, FixturePath("scene_module_invalid.lua"));
    CHECK(!module.loadSucceeded);
    CHECK(!module.loadError.empty());
}

TEST_CASE_FIXTURE(SceneModuleFixture, "SceneModule: missing file fails")
{
    SceneModule module = SceneModuleLoader::Load(lua, FixturePath("scene_module_missing.lua"));
    CHECK(!module.loadSucceeded);
    CHECK(!module.loadError.empty());
}

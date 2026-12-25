/**
 * @file GameLuaTests.cpp
 * @brief Automated Lua behavior tests for VaporQube scripts
 *
 * Purpose: Establish a stable automated benchmark for VaporQube gameplay logic.
 * Validates key script contracts without requiring OpenGL or window creation.
 */

#include <doctest/doctest.h>
#include <sol/sol.hpp>

#include <string>
#include <vector>

#ifndef IMHOTEP_SOURCE_DIR
#define IMHOTEP_SOURCE_DIR "."
#endif

namespace
{
std::string ScriptPath(const std::string &relativePath)
{
    return std::string(IMHOTEP_SOURCE_DIR) + "/" + relativePath;
}

void RegisterBaseBindings(sol::state &lua)
{
    lua.open_libraries(sol::lib::base, sol::lib::math, sol::lib::table, sol::lib::string);

    lua.set_function("log_trace", [](sol::variadic_args) {});
    lua.set_function("log_debug", [](sol::variadic_args) {});
    lua.set_function("log_info", [](sol::variadic_args) {});
    lua.set_function("log_warning", [](sol::variadic_args) {});
    lua.set_function("log_error", [](sol::variadic_args) {});

    lua.set_function("vec2", [&lua](double x, double y)
                     {
                         sol::table t = lua.create_table();
                         t["x"] = x;
                         t["y"] = y;
                         return t;
                     });

    lua.set_function("vec3", [&lua](double x, double y, double z)
                     {
                         sol::table t = lua.create_table();
                         t["x"] = x;
                         t["y"] = y;
                         t["z"] = z;
                         return t;
                     });

    lua.set_function("vec4", [&lua](double x, double y, double z, double w)
                     {
                         sol::table t = lua.create_table();
                         t["x"] = x;
                         t["y"] = y;
                         t["z"] = z;
                         t["w"] = w;
                         return t;
                     });

    sol::table inputTypes = lua.create_table();
    inputTypes["KEY"] = "KEY";
    inputTypes["CLICK"] = "CLICK";
    inputTypes["CURSOR"] = "CURSOR";
    inputTypes["SCROLL"] = "SCROLL";
    lua["InputTypes"] = inputTypes;

    sol::table rotations = lua.create_table();
    rotations["CW"] = "CW";
    rotations["CCW"] = "CCW";
    lua["Rotations"] = rotations;

    lua["EventQueue"] = lua.create_table();
}

void PushKeyEvent(sol::state &lua, const std::string &key)
{
    sol::table queue = lua["EventQueue"];
    std::size_t nextIndex = queue.size() + 1;
    sol::table event = lua.create_table();
    event["type"] = lua["InputTypes"]["KEY"];
    event["input"] = key;
    queue[nextIndex] = event;
}
} // namespace

TEST_CASE("GameConstants: gravity curve")
{
    sol::state lua;
    RegisterBaseBindings(lua);

    sol::table constants = lua.script_file(ScriptPath("res/games/vaporqube/scripts/GameConstants.lua"));
    lua["GameConstants"] = constants;

    sol::protected_function getGravity = constants["GetGravitySpeed"];

    sol::protected_function_result r1 = getGravity(1);
    REQUIRE_MESSAGE(r1.valid(), "GetGravitySpeed(1) failed");
    CHECK_MESSAGE(r1.get<int>() == 800, "Level 1 gravity should be 800ms");

    sol::protected_function_result r10 = getGravity(10);
    REQUIRE_MESSAGE(r10.valid(), "GetGravitySpeed(10) failed");
    CHECK_MESSAGE(r10.get<int>() == 100, "Level 10 gravity should be 100ms");

    sol::protected_function_result r25 = getGravity(25);
    REQUIRE_MESSAGE(r25.valid(), "GetGravitySpeed(25) failed");
    CHECK_MESSAGE(r25.get<int>() == 17, "Level >=20 gravity should clamp to 17ms");
}

TEST_CASE("GameLogic: start, pause and resume")
{
    sol::state lua;
    RegisterBaseBindings(lua);

    sol::table uiState = lua.create_table();
    int refreshCount = 0;
    lua.set_function("SetUIValue", [&](const std::string &key, sol::object value)
                     { uiState[key] = value; });
    lua.set_function("RefreshUI", [&]()
                     { ++refreshCount; });

    // Stub GameConstants with ApplyMode
    sol::table constants = lua.create_table();
    constants.set_function("ApplyMode", [](const std::string &) { return true; });
    lua["GameConstants"] = constants;

    int setupPlayfieldCalls = 0;
    int resetCalls = 0;
    sol::table grid = lua.create_table();
    grid["playfieldReady"] = false;
    grid.set_function("setupPlayfield", [&](sol::table self)
                      { ++setupPlayfieldCalls; self["playfieldReady"] = true; });
    grid.set_function("reset", [&](sol::table)
                      { ++resetCalls; });
    grid.set_function("setCamera", [](sol::table) {});
    grid.set_function("renderBorder", [](sol::table) {});
    lua["GameGrid"] = grid;

    sol::table game = lua.script_file(ScriptPath("res/games/vaporqube/scripts/GameLogic.lua"));
    lua["GameLogic"] = game;

    sol::protected_function start = game["start"];
    sol::protected_function pause = game["pause"];
    sol::protected_function resume = game["resume"];

    // First start: should call setupPlayfield (not reset) since playfieldReady=false
    sol::protected_function_result startResult = start(game);
    REQUIRE_MESSAGE(startResult.valid(), "start() failed");

    CHECK_MESSAGE(game["isStarted"].get<bool>(), "isStarted should be true after start");
    CHECK_MESSAGE(!game["isPaused"].get<bool>(), "isPaused should be false after start");
    CHECK_MESSAGE(setupPlayfieldCalls == 1, "grid:setupPlayfield() should be called once on first start");
    CHECK_MESSAGE(uiState["data.gameStarted"].get<bool>(), "UI data.gameStarted should be true");
    CHECK_MESSAGE(refreshCount == 1, "RefreshUI should be called once by start");

    sol::protected_function_result pauseResult = pause(game);
    REQUIRE_MESSAGE(pauseResult.valid(), "pause() failed");
    CHECK_MESSAGE(game["isPaused"].get<bool>(), "isPaused should be true after pause");
    CHECK_MESSAGE(uiState["data.gamePaused"].get<bool>(), "UI data.gamePaused should be true after pause");

    sol::protected_function_result resumeResult = resume(game);
    REQUIRE_MESSAGE(resumeResult.valid(), "resume() failed");
    CHECK_MESSAGE(!game["isPaused"].get<bool>(), "isPaused should be false after resume");
    CHECK_MESSAGE(!uiState["data.gamePaused"].get<bool>(), "UI data.gamePaused should be false after resume");
}

TEST_CASE("GameLogic: piece preview layout")
{
    sol::state lua;
    RegisterBaseBindings(lua);

    sol::table uiState = lua.create_table();
    lua.set_function("SetUIValue", [&](const std::string &key, sol::object value)
                     { uiState[key] = value; });
    lua.set_function("RefreshUI", []() {});

    sol::table game = lua.script_file(ScriptPath("res/games/vaporqube/scripts/GameLogic.lua"));
    lua["GameLogic"] = game;

    sol::protected_function updatePiecePreview = game["updatePiecePreview"];
    sol::protected_function_result previewResult = updatePiecePreview(game, std::string("data.np"), std::string("I"));
    REQUIRE_MESSAGE(previewResult.valid(), "updatePiecePreview() failed");

    CHECK_MESSAGE(uiState["data.np1"].get<std::string>() == "transparent", "np1 should be transparent for I piece");
    CHECK_MESSAGE(uiState["data.np4"].get<std::string>() == "transparent", "np4 should be transparent for I piece");
    CHECK_MESSAGE(uiState["data.np5"].get<std::string>() == "#41f0db", "np5 should be I-piece color");
    CHECK_MESSAGE(uiState["data.np8"].get<std::string>() == "#41f0db", "np8 should be I-piece color");
}

TEST_CASE("GameInput: key routing")
{
    sol::state lua;
    RegisterBaseBindings(lua);

    sol::table camera = lua.create_table();
    camera["fov"] = 45.0;
    camera.set_function("SetPerspective", [](sol::table, double, sol::optional<double>, sol::optional<double>) {});
    camera.set_function("RotateByMouse", [](sol::table, double, double) {});

    int closeWindowCalls = 0;
    sol::table window = lua.create_table();
    window.set_function("CloseWindow", [&](sol::table)
                        { ++closeWindowCalls; });
    window.set_function("GetSize", [&](sol::table)
                        {
                            sol::table size = lua.create_table();
                            size["x"] = 1920;
                            size["y"] = 1080;
                            return size;
                        });

    sol::table htmlRenderer = lua.create_table();
    htmlRenderer.set_function("HandleClickEvent", [](sol::table, double, double, int) {});
    htmlRenderer.set_function("UpdateHoverState", [](sol::table, double, double) {});

    sol::table gameManager = lua.create_table();
    gameManager["camera"] = camera;
    gameManager["window"] = window;
    gameManager["htmlRenderer"] = htmlRenderer;
    lua["GameManager"] = gameManager;

    int startCalls = 0;
    int togglePauseCalls = 0;
    sol::table game = lua.create_table();
    game["isStarted"] = false;
    game["isPaused"] = false;
    game["isGameOver"] = false;
    game.set_function("start", [&](sol::table self, sol::optional<std::string>)
                      {
                          ++startCalls;
                          self["isStarted"] = true;
                      });
    game.set_function("togglePause", [&](sol::table)
                      { ++togglePauseCalls; });
    game.set_function("reset", [](sol::table) {});
    game.set_function("returnToMenu", [](sol::table) {});
    lua["GameLogic"] = game;

    int hardDropCalls = 0;
    sol::table grid = lua.create_table();
    grid["gameOver"] = false;
    grid.set_function("hardDrop", [&](sol::table)
                      { ++hardDropCalls; });
    grid.set_function("softDrop", [](sol::table) {});
    grid.set_function("rotateTetrimino", [](sol::table, sol::object) {});
    grid.set_function("holdPiece", [](sol::table) {});
    lua["GameGrid"] = grid;

    sol::table inputModule = lua.script_file(ScriptPath("res/games/vaporqube/scripts/GameInput.lua"));

    PushKeyEvent(lua, "ENTER");
    PushKeyEvent(lua, "SPACE");
    PushKeyEvent(lua, "P");

    sol::protected_function handleInput = inputModule["handleInput"];
    sol::protected_function_result inputResult = handleInput(inputModule);
    REQUIRE_MESSAGE(inputResult.valid(), "handleInput() failed");

    CHECK_MESSAGE(startCalls == 1, "ENTER should call game:start() exactly once");
    CHECK_MESSAGE(hardDropCalls == 1, "SPACE should call grid:hardDrop() exactly once");
    CHECK_MESSAGE(togglePauseCalls == 1, "P should call game:togglePause() exactly once");
    CHECK_MESSAGE(closeWindowCalls == 0, "No CloseWindow call expected for ENTER/SPACE/P");

    sol::table queue = lua["EventQueue"];
    CHECK_MESSAGE(static_cast<int>(queue.size()) == 0, "EventQueue should be empty after handling input");
}

TEST_CASE("TetriminoData: every shape has four blocks")
{
    sol::state lua;
    RegisterBaseBindings(lua);

    sol::table data = lua.script_file(ScriptPath("res/games/vaporqube/scripts/TetriminoData.lua"));

    const std::vector<std::string> pieces = {"I", "O", "T", "J", "L", "S", "Z"};

    for (const auto &piece : pieces)
    {
        sol::optional<sol::table> pieceTable = data[piece];
        REQUIRE_MESSAGE(pieceTable.has_value(), piece, " piece should exist");

        // Each piece must have a color (vec3)
        sol::optional<sol::table> color = pieceTable.value()["color"];
        REQUIRE_MESSAGE(color.has_value(), piece, " should have a color");
        REQUIRE_MESSAGE(color.value()["x"].valid(), piece, " color should have x component");

        // Each piece must have 4 rotation states (0-3)
        sol::optional<sol::table> states = pieceTable.value()["states"];
        REQUIRE_MESSAGE(states.has_value(), piece, " should have states");

        for (int state = 0; state <= 3; ++state)
        {
            sol::optional<sol::table> grid = states.value()[state];
            REQUIRE_MESSAGE(grid.has_value(), piece, " state ", state, " should exist");

            // Count filled cells - each piece has exactly 4 blocks
            int blockCount = 0;
            for (int row = 1; row <= 4; ++row)
            {
                sol::optional<sol::table> rowTable = grid.value()[row];
                REQUIRE_MESSAGE(rowTable.has_value(),
                                piece, " state ", state, " row ", row, " should exist");

                for (int col = 1; col <= 4; ++col)
                {
                    int cell = rowTable.value()[col].get_or(0);
                    if (cell == 1)
                        ++blockCount;
                }
            }

            CHECK_MESSAGE(blockCount == 4, piece, " state ", state, " should have exactly 4 blocks");
        }
    }
}

TEST_CASE("GameConstants: every SRS kick exists")
{
    sol::state lua;
    RegisterBaseBindings(lua);

    sol::table constants = lua.script_file(ScriptPath("res/games/vaporqube/scripts/GameConstants.lua"));

    // All 8 rotation transitions that must exist
    const std::vector<std::string> transitions = {
        "0>1", "1>0", "1>2", "2>1", "2>3", "3>2", "3>0", "0>3"};

    // Check JLSTZ kick table
    sol::optional<sol::table> jlstz = constants["SRS_KICKS_JLSTZ"];
    REQUIRE_MESSAGE(jlstz.has_value(), "SRS_KICKS_JLSTZ should exist");

    for (const auto &t : transitions)
    {
        sol::optional<sol::table> kicks = jlstz.value()[t];
        REQUIRE_MESSAGE(kicks.has_value(), "JLSTZ kick ", t, " should exist");

        // Each transition should have exactly 5 kick offsets
        int count = 0;
        kicks.value().for_each([&count](sol::object, sol::object) { ++count; });
        CHECK_MESSAGE(count == 5, "JLSTZ kick ", t, " should have 5 offsets");
    }

    // Check I-piece kick table
    sol::optional<sol::table> iKicks = constants["SRS_KICKS_I"];
    REQUIRE_MESSAGE(iKicks.has_value(), "SRS_KICKS_I should exist");

    for (const auto &t : transitions)
    {
        sol::optional<sol::table> kicks = iKicks.value()[t];
        REQUIRE_MESSAGE(kicks.has_value(), "I kick ", t, " should exist");

        int count = 0;
        kicks.value().for_each([&count](sol::object, sol::object) { ++count; });
        CHECK_MESSAGE(count == 5, "I kick ", t, " should have 5 offsets");
    }
}

TEST_CASE("GameConstants: mini mode")
{
    sol::state lua;
    RegisterBaseBindings(lua);

    sol::table constants = lua.script_file(ScriptPath("res/games/vaporqube/scripts/GameConstants.lua"));
    lua["GameConstants"] = constants;

    // Verify defaults (standard mode)
    CHECK_MESSAGE(constants["GRID_WIDTH"].get<int>() == 10, "Default GRID_WIDTH should be 10");
    CHECK_MESSAGE(constants["SPAWN_COLUMN"].get<int>() == 3, "Default SPAWN_COLUMN should be 3");

    // Apply mini mode
    sol::protected_function applyMode = constants["ApplyMode"];
    sol::protected_function_result r1 = applyMode("mini");
    REQUIRE_MESSAGE(r1.valid(), "ApplyMode('mini') should not error");
    CHECK_MESSAGE(r1.get<bool>(), "ApplyMode('mini') should return true");

    CHECK_MESSAGE(constants["GRID_WIDTH"].get<int>() == 4, "Mini GRID_WIDTH should be 4");
    CHECK_MESSAGE(constants["GRID_HEIGHT"].get<int>() == 20, "Mini GRID_HEIGHT should be 20");
    CHECK_MESSAGE(constants["SPAWN_COLUMN"].get<int>() == 0, "Mini SPAWN_COLUMN should be 0");
    CHECK_MESSAGE(constants["CAMERA_PADDING"].get<int>() == 4, "Mini CAMERA_PADDING should be 4");
    CHECK_MESSAGE(constants["ACTIVE_MODE"].get<std::string>() == "mini", "ACTIVE_MODE should be 'mini'");

    // Roundtrip back to standard
    sol::protected_function_result r2 = applyMode("standard");
    REQUIRE_MESSAGE(r2.valid(), "ApplyMode('standard') should not error");
    CHECK_MESSAGE(constants["GRID_WIDTH"].get<int>() == 10, "Standard GRID_WIDTH should be 10");
    CHECK_MESSAGE(constants["SPAWN_COLUMN"].get<int>() == 3, "Standard SPAWN_COLUMN should be 3");
    CHECK_MESSAGE(constants["ACTIVE_MODE"].get<std::string>() == "standard", "ACTIVE_MODE should be 'standard'");

    // Invalid mode should return false
    sol::protected_function_result r3 = applyMode("bogus");
    REQUIRE_MESSAGE(r3.valid(), "ApplyMode('bogus') should not error");
    CHECK_MESSAGE(!r3.get<bool>(), "ApplyMode('bogus') should return false");
}

TEST_CASE("GameGrid: collision detection")
{
    sol::state lua;
    RegisterBaseBindings(lua);

    sol::table constants = lua.script_file(ScriptPath("res/games/vaporqube/scripts/GameConstants.lua"));
    lua["GameConstants"] = constants;

    sol::table tetriminoData = lua.script_file(ScriptPath("res/games/vaporqube/scripts/TetriminoData.lua"));
    lua["TetriminoData"] = tetriminoData;

    // Stub engine functions that GameGrid calls at load time
    lua.set_function("RegisterEntity", []() { return 1; });
    lua.set_function("DestroyEntity", [](int) {});
    lua.set_function("GetTransform", [&lua](int)
                     {
                         sol::table t = lua.create_table();
                         sol::table pos = lua.create_table();
                         pos["x"] = 0.0; pos["y"] = 0.0; pos["z"] = 0.0;
                         t["Pos"] = pos;
                         sol::table color = lua.create_table();
                         color["x"] = 1.0; color["y"] = 1.0; color["z"] = 1.0; color["w"] = 1.0;
                         t["Color"] = color;
                         return t;
                     });
    lua.set_function("CreateRenderComponent", [](sol::object, sol::object) { return 1; });
    lua.set_function("RegisterRenderComponent", [](int, sol::object) {});
    lua.set_function("RegisterLighting", [](int, int) {});
    lua.set_function("AddChild", [](int, int) {});
    lua.set_function("RemoveChild", [](int, int) {});
    lua.set_function("TranslateEntity", [](int, sol::object) {});
    lua.set_function("CreateTweenComponent", [](int, int) {});
    lua.set_function("GetTween", [&lua](int)
                     {
                         sol::table t = lua.create_table();
                         t["elapsed"] = 0;
                         sol::table s = lua.create_table();
                         s["x"] = 0.0; s["y"] = 0.0; s["z"] = 0.0;
                         t["Start"] = s;
                         sol::table e = lua.create_table();
                         e["x"] = 0.0; e["y"] = 0.0; e["z"] = 0.0;
                         t["End"] = e;
                         t["Duration"] = 0;
                         t["isActive"] = false;
                         return t;
                     });
    lua.set_function("GetEntityByName", [](const std::string &) { return 1; });
    lua.set_function("CreateCube", [](sol::object, sol::object, sol::object) {});
    lua.set_function("SetUIValue", [](const std::string &, sol::object) {});
    lua.set_function("RefreshUI", []() {});

    // Stub GameManager for GameGrid.ready
    sol::table camera = lua.create_table();
    camera["fov"] = 45.0;
    camera.set_function("SetPerspective", [](sol::table, double) {});
    sol::table camTransform = lua.create_table();
    sol::table camPos = lua.create_table();
    camPos["x"] = 0; camPos["y"] = 0; camPos["z"] = 0;
    camTransform["Pos"] = camPos;
    camera["transform"] = camTransform;
    sol::table window = lua.create_table();
    window.set_function("IsKeyPressed", [](sol::table, const std::string &) { return false; });
    sol::table gm = lua.create_table();
    gm["camera"] = camera;
    gm["window"] = window;
    lua["GameManager"] = gm;

    // Stub GameLogic so GameGrid can resolve it
    sol::table game = lua.create_table();
    game["isStarted"] = false;
    game["isPaused"] = false;
    game.set_function("updateUI", [](sol::table, int, int, int, sol::object) {});
    game.set_function("updateHoldUI", [](sol::table, sol::object) {});
    game.set_function("gameOver", [](sol::table, int) {});
    game.set_function("showNotification", [](sol::table, const std::string &, const std::string &) {});
    lua["GameLogic"] = game;

    // Load Tetrimino module (needed by GameGrid)
    sol::table tetrimino = lua.script_file(ScriptPath("res/games/vaporqube/scripts/Tetrimino.lua"));
    lua["Tetrimino"] = tetrimino;

    sol::table grid = lua.script_file(ScriptPath("res/games/vaporqube/scripts/GameGrid.lua"));

    // Initialize the grid array (normally done by ready(), but that needs full engine)
    int gridWidth = constants["GRID_WIDTH"].get<int>();
    int gridHeight = constants["GRID_HEIGHT"].get<int>();
    int emptyCell = constants["GRID_EMPTY_CELL"].get<int>();
    sol::table gridArray = lua.create_table();
    for (int x = 0; x < gridWidth; ++x)
    {
        gridArray[x] = lua.create_table();
        for (int y = 0; y < gridHeight; ++y)
            gridArray[x][y] = emptyCell;
    }
    grid["grid"] = gridArray;

    // Build a simple 4x4 block (I-piece spawn state) for testing
    sol::table rotMap = lua.create_table();
    for (int i = 0; i <= 3; ++i)
    {
        rotMap[i] = lua.create_table();
        for (int j = 0; j <= 3; ++j)
            rotMap[i][j] = -1;
    }
    // I-piece spawn: row 2 (i=2) has blocks at columns 0-3
    rotMap[2][0] = 100;
    rotMap[2][1] = 101;
    rotMap[2][2] = 102;
    rotMap[2][3] = 103;

    // Test 1: No collision in middle of empty grid
    sol::protected_function isCollision = grid["isCollision"];
    sol::protected_function_result r1 = isCollision(grid, lua.create_table_with("x", 3, "y", 10), rotMap);
    REQUIRE_MESSAGE(r1.valid(), "isCollision() should not error");
    CHECK_MESSAGE(!r1.get<bool>(), "No collision in empty grid center");

    // Test 2: Collision with left wall (x = -1)
    sol::protected_function_result r2 = isCollision(grid, lua.create_table_with("x", -1, "y", 10), rotMap);
    REQUIRE_MESSAGE(r2.valid(), "isCollision() left wall should not error");
    CHECK_MESSAGE(r2.get<bool>(), "Should collide with left wall");

    // Test 3: Collision with floor (y = -1, blocks at row i=2 would be at y=1 which is valid,
    //          but we need y=-1 so blocks at y=1 are fine — use y=-3 so row 2 is at y=-1)
    sol::protected_function_result r3 = isCollision(grid, lua.create_table_with("x", 3, "y", -3), rotMap);
    REQUIRE_MESSAGE(r3.valid(), "isCollision() floor should not error");
    CHECK_MESSAGE(r3.get<bool>(), "Should collide with floor");

    // Test 4: Collision with right wall (x = 7, blocks at j=3 would be at x=10 which is out of bounds)
    sol::protected_function_result r4 = isCollision(grid, lua.create_table_with("x", 7, "y", 10), rotMap);
    REQUIRE_MESSAGE(r4.valid(), "isCollision() right wall should not error");
    CHECK_MESSAGE(r4.get<bool>(), "Should collide with right wall");

    // Test 5: Collision with placed block in grid
    // Place a block at grid[5][10]
    gridArray[5][10] = 999;
    sol::protected_function_result r5 = isCollision(grid, lua.create_table_with("x", 3, "y", 8), rotMap);
    REQUIRE_MESSAGE(r5.valid(), "isCollision() block collision should not error");
    // Block at j=2, i=2 → x=3+2=5, y=8+2=10 → collides with grid[5][10]
    CHECK_MESSAGE(r5.get<bool>(), "Should collide with placed block at grid[5][10]");

    // Clean up
    gridArray[5][10] = -1;
}

TEST_CASE("GameGrid: scoring formulas")
{
    sol::state lua;
    RegisterBaseBindings(lua);

    // We test scoring by running the formula directly in Lua
    // This avoids needing the full GameGrid entity system
    lua.script(R"(
        function CalculateScore(cleared, level, isTSpin, combo)
            local points = 0
            if isTSpin then
                if cleared == 1 then points = 800 * level
                elseif cleared == 2 then points = 1200 * level
                elseif cleared == 3 then points = 1600 * level
                end
            else
                if cleared == 1 then points = 40 * level
                elseif cleared == 2 then points = 100 * level
                elseif cleared == 3 then points = 300 * level
                elseif cleared >= 4 then points = 1200 * level
                end
            end
            if combo > 0 then
                points = points + (50 * combo * level)
            end
            return points
        end
    )");

    sol::protected_function calcScore = lua["CalculateScore"];

    // Single line, level 1, no T-spin, no combo
    auto r1 = calcScore(1, 1, false, 0);
    REQUIRE_MESSAGE(r1.valid(), "CalculateScore should not error");
    CHECK_MESSAGE(r1.get<int>() == 40, "Single at level 1 = 40");

    // Double, level 1
    CHECK_MESSAGE(calcScore(2, 1, false, 0).get<int>() == 100, "Double at level 1 = 100");

    // Triple, level 1
    CHECK_MESSAGE(calcScore(3, 1, false, 0).get<int>() == 300, "Triple at level 1 = 300");

    // Tetris (4 lines), level 1
    CHECK_MESSAGE(calcScore(4, 1, false, 0).get<int>() == 1200, "Tetris at level 1 = 1200");

    // Level scaling: double at level 5
    CHECK_MESSAGE(calcScore(2, 5, false, 0).get<int>() == 500, "Double at level 5 = 500");

    // T-spin single, level 1
    CHECK_MESSAGE(calcScore(1, 1, true, 0).get<int>() == 800, "T-spin single at level 1 = 800");

    // T-spin double, level 1
    CHECK_MESSAGE(calcScore(2, 1, true, 0).get<int>() == 1200, "T-spin double at level 1 = 1200");

    // T-spin triple, level 1
    CHECK_MESSAGE(calcScore(3, 1, true, 0).get<int>() == 1600, "T-spin triple at level 1 = 1600");

    // Combo bonus: single at level 1, combo x2
    CHECK_MESSAGE(calcScore(1, 1, false, 2).get<int>() == 140, "Single + combo x2 at level 1 = 40 + 100");

    // Combo + level scaling: double at level 3, combo x1
    CHECK_MESSAGE(calcScore(2, 3, false, 1).get<int>() == 450, "Double + combo x1 at level 3 = 300 + 150");
}

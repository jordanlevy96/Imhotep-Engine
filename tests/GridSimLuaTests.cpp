/**
 * @file GridSimLuaTests.cpp
 * @brief Machine files and the GridSim type for scripts
 */

#include "gridsim/GridSimLua.h"

#include <doctest/doctest.h>

#include <string>

using namespace imhotep::gridsim;

namespace
{
    const char *Machines = R"(
        machines = {
            items = { "stone", "brick", "wall" },
            recipes = {
                { name = "brick", takes = { stone = 2 }, gives = { brick = 1 }, seconds = 0.5 },
                { name = "wall", takes = { brick = 3, stone = 1 }, gives = { wall = 1 }, seconds = 1, game = { a = 1 } },
            },
            pieces = {
                { name = "belt", kind = "belt", speed = 6 },
                { name = "miner", kind = "miner", size = {2, 2}, seconds = 0.5, outlet = {0, -1}, game = { price = 5 } },
                { name = "chest", kind = "chest", capacity = 20 },
                { name = "mason", kind = "maker", size = {2, 1}, recipes = { "brick", "wall" }, holds = 4 },
                { name = "arm", kind = "arm", seconds = 0.5 },
            },
        }
    )";

    struct LuaGrid
    {
        sol::state lua;

        LuaGrid()
        {
            lua.open_libraries(sol::lib::base, sol::lib::string, sol::lib::math);
            RegisterGridSim(lua);
            lua.script(Machines);
            lua["GridBuilder"] =
                lua.script_file(IMHOTEP_SOURCE_DIR "/res/scripts/grid/GridBuilder.lua").get<sol::table>();
        }

        /// The error a script ends with, or an empty string.
        std::string Error(const std::string &script)
        {
            const auto result = lua.safe_script(script, sol::script_pass_on_error);
            return result.valid() ? "" : sol::error(result).what();
        }
    };

    std::string MistakeIn(const std::string &file)
    {
        sol::state lua;
        Catalog catalog;
        std::string error;
        const sol::table table = lua.script("return " + file);
        return ReadMachines(table, catalog, error) ? "" : error;
    }
} // namespace

TEST_CASE("Machine files: give the types their numbers")
{
    LuaGrid grid;
    Catalog catalog;
    std::string error;
    REQUIRE_MESSAGE(ReadMachines(grid.lua["machines"], catalog, error), error);
    CHECK(catalog.FindItem("stone") == 1);
    CHECK_MESSAGE(catalog.FindPiece("miner") == 2, "in the order of the file");
    const PieceType &miner = catalog.Piece(2);
    CHECK(miner.width == 2);
    CHECK(miner.mineSteps == 30);
    CHECK(miner.outlet == TilePos{0, -1});
    CHECK(catalog.Piece(1).beltSpeed == 6);
    CHECK(catalog.Piece(3).capacity == 20);
    CHECK(catalog.FindRecipe("wall") == 2);
    const Recipe &wall = catalog.GetRecipe(2);
    CHECK(wall.steps == 60);
    REQUIRE(wall.takes.size() == 2);
    CHECK_MESSAGE(wall.takes[0].item == 1, "in the order of the items, however Lua gives them");
    CHECK(wall.takes[1].count == 3);
    CHECK(catalog.Piece(4).recipes == std::vector<RecipeID>{1, 2});
    CHECK(catalog.Piece(4).holds == 4);
    CHECK(catalog.Piece(5).armSteps == 30);
}

TEST_CASE("Machine files: say which piece and which field is wrong")
{
    const auto has = [](const std::string &text, const char *part)
    {
        return text.find(part) != std::string::npos;
    };
    const std::string speed = MistakeIn("{ pieces = { { name = 'a belt', kind = 'belt', sped = 6 } } }");
    CHECK_MESSAGE(has(speed, "'a belt' has an unknown field: sped"), speed);
    CHECK_MESSAGE(has(speed, "name, kind, speed"), "says what it can have");
    CHECK(has(MistakeIn("{ pieces = { { name = 'a belt', kind = 'belt' } } }"), "'a belt': speed"));
    CHECK(has(MistakeIn("{ pieces = { { name = 'a belt', kind = 'belt', speed = 7 } } }"), "divides 60"));
    CHECK(has(MistakeIn("{ pieces = { { name = 'x', kind = 'oven' } } }"),
              "belt, miner, chest, maker or arm, not 'oven'"));
    CHECK(has(MistakeIn("{ pieces = { { kind = 'belt' } } }"), "the name of piece 1"));
    CHECK(has(MistakeIn("{ pieces = { 5 } }"), "piece 1 must be a table"));
    CHECK(has(MistakeIn("{ items = { 'a', 'a' } }"), "already an item called 'a'"));
    CHECK(has(MistakeIn("{ items = 'a' }"), "items must be a list"));
    CHECK(has(MistakeIn("{ peices = {} }"), "unknown field: peices"));
    CHECK(has(MistakeIn("{ pieces = { { name = 'm', kind = 'miner', seconds = 0, outlet = {0, -1} } } }"),
              "more than 0"));
    CHECK(has(MistakeIn("{ pieces = { { name = 'm', kind = 'miner', seconds = 1, outlet = {0} } } }"), "two numbers"));
    CHECK(has(MistakeIn("{ pieces = { { name = 'm', kind = 'miner', seconds = 1, outlet = {5, 5} } } }"), "beside it"));

    const auto inRecipe = [](const std::string &fields)
    {
        return MistakeIn("{ items = { 'a' }, recipes = { { name = 'r', " + fields + " } } }");
    };
    CHECK(inRecipe("takes = { a = 1 }, gives = { a = 2 }, seconds = 1") == "");
    CHECK(has(inRecipe("takes = { b = 1 }, gives = { a = 2 }, seconds = 1"), "takes: there is no item called 'b'"));
    CHECK(has(inRecipe("takes = { a = 0 }, gives = { a = 2 }, seconds = 1"), "from 1 to"));
    CHECK(has(inRecipe("takes = { a = -1 }, gives = { a = 2 }, seconds = 1"), "from 1 to"));
    CHECK(has(inRecipe("takes = { a = 1.5 }, gives = { a = 2 }, seconds = 1"), "whole number"));
    CHECK(has(inRecipe("takes = { 'a' }, gives = { a = 2 }, seconds = 1"), "an item's name"));
    CHECK(has(inRecipe("gives = { a = 2 }, seconds = 1"), "takes must be items with their numbers"));
    CHECK(has(inRecipe("takes = { a = 1 }, gives = { a = 2 }"), "seconds must be a number"));
    CHECK(has(inRecipe("takes = { a = 1 }, gives = { a = 2 }, second = 1"), "unknown field: second"));
    CHECK(has(MistakeIn("{ pieces = { { name = 'm', kind = 'maker', recipes = { 'r' } } } }"), "no recipe called 'r'"));
    CHECK(has(MistakeIn("{ pieces = { { name = 'm', kind = 'maker' } } }"), "at least one recipe"));
    CHECK(has(MistakeIn("{ pieces = { { name = 'a', kind = 'arm' } } }"), "'a': seconds"));
}

TEST_CASE("GridSim in Lua: a chain of a miner, an arm and makers")
{
    LuaGrid grid;
    const std::string error = grid.Error(R"(
        local grid = GridSim.new(machines, 20, 20)
        assert(grid:KindOf("mason") == "maker" and grid:KindOf("arm") == "arm")
        grid:SetDeposit(4, 10, "stone")
        grid:Place("miner", 4, 10)
        grid:Place("mason", 4, 9)
        assert(grid:GetMaker(4, 9) == "no recipe" and select(3, grid:GetMaker(4, 9)) == nil)
        assert(grid:SetRecipe(5, 9, "brick"))
        grid:Place("arm", 4, 8)
        grid:Place("chest", 4, 7)
        for step = 1, 600 do grid:Step() end
        local bricks = grid:Contents(4, 7).brick
        assert(bricks >= 7, bricks)
        local state, progress, recipe = grid:GetMaker(4, 9)
        assert(state == "waiting" or state == "making" and progress > 0)
        assert(recipe == "brick")

        for step = 1, 12000 do grid:Step() end
        assert(grid:Contents(4, 7).brick == 20 and grid:GetMaker(4, 9) == "full")
        local arm, across, item = grid:GetArm(4, 8)
        assert(arm == "blocked" and across == 1 and item == "brick")
        assert(grid:Contents(4, 8).brick == 1 and grid:Contents(4, 9).brick == 4)

        local done, left = grid:SetRecipe(4, 9, "wall")
        assert(done and left.brick == 4 and left.stone == 8)
        assert(grid:PutIn(4, 9, "brick", 50) == 12 and grid:TakeOut(4, 9, "brick", 2) == 2)
        done, left = grid:SetRecipe(4, 9)
        assert(done and left.brick == 10 and grid:GetMaker(4, 9) == "no recipe")
        local why
        done, why = grid:SetRecipe(4, 7, "wall")
        assert(not done and why == "empty")
        assert(grid:GetArm(0, 0) == "waiting" and grid:GetMaker(0, 0) == "no recipe")
    )");
    CHECK_MESSAGE(error == "", error);
    CHECK(grid.Error("GridSim.new(machines, 5, 5):SetRecipe(1, 1, 'gold')").find("no recipe called 'gold'") !=
          std::string::npos);
}

TEST_CASE("GridSim in Lua: builds and runs a line")
{
    LuaGrid grid;
    const std::string error = grid.Error(R"(
        local grid = GridSim.new(machines, 20, 20)
        assert(select(2, grid:GetSize()) == 20)
        grid:SetDeposit(4, 11, "stone", 500)
        assert(grid:Place("miner", 4, 10))
        for x = 4, 9 do
            assert(grid:Place("belt", x, 9, "east"))
        end
        assert(grid:Place("chest", 10, 9))
        for step = 1, 3000 do
            grid:Step()
        end
        assert(grid:Contents(10, 9).stone == 20)
        assert(grid:GetMiner(5, 11) == "blocked")
        local items = grid:ItemsIn(0, 0, 19, 19)
        assert(#items == 22 and items[1].item == "stone" and items[1].y == 9.5 and items[1].x > 9.5)
        assert(grid:GetBelt(9, 9) == "stopped" and grid:GetBelt(4, 9) == "stopped")
        assert(grid:TakeOut(10, 9, "stone", 5) == 5)
        grid:Step()
        assert(grid:GetBelt(9, 9) == "running")

        local miner = grid:At(5, 11)
        assert(miner.name == "miner" and miner.x == 4 and miner.y == 10 and miner.turn == "north")
        assert(grid:At(0, 0) == nil)

        local outX, outY = grid:OutletOf("miner", 4, 10, "north")
        assert(outX == 4 and outY == 9 and grid:OutletOf("belt", 1, 1) == nil)
        outX, outY = grid:OutletOf("miner", 4, 10, "east")
        assert(outX == 6 and outY == 10)

        local item, amount = grid:GetDeposit(4, 11)
        assert(item == "stone" and amount < 500 and amount > 400)
        grid:SetDeposit(4, 11)
        assert(grid:GetDeposit(4, 11) == nil)

        local done, reason = grid:Place("chest", 10, 9)
        assert(not done and reason == "occupied")
        assert(select(2, grid:CanPlace("miner", 19, 0)) == "off the grid")
        assert(grid:Turn(4, 10, "west"))
        local removed, left = grid:Remove(10, 9)
        assert(removed and left.stone == 16)
        assert(grid:PutIn(10, 9, "stone", 1) == 0)
    )");
    CHECK_MESSAGE(error == "", error);
}

TEST_CASE("GridSim in Lua: saves to a string and loads from it")
{
    LuaGrid grid;
    const std::string error = grid.Error(R"(
        local grid = GridSim.new(machines, 20, 20)
        grid:SetDeposit(4, 11, "stone")
        grid:Place("miner", 4, 10)
        grid:Place("chest", 4, 9)
        for step = 1, 100 do grid:Step() end
        local saved = grid:Save()
        local loaded = assert(GridSim.load(machines, saved))
        for step = 1, 100 do grid:Step() loaded:Step() end
        assert(loaded:Contents(4, 9).stone == grid:Contents(4, 9).stone)
        assert(loaded:Save() == grid:Save() and loaded:Save() ~= saved)

        local none, reason = GridSim.load(machines, "nonsense")
        assert(none == nil and reason == "this isn't a saved grid")
        none, reason = GridSim.load({ items = { "stone" } }, saved)
        assert(none == nil and reason:find("'miner'"))
    )");
    CHECK_MESSAGE(error == "", error);
}

TEST_CASE("GridSim in Lua: types can come from several files, and there can be several grids")
{
    LuaGrid grid;
    const std::string error = grid.Error(R"(
        local more = { items = { "clay" }, pieces = { { name = "crate", kind = "chest", capacity = 5 } } }
        local first = GridSim.new({ machines, more }, 8, 8)
        local second = GridSim.new({ machines, more }, 8, 8)
        first:Place("crate", 1, 1)
        assert(first:PutIn(1, 1, "clay", 9) == 5)
        assert(second:At(1, 1) == nil)
    )");
    CHECK_MESSAGE(error == "", error);
}

TEST_CASE("GridSim in Lua: a wrong call is a Lua error, not a crash")
{
    LuaGrid grid;
    const auto has = [&grid](const std::string &call, const char *part)
    {
        const std::string error = grid.Error("local grid = GridSim.new(machines, 20, 20)\n" + call);
        CAPTURE(error);
        return error.find(part) != std::string::npos;
    };
    CHECK(has("grid.Step()", "with a colon"));
    CHECK(has("grid.Place('belt', 1, 1)", "with a colon"));
    CHECK(has("grid:Place('bolt', 1, 1)", "no piece called 'bolt'"));
    CHECK(has("grid:Place('belt', 1.5, 1)", "x must be a whole number"));
    CHECK(has("grid:Place('belt', 1)", "y must be a whole number"));
    CHECK(has("grid:Place('belt', 1, 1, 'up')", "north, east, south or west"));
    CHECK(has("grid:Place()", "a piece's name"));
    CHECK(has("grid:SetDeposit(1, 1, 'gold')", "no item called 'gold'"));
    CHECK(has("grid:TakeOut(1, 1, 'stone', -1)", "can't be negative"));
    CHECK(has("GridSim.new(nil, 5, 5)", "machine file"));
    CHECK(has("GridSim.new(machines, 0, 5)", "from 1 to 20000"));
    CHECK(has("GridSim.new({ pieces = { { name = 'x' } } }, 5, 5)", "'x': kind"));
}

TEST_CASE("GridWalker in Lua: walks at its speed and bumps into machines")
{
    LuaGrid grid;
    const std::string error = grid.Error(R"(
        local grid = GridSim.new(machines, 20, 20)
        local walker = GridWalker.new(2.5, 2.5, 0.6)
        for step = 1, 60 do assert(walker:Walk(grid, 1, 0, 4)) end
        assert(walker:GetPosition() == 6.5)
        assert(not walker:Walk(grid, 0, 0, 4))
        grid:Place("chest", 8, 2)
        for step = 1, 60 do walker:Walk(grid, 1, 0, 4) end
        assert(math.abs(walker:GetPosition() - 7.7) < 0.001)
        assert(walker:Reaches(8, 2, 1, 1, 0.5) and not walker:Reaches(12, 2, 1, 1, 3))
        assert(grid:IsInTheWay(8, 2) and not grid:IsInTheWay(7, 2))
        local x, y = walker:GetPosition()
        local copy = GridWalker.new(x, y, 0.6)
        assert(copy:GetPosition() == x)
    )");
    CHECK_MESSAGE(error == "", error);
    CHECK(grid.Error("GridWalker.new(1, 1, 0)").find("the size") != std::string::npos);
    CHECK(grid.Error("GridWalker.new(1, 1, 1).Walk()").find("with a colon") != std::string::npos);
    CHECK(grid.Error("GridWalker.new(1, 1, 1):Walk(nil, 1, 1, 1)").find("GridSim") != std::string::npos);
}

TEST_CASE("GridRoutes in Lua: a walker finds its way around machines, and goes on with a saved route")
{
    LuaGrid grid;
    const std::string error = grid.Error(R"(
        local grid = GridSim.new(machines, 20, 20)
        for y = 0, 9 do grid:Place("chest", 8, y) end
        grid:Place("mason", 12, 3)
        grid:SetRecipe(12, 3, "brick")
        grid:PutIn(8, 0, "brick", 3)
        assert(grid:Offers(8, 0, "brick") == 3 and grid:RoomFor(8, 0, "wall") == 17)
        assert(grid:Offers(12, 3, "stone") == 0 and grid:RoomFor(12, 3, "stone") == 8)

        local routes = GridRoutes.new(grid)
        local walker = GridWalker.new(2.5, 2.5, 0.5)
        local route = routes:Beside(walker, 12, 3, 2, 1)
        local text = route:Pack()
        local copy = GridWalker.new(2.5, 2.5, 0.5)
        local state, x, y
        for step = 1, 200 do
            state, x, y = walker:Follow(grid, route, 3)
            assert(state == "walking", state)
            assert(not grid:IsInTheWay(math.floor(x), math.floor(y)))
        end
        local again = GridRoute.unpack(route:Pack())
        copy:SetPosition(x, y)
        repeat state, x, y = walker:Follow(grid, route, 3) until state ~= "walking"
        local otherState, otherX, otherY
        repeat otherState, otherX, otherY = copy:Follow(grid, again, 3) until otherState ~= "walking"
        assert(state == "there" and otherState == "there" and x == otherX and y == otherY)
        assert(walker:Reaches(12, 3, 2, 1, 0.5))

        local found, atX, atY = routes:BesideItem(walker, "brick")
        assert(found and atX == 8 and atY == 0)
        assert(routes:BesideItem(walker, "wall") == nil)
        assert(routes:Onto(walker, 8, 3) == nil and routes:Onto(walker, 9, 3))
        assert(GridRoute.unpack("nonsense") == nil and text:match("^2,2,%d+$"))
    )");
    CHECK_MESSAGE(error == "", error);
    CHECK(grid.Error("GridRoutes.new(5)").find("with a colon") != std::string::npos);
    CHECK(grid.Error("GridWalker.new(1, 1, 1):Follow(GridSim.new(machines, 5, 5), nil, 1)").find("needs a route") !=
          std::string::npos);
}

TEST_CASE("GridBuilder: belts follow a drag, each turned towards the next")
{
    LuaGrid grid;
    const std::string error = grid.Error(R"(
        local grid = GridSim.new(machines, 20, 20)
        local builder = GridBuilder.new(grid)
        grid:Place("chest", 8, 6)
        builder:pick("belt")
        builder:hover(3.5, 3.2)
        assert(builder:press())
        assert(grid:At(3, 3).turn == "north")
        assert(not builder:press(), "holding still places nothing more")
        builder:hover(6.5, 3.5)     -- a fast mouse skips tiles
        assert(builder:press())
        builder:hover(6.5, 6.5)
        assert(builder:press())
        for _, belt in ipairs({ {3, 3, "east"}, {4, 3, "east"}, {5, 3, "east"}, {6, 3, "south"}, {6, 5, "south"} }) do
            assert(grid:At(belt[1], belt[2]).turn == belt[3], belt[1] .. ", " .. belt[2])
        end
        builder:hover(8.5, 6.5)
        local done, reason = builder:press()
        assert(not done and reason == "occupied")
        assert(grid:At(7, 6).turn == "east" and grid:At(6, 6).turn == "east", "the last belt points at the chest")

        builder:release()
        local edits = builder.edits
        builder:hover(3.5, 3.5)
        builder.turn = "west"
        assert(builder:check(), "a belt can be placed on a belt to turn it")
        assert(builder:press() and grid:At(3, 3).turn == "west" and builder.edits == edits + 1)
    )");
    CHECK_MESSAGE(error == "", error);
}

TEST_CASE("GridBuilder: places, turns and takes away within reach")
{
    LuaGrid grid;
    const std::string error = grid.Error(R"(
        local grid = GridSim.new(machines, 20, 20)
        local walker = GridWalker.new(5.5, 5.5, 0.6)
        local builder = GridBuilder.new(grid, walker, 4)
        local function why()
            return select(2, builder:check())
        end
        assert(why() == "nothing")
        builder:pick("miner")
        assert(why() == "nothing")
        builder:hover(8.0, 8.0)
        assert(select(2, builder:place()) == 7, "the middle of a big piece is at the cursor")
        assert(builder:press() and grid:At(8, 8).name == "miner")
        builder:release()
        builder:hover(5.4, 5.4)
        assert(why() == "someone is there")
        builder:hover(15, 5)
        assert(why() == "too far")
        builder:hover(9, 8)
        assert(why() == "occupied")
        walker:SetPosition(1, 5)
        builder:hover(-1, 5)
        assert(why() == "off the grid")
        walker:SetPosition(5.5, 5.5)

        builder:pick("belt")
        builder:hover(5.4, 5.4)
        assert(builder:check(), "a belt can go under someone")

        builder:pick(nil)
        builder:hover(8.2, 8.2)
        assert(builder:rotate() and grid:At(8, 8).turn == "east")
        assert(builder:rotate(true) and grid:At(8, 8).turn == "north")
        walker:SetPosition(1, 1)
        assert(select(2, builder:remove()) == "too far" and select(2, builder:rotate()) == "too far")
        walker:SetPosition(5.5, 5.5)
        assert(builder:remove() and grid:At(8, 8) == nil)
        assert(select(2, builder:remove()) == "empty")

        grid:Place("chest", 6, 6)
        grid:PutIn(6, 6, "stone", 7)
        builder:hover(6.5, 6.5)
        assert(builder:remove() and builder.left.stone == 7)
    )");
    CHECK_MESSAGE(error == "", error);
}

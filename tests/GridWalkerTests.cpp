/** @file GridWalkerTests.cpp Walking over a grid, bumping into machines, and reach. */

#include "gridsim/GridWalker.h"

#include <doctest/doctest.h>

#include <random>

using namespace imhotep::gridsim;

namespace
{
    constexpr TypeID Belt = 1, Chest = 2;

    GridSim MakeGrid()
    {
        auto catalog = std::make_shared<Catalog>();
        std::string error;
        PieceType belt;
        belt.name = "belt";
        belt.beltSpeed = 6;
        REQUIRE(catalog->AddPiece(belt, error) == Belt);
        PieceType chest;
        chest.name = "chest";
        chest.kind = PieceKind::Chest;
        chest.capacity = 5;
        REQUIRE(catalog->AddPiece(chest, error) == Chest);
        return GridSim(catalog, 10, 10);
    }

    void Put(GridSim &sim, TypeID type, TilePos at)
    {
        std::vector<ItemStack> left;
        REQUIRE(sim.Place(type, at, Direction::North, left) == EditResult::Done);
    }

    /// In the middle of a tile.
    GridWalker On(TilePos tile)
    {
        return {tile.x * TileUnits + 120, tile.y * TileUnits + 120, 120};
    }
} // namespace

TEST_CASE("GridWalker: walks freely, over belts too, and stops at the edge of the grid")
{
    GridSim sim = MakeGrid();
    Put(sim, Belt, {1, 0});
    GridWalker walker = On({0, 0});
    CHECK(walker.Move(sim, 240, 0));
    CHECK(walker.Tile() == TilePos{1, 0});
    CHECK_MESSAGE(walker.Move(sim, -1000, -1000), "as far as it goes");
    CHECK(walker.x == 60);
    CHECK(walker.y == 60);
    CHECK_FALSE(walker.Move(sim, -5, -5));
    walker.Move(sim, 100000, 0);
    CHECK(walker.x == 10 * TileUnits - 60);
}

TEST_CASE("GridWalker: stops right at a machine and slides along it")
{
    GridSim sim = MakeGrid();
    Put(sim, Chest, {3, 2});
    GridWalker walker = On({2, 2});
    walker.Move(sim, 500, 0);
    CHECK_MESSAGE(walker.x == 3 * TileUnits - 60, "touches it, also when a step is longer than the tile");
    CHECK_FALSE(walker.Move(sim, 1, 0));
    CHECK(walker.Move(sim, 10, 10));
    CHECK_MESSAGE(walker.x == 3 * TileUnits - 60, "still at the wall");
    CHECK(walker.y == 2 * TileUnits + 130);

    GridWalker corner = On({2, 1});
    corner.Move(sim, 240, 0);
    corner.Move(sim, 0, 500);
    CHECK_MESSAGE(corner.y == 2 * TileUnits - 60, "from above");
}

TEST_CASE("GridWalker: walks out of a machine that was placed on it, not into another")
{
    GridSim sim = MakeGrid();
    GridWalker walker = On({5, 5});
    Put(sim, Chest, {5, 5});
    Put(sim, Chest, {6, 5});
    CHECK(walker.IsOn({5, 5}));
    walker.Move(sim, 300, 0);
    CHECK_MESSAGE(walker.x == 6 * TileUnits - 60, "not into the next machine");
    walker.Move(sim, -300, 0);
    CHECK(walker.Tile() == TilePos{4, 5});
    CHECK_FALSE(walker.IsOn({5, 5}));
    walker.Move(sim, 500, 0);
    CHECK_MESSAGE(walker.x == 5 * TileUnits - 60, "outside, it is a wall again");
}

TEST_CASE("GridWalker: reach is measured to the nearest point of a machine")
{
    const GridWalker walker = On({5, 5});
    CHECK(walker.Reaches({5, 5}, {1, 1}, 0));
    CHECK(walker.Reaches({7, 5}, {1, 1}, TileUnits + 120));
    CHECK_FALSE(walker.Reaches({7, 5}, {1, 1}, TileUnits + 119));
    CHECK_MESSAGE(walker.Reaches({1, 5}, {3, 3}, TileUnits + 120), "a big one is nearer");
    CHECK_FALSE_MESSAGE(walker.Reaches({7, 7}, {1, 1}, TileUnits + 120), "a corner is farther");
}

TEST_CASE("GridWalker: never ends up in a machine, whatever way it walks")
{
    for (unsigned seed = 1; seed <= 30; ++seed)
    {
        CAPTURE(seed);
        std::mt19937 random(seed);
        GridSim sim = MakeGrid();
        for (int i = 0; i < 35; ++i)
        {
            std::vector<ItemStack> left;
            const TilePos at{static_cast<int>(random() % 10), static_cast<int>(random() % 10)};
            if (at != TilePos{0, 0})
            {
                sim.Place(Chest, at, Direction::North, left);
            }
        }
        GridWalker walker = On({0, 0});
        walker.size = 60 + 2 * static_cast<int>(random() % 80);
        for (int step = 0; step < 2000; ++step)
        {
            walker.Move(sim, static_cast<int>(random() % 141) - 70, static_cast<int>(random() % 141) - 70);
            for (int i = 0; i < 100; ++i)
            {
                const TilePos at{i % 10, i / 10};
                if (sim.At(at) != NoPiece)
                {
                    REQUIRE_FALSE(walker.IsOn(at));
                }
            }
            REQUIRE(walker.x >= walker.size / 2);
            REQUIRE(walker.y >= walker.size / 2);
            REQUIRE(walker.x <= 10 * TileUnits - walker.size / 2);
            REQUIRE(walker.y <= 10 * TileUnits - walker.size / 2);
        }
    }
}

/** @file GridRouteTests.cpp Finding a way around machines, and walking it. */

#include "gridsim/GridRoute.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <map>
#include <random>

using namespace imhotep::gridsim;

namespace
{
    constexpr ItemID Red = 1, Blue = 2;
    constexpr TypeID Belt = 1, Chest = 2, Large = 3;

    GridSim MakeGrid(int side = 12)
    {
        auto catalog = std::make_shared<Catalog>();
        std::string error;
        REQUIRE(catalog->AddItem("red", error) == Red);
        REQUIRE(catalog->AddItem("blue", error) == Blue);
        PieceType belt;
        belt.name = "belt";
        belt.beltSpeed = 6;
        REQUIRE(catalog->AddPiece(belt, error) == Belt);
        PieceType chest;
        chest.name = "chest";
        chest.kind = PieceKind::Chest;
        chest.capacity = 5;
        REQUIRE(catalog->AddPiece(chest, error) == Chest);
        chest.name = "large";
        chest.width = 2;
        chest.height = 2;
        REQUIRE(catalog->AddPiece(chest, error) == Large);
        return GridSim(catalog, side, side);
    }

    void Put(GridSim& sim, TypeID type, TilePos at)
    {
        std::vector<ItemStack> left;
        REQUIRE(sim.Place(type, at, Direction::North, left) == EditResult::Done);
    }

    GridWalker On(TilePos tile)
    {
        return {tile.x * TileUnits + 120, tile.y * TileUnits + 120, 120};
    }

    /// Steps along a route, diagonal ones 14 long and the others 10.
    int LengthOf(const GridRoute& route)
    {
        int length = 0;
        for (std::size_t i = 1; i < route.tiles.size(); ++i)
        {
            const bool straight = route.tiles[i].x == route.tiles[i - 1].x || route.tiles[i].y == route.tiles[i - 1].y;
            length += straight ? 10 : 14;
        }
        return length;
    }
} // namespace

TEST_CASE("RouteFinder: goes around machines, over belts, and not between two that touch at a corner")
{
    GridSim sim = MakeGrid();
    RouteFinder finder(sim);
    const auto open = finder.Onto(sim, {2, 2}, {5, 4});
    REQUIRE(open);
    CHECK(LengthOf(*open) == 2 * 14 + 10);
    CHECK(open->tiles.front() == TilePos{2, 2});
    CHECK(open->tiles.back() == TilePos{5, 4});

    for (int y = 0; y < 11; ++y)
    {
        Put(sim, Chest, {4, y});
    }
    const auto around = finder.Onto(sim, {3, 9}, {5, 9});
    REQUIRE(around);
    CHECK_MESSAGE(LengthOf(*around) == 6 * 10, "through the gap at the south end, not across its corners");

    Put(sim, Belt, {4, 11});
    CHECK_MESSAGE(finder.Onto(sim, {3, 9}, {5, 9}), "over a belt");
    std::vector<ItemStack> left;
    sim.Remove({4, 11}, left);
    Put(sim, Chest, {3, 11});
    CHECK_MESSAGE(!finder.Onto(sim, {3, 9}, {5, 9}), "3,11 and 4,10 touch at a corner");
    CHECK_FALSE(finder.Onto(sim, {3, 9}, {4, 3}));
    CHECK_FALSE(finder.Onto(sim, {3, 9}, {-1, 3}));
    CHECK_FALSE(finder.Onto(sim, {-1, 9}, {3, 3}));
}

TEST_CASE("RouteFinder: ends beside a machine, and is there already when it starts beside it")
{
    GridSim sim = MakeGrid();
    Put(sim, Large, {6, 6});
    RouteFinder finder(sim);
    const auto route = finder.Beside(sim, {2, 7}, {6, 6}, {2, 2});
    REQUIRE(route);
    CHECK(route->tiles.back() == TilePos{5, 7});
    const auto here = finder.Beside(sim, {5, 6}, {6, 6}, {2, 2});
    REQUIRE(here);
    CHECK(here->tiles.size() == 1);
    const auto corner = finder.Beside(sim, {5, 5}, {6, 6}, {2, 2});
    REQUIRE(corner);
    CHECK_MESSAGE(corner->tiles.size() == 2, "a corner isn't beside it");
}

TEST_CASE("RouteFinder: finds the nearest chest with an item by the way to it, not as the crow flies")
{
    GridSim sim = MakeGrid();
    for (int y = 0; y < 10; ++y)
    {
        Put(sim, Chest, {4, y});
    }
    Put(sim, Chest, {5, 2}); // near, but behind the wall
    Put(sim, Chest, {1, 8});
    sim.PutIn({5, 2}, Red, 1);
    sim.PutIn({1, 8}, Red, 1);
    sim.PutIn({1, 8}, Blue, 1);
    RouteFinder finder(sim);
    PieceID found = NoPiece;
    REQUIRE(finder.BesideItem(sim, {3, 2}, Red, found));
    CHECK(found == sim.At({1, 8}));
    sim.TakeOut({1, 8}, Red, 1);
    REQUIRE(finder.BesideItem(sim, {3, 2}, Red, found));
    CHECK(found == sim.At({5, 2}));
    sim.TakeOut({5, 2}, Red, 1);
    CHECK_FALSE(finder.BesideItem(sim, {3, 2}, Red, found));
}

TEST_CASE("RouteFinder: gives up at its limit")
{
    const GridSim sim = MakeGrid(200);
    RouteFinder few(sim, 50);
    PieceID found = NoPiece;
    CHECK_FALSE(few.BesideItem(sim, {100, 100}, Red, found));
    CHECK_MESSAGE(few.Onto(sim, {100, 100}, {130, 100}), "straight ahead it looks only at the tiles on the way");
}

TEST_CASE("RouteFinder: the shortest way, compared with a slow and simple search")
{
    for (unsigned seed = 1; seed <= 60; ++seed)
    {
        CAPTURE(seed);
        std::mt19937 random(seed);
        const auto tile = [&random]
        {
            return TilePos{static_cast<int>(random() % 12), static_cast<int>(random() % 12)};
        };
        GridSim sim = MakeGrid();
        for (int i = 0; i < 45; ++i)
        {
            std::vector<ItemStack> left;
            sim.Place(Chest, tile(), Direction::North, left);
        }
        const TilePos from = tile(), to = tile();
        if (sim.IsInTheWay(from) || sim.IsInTheWay(to))
        {
            continue;
        }
        // Takes every step from every tile until nothing gets shorter.
        std::map<std::pair<int, int>, int> shortest{{{from.x, from.y}, 0}};
        for (bool changed = true; changed;)
        {
            changed = false;
            for (const auto& [at, length] : std::map(shortest))
            {
                for (int i = 0; i < 9; ++i)
                {
                    const int x = i % 3 - 1, y = i / 3 - 1;
                    const TilePos next{at.first + x, at.second + y};
                    if (sim.IsInTheWay(next) || sim.IsInTheWay({next.x, at.second}) ||
                        sim.IsInTheWay({at.first, next.y}))
                    {
                        continue;
                    }
                    const int whole = length + (x != 0 && y != 0 ? 14 : 10);
                    const auto known = shortest.find({next.x, next.y});
                    if ((x != 0 || y != 0) && (known == shortest.end() || known->second > whole))
                    {
                        shortest[{next.x, next.y}] = whole;
                        changed = true;
                    }
                }
            }
        }
        RouteFinder finder(sim);
        finder.Onto(sim, to, from); // What an earlier search left behind must not matter.
        const auto route = finder.Onto(sim, from, to);
        const auto known = shortest.find({to.x, to.y});
        REQUIRE(route.has_value() == (known != shortest.end()));
        if (!route)
        {
            continue;
        }
        CHECK(LengthOf(*route) == known->second);

        // Whoever follows it gets there without bumping into anything, at any speed.
        GridWalker walker = On(from);
        walker.x += static_cast<int>(random() % 120) - 60;
        GridRoute walked = *route;
        const int speed = 5 + static_cast<int>(random() % 400);
        WalkState state = WalkState::Walking;
        for (int step = 0; step < 2000 && state == WalkState::Walking; ++step)
        {
            state = Follow(walker, sim, walked, speed);
        }
        CHECK(state == WalkState::There);
        CHECK(walker.Tile() == to);
        CHECK(walker.x == On(to).x);
    }
}

TEST_CASE("GridRoute: walks at its speed, and stops at what was built in its way")
{
    GridSim sim = MakeGrid();
    RouteFinder finder(sim);
    GridRoute route = *finder.Onto(sim, {1, 1}, {9, 1});
    GridWalker walker = On({1, 1});
    for (int step = 0; step < 10; ++step)
    {
        CHECK(Follow(walker, sim, route, 100) == WalkState::Walking);
    }
    CHECK(walker.x == On({1, 1}).x + 1000);
    Put(sim, Chest, {7, 1});
    WalkState state = WalkState::Walking;
    while (state == WalkState::Walking)
    {
        state = Follow(walker, sim, route, 100);
    }
    CHECK(state == WalkState::Blocked);
    CHECK(walker.Tile() == TilePos{6, 1});
    route = *finder.Onto(sim, walker.Tile(), {9, 1});
    while (state != WalkState::There)
    {
        state = Follow(walker, sim, route, 100);
        REQUIRE(state != WalkState::Blocked);
    }
    CHECK(walker.Tile() == TilePos{9, 1});
}

TEST_CASE("GridRoute: someone walks out of a machine that was built on them")
{
    GridSim sim = MakeGrid();
    Put(sim, Large, {5, 5});
    RouteFinder finder(sim);
    GridWalker walker = On({6, 6});
    GridRoute route = *finder.Beside(sim, walker.Tile(), {5, 5}, {2, 2});
    CHECK(route.tiles.size() == 2);
    WalkState state = WalkState::Walking;
    while (state == WalkState::Walking)
    {
        state = Follow(walker, sim, route, 30);
    }
    CHECK(state == WalkState::There);
    CHECK_FALSE(sim.IsInTheWay(walker.Tile()));
}

TEST_CASE("GridRoute: what is left of it fits in a text")
{
    GridSim sim = MakeGrid();
    Put(sim, Large, {5, 1});
    RouteFinder finder(sim);
    GridRoute route = *finder.Onto(sim, {1, 1}, {10, 2});
    GridWalker walker = On({1, 1});
    Follow(walker, sim, route, 3 * TileUnits + 7);
    const auto again = GridRoute::Unpack(route.Pack());
    REQUIRE(again);
    CHECK(again->tiles ==
          std::vector<TilePos>(route.tiles.begin() + static_cast<std::ptrdiff_t>(route.next), route.tiles.end()));
    CHECK(GridRoute::Unpack("")->IsDone());
    CHECK(GridRoute{}.Pack().empty());
    for (const char *damaged : {"5", "5,", "5,5", "a,5,", "5,5,8", "5,5,1x", "-1,5,", "99999999999,1,", "20000,1,"})
    {
        CAPTURE(damaged);
        CHECK_FALSE(GridRoute::Unpack(damaged));
    }
}

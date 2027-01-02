/**
 * @file GridSimTests.cpp
 * @brief Belts, miners, chests, makers and arms on a grid: what they do, that nothing gets lost, and that runs repeat
 */

#include "gridsim/GridSim.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <map>
#include <random>
#include <sstream>
#include <utility>

using namespace imhotep::gridsim;

namespace
{
    constexpr TypeID Belt = 1, FastBelt = 2, Miner = 3, Chest = 4, LongMiner = 5, Mixer = 6, Press = 7, Arm = 8;
    constexpr ItemID Red = 1, Blue = 2, Green = 3;
    constexpr RecipeID Mix = 1, Unmix = 2;
    constexpr Direction North = Direction::North, East = Direction::East, South = Direction::South,
                        West = Direction::West;

    std::shared_ptr<const Catalog> TestCatalog()
    {
        auto catalog = std::make_shared<Catalog>();
        std::string error;
        catalog->AddItem("red", error);
        catalog->AddItem("blue", error);
        catalog->AddItem("green", error);
        // As many items come out as go in, so that a test can count them all.
        REQUIRE(catalog->AddRecipe({"mix", {{Blue, 1}, {Red, 2}}, {{Green, 3}}, 20}, error) == Mix);
        REQUIRE(catalog->AddRecipe({"unmix", {{Green, 2}}, {{Red, 1}, {Blue, 1}}, 15}, error) == Unmix);
        PieceType belt;
        belt.name = "belt";
        belt.kind = PieceKind::Belt;
        belt.beltSpeed = 6; // 6 items a second
        REQUIRE(catalog->AddPiece(belt, error) == Belt);
        belt.name = "fast belt";
        belt.beltSpeed = 12;
        REQUIRE(catalog->AddPiece(belt, error) == FastBelt);
        PieceType miner;
        miner.name = "miner";
        miner.kind = PieceKind::Miner;
        miner.width = miner.height = 2;
        miner.mineSteps = 30;
        miner.outlet = {0, -1};
        REQUIRE(catalog->AddPiece(miner, error) == Miner);
        PieceType chest;
        chest.name = "chest";
        chest.kind = PieceKind::Chest;
        chest.capacity = 20;
        REQUIRE(catalog->AddPiece(chest, error) == Chest);
        miner.name = "long miner";
        miner.width = 3;
        miner.height = 1;
        miner.mineSteps = 7;
        miner.outlet = {3, 0};
        REQUIRE(catalog->AddPiece(miner, error) == LongMiner);
        PieceType maker;
        maker.name = "mixer";
        maker.kind = PieceKind::Maker;
        maker.width = maker.height = 2;
        maker.recipes = {Mix, Unmix};
        REQUIRE(catalog->AddPiece(maker, error) == Mixer);
        maker.name = "press";
        maker.width = 1;
        maker.recipes = {Unmix};
        maker.holds = 3;
        REQUIRE(catalog->AddPiece(maker, error) == Press);
        PieceType arm;
        arm.name = "arm";
        arm.kind = PieceKind::Arm;
        arm.armSteps = 21;
        REQUIRE(catalog->AddPiece(arm, error) == Arm);
        return catalog;
    }

    struct World
    {
        GridSim sim{TestCatalog(), 40, 40};
        std::vector<ItemStack> left;

        void Put(TypeID type, TilePos at, Direction turn = North)
        {
            REQUIRE(sim.Place(type, at, turn, left) == EditResult::Done);
        }
        void Row(TypeID type, TilePos at, Direction turn, int count)
        {
            for (int i = 0; i < count; ++i, at = at + Offset(turn))
            {
                Put(type, at, turn);
            }
        }
        void Ground(TilePos at, ItemID item, std::uint32_t amount = Deposit::Endless)
        {
            sim.SetDeposit(at, {item, amount});
        }
        void Run(int steps)
        {
            for (int i = 0; i < steps; ++i)
            {
                sim.Step();
                REQUIRE(sim.FindMistake() == "");
            }
        }
        void Recipe(TilePos at, RecipeID recipe) { REQUIRE(sim.SetRecipe(at, recipe, left) == EditResult::Done); }
        /// Of an item in a chest, a maker or an arm's hand
        std::uint32_t In(TilePos chest, ItemID item) const
        {
            for (const ItemStack &stack : sim.Contents(chest))
            {
                if (stack.item == item)
                {
                    return stack.count;
                }
            }
            return 0;
        }
        std::vector<BeltItem> Items(TilePos from = {0, 0}, TilePos to = {39, 39}) const
        {
            std::vector<BeltItem> items;
            sim.ItemsIn(from, to, items);
            return items;
        }
    };

    /// Everything one can see of a simulation, as text.
    std::string Describe(const GridSim &sim)
    {
        std::ostringstream out;
        std::vector<BeltItem> items;
        sim.ItemsIn({0, 0}, {sim.Width() - 1, sim.Height() - 1}, items);
        for (const BeltItem &item : items)
        {
            out << item.x << ' ' << item.y << ' ' << item.item << '\n';
        }
        for (int y = 0; y < sim.Height(); ++y)
        {
            for (int x = 0; x < sim.Width(); ++x)
            {
                const TilePos at{x, y};
                out << sim.DepositAt(at).amount << ' ' << static_cast<int>(sim.StateOfMiner(at)) << ' '
                    << sim.MinerProgress(at);
                const MakerInfo maker = sim.MakerAt(at);
                const ArmInfo arm = sim.ArmAt(at);
                out << ' ' << maker.recipe << ' ' << static_cast<int>(maker.state) << ' ' << maker.progress << ' '
                    << static_cast<int>(arm.state) << ' ' << arm.item << ' ' << arm.across;
                for (const ItemStack &stack : sim.Contents(at))
                {
                    out << ' ' << stack.item << 'x' << stack.count;
                }
                out << '\n';
            }
        }
        return out.str();
    }
} // namespace

TEST_CASE("Catalog: says what is wrong with a type")
{
    Catalog catalog;
    std::string error;
    PieceType belt;
    belt.name = "belt";
    belt.beltSpeed = 7;
    CHECK(catalog.AddPiece(belt, error) == None);
    CHECK(error.find("divides 60") != std::string::npos);
    belt.beltSpeed = 6;
    CHECK(catalog.AddPiece(belt, error) == 1);
    CHECK_MESSAGE(catalog.AddPiece(belt, error) == None, "the name is taken");

    PieceType miner;
    miner.name = "miner";
    miner.kind = PieceKind::Miner;
    miner.width = miner.height = 2;
    miner.mineSteps = 10;
    for (const TilePos wrong : {TilePos{0, 0}, TilePos{-1, -1}, TilePos{0, 3}})
    {
        miner.outlet = wrong;
        CHECK(catalog.AddPiece(miner, error) == None);
        CHECK(error.find("outlet") != std::string::npos);
    }
}

TEST_CASE("GridSim: a miner fills a chest over a belt, then all of it sleeps")
{
    World world;
    world.Ground({4, 11}, Red);
    world.Put(Miner, {4, 10});
    world.Row(Belt, {4, 9}, East, 6);
    world.Put(Chest, {10, 9});

    world.Run(30);
    CHECK(world.Items().empty());
    world.Run(1);
    CHECK_MESSAGE(world.Items().size() == 1, "mineSteps after its first step");
    world.Run(30 * 9);
    CHECK_MESSAGE(world.In({10, 9}, Red) > 0, "items arrive");

    world.Run(3000);
    CHECK(world.In({10, 9}, Red) == 20);
    CHECK(world.sim.StateOfMiner({5, 11}) == MinerState::Blocked);
    const GridSim::Counts full = world.sim.Count();
    CHECK_MESSAGE(full.itemsOnBelts == 22, "four on each belt, and half a tile behind the outlet stays empty");
    CHECK_MESSAGE(full.linesAwake == 0, "a full belt sleeps");
    CHECK_MESSAGE(full.minersAwake == 0, "a blocked miner sleeps");

    CHECK(world.sim.TakeOut({10, 9}, Red, 5) == 5);
    world.Run(1);
    CHECK_MESSAGE(world.In({10, 9}, Red) == 16, "taking some out wakes the belt at once");
    world.Run(600);
    CHECK(world.In({10, 9}, Red) == 20);
    CHECK(world.sim.Count().linesAwake == 0);
}

TEST_CASE("GridSim: a belt stands still from its end on while it fills up, and runs again when there is room")
{
    World world;
    world.Ground({9, 11}, Red);
    world.Put(Miner, {9, 11});
    world.Row(Belt, {9, 10}, East, 7);
    world.Put(Chest, {16, 10});
    const auto running = [&world]
    {
        std::string belts;
        for (int x = 10; x < 16; ++x)
        {
            belts += world.sim.IsBeltRunning({x, 10}) ? '>' : '.';
        }
        return belts;
    };
    CHECK_MESSAGE(running() == ">>>>>>", "an empty belt runs");
    std::vector<std::string> stopped; // Each time more of it stands still than ever before
    for (int step = 0; step < 2000; ++step)
    {
        world.Run(1);
        const std::string now = running();
        CHECK_MESSAGE(now.find(".>") == std::string::npos, "never in front of one that runs");
        const auto still = static_cast<std::size_t>(std::count(now.begin(), now.end(), '.'));
        if (still > stopped.size())
        {
            stopped.push_back(now);
        }
    }
    CHECK(stopped == std::vector<std::string>{">>>>>.", ">>>>..", ">>>...", ">>....", ">.....", "......"});

    CHECK(world.sim.TakeOut({16, 10}, Red, 1) == 1);
    world.Run(1);
    CHECK_MESSAGE(running() == ">>>>>>", "room for one moves the whole belt");
    world.Run(ItemUnits / 6);
    CHECK_MESSAGE(running() == "......", "by one item");
    CHECK_MESSAGE(!world.sim.IsBeltRunning({16, 10}), "not a belt");
}

TEST_CASE("GridSim: a miner between two items sleeps")
{
    World world;
    world.Ground({4, 10}, Red);
    world.Put(Miner, {4, 10});
    world.Put(Chest, {4, 9});
    world.Run(5);
    CHECK(world.sim.Count().minersAwake == 0);
    CHECK(world.sim.MinerProgress({4, 10}) == doctest::Approx(4.0f / 30.0f));
    world.Run(30 * 5);
    CHECK_MESSAGE(world.In({4, 9}, Red) == 5, "straight into a chest at the outlet");
}

TEST_CASE("GridSim: a miner stops when the ground is empty and starts when there is more")
{
    World world;
    world.Ground({4, 10}, Red, 3);
    world.Ground({5, 11}, Blue, 2);
    world.Put(Miner, {4, 10});
    world.Put(Chest, {4, 9});
    world.Run(30 * 10);
    CHECK(world.In({4, 9}, Red) == 3);
    CHECK(world.In({4, 9}, Blue) == 2);
    CHECK(world.sim.StateOfMiner({4, 10}) == MinerState::Empty);
    world.Ground({4, 11}, Blue, 1);
    world.Run(40);
    CHECK(world.In({4, 9}, Blue) == 3);
}

namespace
{
    /// Empties the chest every second and counts what arrives.
    std::uint32_t ArrivedIn(World &world, TilePos chest, int seconds)
    {
        std::uint32_t arrived = 0;
        for (int second = 0; second < seconds; ++second)
        {
            world.Run(60);
            arrived += world.sim.TakeOut(chest, Red, 1000);
        }
        return arrived;
    }
} // namespace

TEST_CASE("GridSim: a full belt delivers its full speed")
{
    World world;
    world.Ground({7, 10}, Red);
    world.Put(LongMiner, {7, 10}); // More than 8 a second; the belt carries 6
    world.Row(Belt, {10, 10}, East, 14);
    world.Put(Chest, {24, 10});
    ArrivedIn(world, {24, 10}, 20);
    CHECK(ArrivedIn(world, {24, 10}, 10) == 60);
}

TEST_CASE("GridSim: items follow curves, and a ring goes round")
{
    World world;
    world.Row(Belt, {10, 10}, East, 3);
    world.Row(Belt, {13, 10}, South, 3);
    world.Row(Belt, {13, 13}, West, 3);
    CHECK_MESSAGE(world.sim.Count().lines == 1, "curves don't break a line");
    world.Row(Belt, {10, 13}, North, 3);
    CHECK_MESSAGE(world.sim.Count().lines == 1, "closed to a ring");

    world.Ground({10, 8}, Red, 2);
    world.Put(Miner, {10, 8}, South);
    world.Run(100);
    REQUIRE(world.Items().size() == 2);
    const auto before = world.Items();
    world.Run(12 * TileUnits / 6);
    const auto after = world.Items();
    CHECK_MESSAGE(before[0].x == after[0].x, "12 tiles later it is back");
    CHECK(before[0].y == after[0].y);
    for (int step = 0; step < 200; ++step)
    {
        const auto from = world.Items();
        world.Run(1);
        const auto to = world.Items();
        const float moved = std::abs(to[0].x - from[0].x) + std::abs(to[0].y - from[0].y);
        const float swapped = std::abs(to[1].x - from[0].x) + std::abs(to[1].y - from[0].y);
        CHECK_MESSAGE(std::min(moved, swapped) == doctest::Approx(6.0f / TileUnits), "no jumps, also in curves");
    }
}

TEST_CASE("GridSim: two belts that join from both sides take turns")
{
    World world;
    world.Row(Belt, {10, 10}, East, 5);
    world.Put(Chest, {15, 10});
    for (const bool top : {true, false})
    {
        const int y = top ? 6 : 14;
        world.Row(Belt, {10, y}, top ? South : North, 4);
        world.Ground({7, y}, top ? Red : Blue);
        world.Put(LongMiner, {7, y});
    }
    CHECK(world.sim.Count().lines == 3);
    world.Run(600);
    std::map<ItemID, std::uint32_t> arrived;
    for (int i = 0; i < 40; ++i)
    {
        for (const ItemStack &stack : world.sim.Contents({15, 10}))
        {
            arrived[stack.item] += world.sim.TakeOut({15, 10}, stack.item, stack.count);
        }
        world.Run(60);
    }
    CHECK(arrived[Red] + arrived[Blue] >= 40 * 6 - 20);
    CHECK(std::abs(static_cast<int>(arrived[Red]) - static_cast<int>(arrived[Blue])) <= 20);
}

TEST_CASE("GridSim: a slower or faster belt takes over where the other ends")
{
    World world;
    world.Ground({7, 10}, Red);
    world.Put(LongMiner, {7, 10});
    world.Row(FastBelt, {10, 10}, East, 4);
    world.Row(Belt, {14, 10}, East, 4);
    world.Row(FastBelt, {18, 10}, East, 4);
    world.Put(Chest, {22, 10});
    CHECK(world.sim.Count().lines == 3);
    ArrivedIn(world, {22, 10}, 20);
    CHECK_MESSAGE(ArrivedIn(world, {22, 10}, 10) == 60, "the slow part sets the pace, without a gap at the joints");
}

TEST_CASE("GridSim: belts that face each other stop, and one with nothing ahead keeps its items on it")
{
    World world;
    world.Ground({7, 10}, Red);
    world.Put(LongMiner, {7, 10});
    world.Row(Belt, {10, 10}, East, 2);
    world.Run(400);
    for (const BeltItem &item : world.Items())
    {
        CHECK(item.x < 12.0f - 0.12f);
    }
    world.Put(Belt, {12, 10}, West);
    world.Run(200);
    CHECK(world.Items({12, 10}, {12, 10}).empty());
    CHECK(world.sim.Turn({12, 10}, East, world.left) == EditResult::Done);
    world.Run(200);
    CHECK(world.Items({12, 10}, {12, 10}).size() == 4);
}

TEST_CASE("GridSim: edits say what is in the way")
{
    World world;
    world.Put(Miner, {4, 4});
    CHECK(world.sim.CanPlace(Belt, {5, 5}, North) == EditResult::Occupied);
    CHECK(world.sim.CanPlace(Miner, {39, 4}, North) == EditResult::OffGrid);
    CHECK(world.sim.CanPlace(Belt, {-1, 0}, North) == EditResult::OffGrid);
    CHECK(world.sim.CanPlace(99, {0, 0}, North) == EditResult::UnknownType);
    CHECK(world.sim.Remove({9, 9}, world.left) == EditResult::Empty);
    world.Put(LongMiner, {10, 4});
    CHECK_MESSAGE(world.sim.CanPlace(Belt, {12, 4}, North) == EditResult::Occupied, "lies from west to east");
    CHECK(world.sim.Turn({12, 4}, East, world.left) == EditResult::Done);
    CHECK_MESSAGE(world.sim.CanPlace(Belt, {12, 4}, North) == EditResult::Done, "stands from north to south");
    CHECK(world.sim.At({10, 6}) == world.sim.At({10, 4}));
    CHECK(world.sim.Remove({10, 6}, world.left) == EditResult::Done);
    CHECK(world.sim.At({10, 4}) == NoPiece);
}

// ----------------------------------------------------------------------------
// Makers and arms
// ----------------------------------------------------------------------------

TEST_CASE("Catalog: says what is wrong with a recipe, a maker and an arm")
{
    Catalog catalog;
    std::string error;
    catalog.AddItem("red", error);
    const auto mistake = [&](const Recipe &recipe)
    {
        error.clear();
        CHECK(catalog.AddRecipe(recipe, error) == None);
        return error;
    };
    CHECK(mistake({"", {{Red, 1}}, {{Red, 1}}, 5}) == "a recipe needs a name");
    CHECK(mistake({"a", {{Red, 1}}, {}, 5}) == "recipe 'a': it must give at least one item");
    CHECK(mistake({"a", {{Red, 1}, {Red, 2}}, {{Red, 1}}, 5}) == "recipe 'a': it takes the same item twice");
    CHECK(mistake({"a", {{Red, 1}}, {{Blue, 1}}, 5}) == "recipe 'a': it gives an item that doesn't exist");
    CHECK(mistake({"a", {{Red, 0}}, {{Red, 1}}, 5}).find("from 1 to") != std::string::npos);
    CHECK(mistake({"a", {{Red, 1}}, {{Red, 1}}, 0}).find("at least one step") != std::string::npos);
    CHECK(catalog.AddRecipe({"a", {{Red, 1}}, {{Red, 1}}, 5}, error) == 1);
    CHECK(mistake({"a", {{Red, 1}}, {{Red, 1}}, 5}) == "there is already a recipe called 'a'");

    PieceType type;
    type.name = "x";
    type.kind = PieceKind::Maker;
    CHECK(catalog.AddPiece(type, error) == None);
    type.recipes = {2};
    CHECK(catalog.AddPiece(type, error) == None);
    CHECK(error.find("at least one recipe") != std::string::npos);
    type.recipes = {1};
    type.holds = 0;
    CHECK(catalog.AddPiece(type, error) == None);
    type.kind = PieceKind::Arm;
    CHECK(catalog.AddPiece(type, error) == None);
    CHECK(error.find("two steps") != std::string::npos);
}

TEST_CASE("GridSim: a maker takes what its recipe needs, and makes it into something else")
{
    World world;
    const TilePos at{5, 5};
    world.Put(Mixer, at);
    CHECK(world.sim.MakerAt(at).state == MakerState::NoRecipe);
    CHECK_MESSAGE(world.sim.PutIn(at, Red, 1) == 0, "without a recipe it needs nothing");
    CHECK(world.sim.SetRecipe({1, 1}, Mix, world.left) == EditResult::Empty);
    world.Recipe(at, Mix);
    CHECK(world.sim.PutIn(at, Green, 1) == 0);
    CHECK_MESSAGE(world.sim.PutIn(at, Red, 50) == 4, "for two runs");
    world.Run(50);
    CHECK_MESSAGE(world.sim.MakerAt(at).state == MakerState::Waiting, "blue is missing");
    CHECK(world.sim.Count().makersAwake == 0);

    CHECK(world.sim.PutIn({6, 6}, Blue, 1) == 1);
    world.Run(11);
    CHECK(world.sim.MakerAt(at).state == MakerState::Making);
    CHECK(world.sim.MakerAt(at).progress == doctest::Approx(0.5f));
    CHECK_MESSAGE(world.sim.Count().makersAwake == 0, "it sleeps while it works");
    CHECK_MESSAGE(world.In(at, Red) == 4, "used up only at the end");
    world.Run(10);
    CHECK(world.In(at, Green) == 3);
    CHECK(world.In(at, Red) == 2);
    CHECK(world.In(at, Blue) == 0);

    // Whoever takes out what it needs stops it. Nothing is lost.
    world.sim.PutIn(at, Blue, 1);
    world.Run(5);
    CHECK(world.sim.TakeOut(at, Red, 1) == 1);
    CHECK(world.sim.MakerAt(at).state == MakerState::Waiting);
    world.Run(50);
    CHECK(world.In(at, Green) == 3);
    world.sim.PutIn(at, Red, 1);
    world.Run(21);
    CHECK(world.In(at, Green) == 6);

    world.sim.PutIn(at, Blue, 1);
    world.sim.PutIn(at, Red, 2);
    world.Run(100);
    CHECK_MESSAGE(world.sim.MakerAt(at).state == MakerState::Full, "until someone takes out what it made");
    CHECK(world.sim.TakeOut(at, Green, 1) == 1);
    world.Run(30);
    CHECK_MESSAGE(world.sim.MakerAt(at).state == MakerState::Full, "three more don't fit yet");
    CHECK(world.sim.TakeOut(at, Green, 2) == 2);
    world.Run(30);
    CHECK(world.In(at, Green) == 6);
}

TEST_CASE("GridSim: a maker that needs nothing works until it is full, and says what it offers and has room for")
{
    auto catalog = std::make_shared<Catalog>();
    std::string error;
    REQUIRE(catalog->AddItem("red", error) == Red);
    REQUIRE(catalog->AddItem("blue", error) == Blue);
    REQUIRE(catalog->AddRecipe({"grow", {}, {{Red, 1}}, 10}, error) == 1);
    REQUIRE(catalog->AddRecipe({"turn", {{Red, 2}}, {{Blue, 1}}, 10}, error) == 2);
    for (const auto& [name, recipe, holds] : {std::tuple{"garden", 1, 3}, std::tuple{"kiln", 2, 4}})
    {
        PieceType maker;
        maker.name = name;
        maker.kind = PieceKind::Maker;
        maker.recipes = {static_cast<RecipeID>(recipe)};
        maker.holds = holds;
        REQUIRE(catalog->AddPiece(maker, error) != None);
    }
    PieceType chest;
    chest.name = "chest";
    chest.kind = PieceKind::Chest;
    chest.capacity = 5;
    REQUIRE(catalog->AddPiece(chest, error) == 3);

    GridSim sim(catalog, 10, 10);
    std::vector<ItemStack> left;
    for (TypeID type = 1; type <= 3; ++type)
    {
        REQUIRE(sim.Place(type, {type, 1}, Direction::North, left) == EditResult::Done);
    }
    for (int step = 0; step < 100; ++step)
    {
        sim.Step();
        REQUIRE(sim.FindMistake().empty());
    }
    CHECK(sim.Offers({1, 1}, Red) == 3);
    CHECK(sim.MakerAt({1, 1}).state == MakerState::Full);
    CHECK(sim.RoomFor({1, 1}, Red) == 0);
    CHECK(sim.TakeOut({1, 1}, Red, 1) == 1);
    CHECK(sim.MakerAt({1, 1}).state != MakerState::Full);

    CHECK(sim.RoomFor({2, 1}, Red) == 8);
    CHECK(sim.RoomFor({2, 1}, Blue) == 0);
    CHECK(sim.PutIn({2, 1}, Red, 3) == 3);
    CHECK(sim.RoomFor({2, 1}, Red) == 5);
    CHECK_MESSAGE(sim.Offers({2, 1}, Red) == 0, "it needs them itself");

    CHECK(sim.PutIn({3, 1}, Red, 4) == 4);
    CHECK(sim.RoomFor({3, 1}, Blue) == 1);
    CHECK(sim.Offers({3, 1}, Red) == 4);
    CHECK(sim.Offers({3, 1}, Blue) == 0);
    CHECK(sim.Offers({9, 9}, Red) == 0);
    CHECK(sim.RoomFor({9, 9}, Red) == 0);
}

TEST_CASE("GridSim: another recipe hands back what was inside")
{
    World world;
    world.Put(Press, {1, 1});
    CHECK_MESSAGE(world.sim.MakerAt({1, 2}).recipe == Unmix, "one that can do only one thing starts with it");
    CHECK(world.sim.SetRecipe({1, 1}, Mix, world.left) == EditResult::WrongRecipe);

    world.Put(Mixer, {5, 5});
    world.Recipe({5, 5}, Mix);
    world.sim.PutIn({5, 5}, Red, 4);
    world.sim.PutIn({5, 5}, Blue, 1);
    world.Run(25);
    world.Recipe({5, 5}, Unmix);
    REQUIRE(world.left.size() == 2);
    CHECK(world.left[0].item == Red);
    CHECK(world.left[0].count == 2);
    CHECK(world.left[1].count == 3);
    CHECK(world.sim.Contents({5, 5}).empty());
    world.sim.PutIn({5, 5}, Green, 3);
    world.left.clear();
    CHECK(world.sim.Remove({6, 5}, world.left) == EditResult::Done);
    REQUIRE(world.left.size() == 1);
    CHECK(world.left[0].count == 3);
}

TEST_CASE("GridSim: an arm brings items from a chest to a chest, in its time")
{
    World world;
    world.Put(Chest, {5, 5});
    world.Put(Arm, {6, 5}, East);
    world.Put(Chest, {7, 5});
    world.Run(5);
    CHECK(world.sim.Count().armsAwake == 0);
    world.sim.PutIn({5, 5}, Red, 3);
    world.Run(1);
    CHECK_MESSAGE(world.In({6, 5}, Red) == 1, "in its hand");
    world.Run(5);
    CHECK(world.sim.ArmAt({6, 5}).state == ArmState::Bringing);
    CHECK(world.sim.ArmAt({6, 5}).across == doctest::Approx(0.5f));
    CHECK_MESSAGE(world.sim.Count().armsAwake == 0, "it sleeps on its way");
    world.Run(5);
    CHECK(world.In({7, 5}, Red) == 1);
    CHECK(world.sim.ArmAt({6, 5}).state == ArmState::Returning);
    world.Run(11);
    CHECK_MESSAGE(world.In({6, 5}, Red) == 1, "21 steps after the first");
    world.Run(100);
    CHECK(world.In({7, 5}, Red) == 3);

    world.sim.PutIn({5, 5}, Blue, 20);
    world.Run(21 * 30);
    CHECK_MESSAGE(world.In({7, 5}, Blue) == 17, "the chest is full");
    CHECK(world.sim.ArmAt({6, 5}).state == ArmState::Blocked);
    CHECK(world.sim.Count().armsAwake == 0);
    CHECK(world.sim.TakeOut({7, 5}, Red, 1) == 1);
    world.Run(1);
    CHECK(world.In({7, 5}, Blue) == 18);
    CHECK_MESSAGE(world.sim.IsInTheWay({6, 5}), "nobody walks through an arm");
}

TEST_CASE("GridSim: an arm takes from a passing belt only what the maker needs")
{
    World world;
    // Red and blue come by on one belt that ends in a chest. The mixer stands beside it.
    world.Row(Belt, {4, 5}, East, 12);
    world.Put(Chest, {16, 5});
    world.Ground({4, 6}, Red);
    world.Ground({7, 6}, Blue);
    world.Put(Miner, {4, 6});
    world.Put(Miner, {7, 6});
    world.Put(Arm, {12, 6}, South);
    world.Put(Mixer, {12, 7});
    world.Recipe({12, 7}, Mix);
    world.Put(Arm, {14, 7}, East);
    world.Put(Chest, {15, 7});
    world.Run(3000);
    CHECK_MESSAGE(world.In({15, 7}, Green) > 10, "it went on although both come on one belt");
    CHECK(world.In({15, 7}, Red) + world.In({15, 7}, Blue) == 0);

    // All of it stops when nobody takes anything away, and then all of it sleeps.
    world.Run(6000);
    const GridSim::Counts counts = world.sim.Count();
    CHECK(counts.linesAwake + counts.minersAwake + counts.makersAwake + counts.armsAwake == 0);
    CHECK(world.sim.MakerAt({12, 7}).state == MakerState::Full);
    CHECK(world.sim.TakeOut({15, 7}, Green, 20) == 20);
    world.Run(2000);
    CHECK_MESSAGE(world.In({15, 7}, Green) == 20, "and goes on when somebody does");
}

TEST_CASE("GridSim: a belt and a miner fill a maker they point at")
{
    World world;
    world.Ground({5, 8}, Green);
    world.Put(Miner, {5, 8});
    world.Put(Press, {5, 6});
    world.Put(Arm, {5, 5});
    world.Row(Belt, {5, 4}, East, 4);
    world.Put(Mixer, {9, 4});
    world.Recipe({9, 4}, Mix);
    world.Run(4000);
    CHECK_MESSAGE(world.In({9, 4}, Green) == 6, "green into red and blue, and those into green again");
    CHECK(world.sim.MakerAt({9, 4}).state == MakerState::Full);
}

TEST_CASE("GridSim: an arm sleeps beside a belt until something for it comes by")
{
    World world;
    world.Row(Belt, {2, 5}, East, 30);
    world.Put(Arm, {30, 6}, South);
    world.Put(Chest, {30, 7});
    world.Run(10);
    CHECK(world.sim.Count().armsAwake == 0);
    world.Ground({2, 6}, Red, 1);
    world.Put(Miner, {2, 6});
    int awake = 0;
    int steps = 0;
    while (world.In({30, 6}, Red) == 0 && steps < 5000)
    {
        world.Run(1);
        ++steps;
        awake += static_cast<int>(world.sim.Count().armsAwake);
    }
    CHECK(steps < 5000);
    CHECK_MESSAGE(awake == 0, "not once on the way, and it took it as soon as it was there");
    CHECK(world.Items().empty());
    world.Run(20);
    CHECK(world.In({30, 7}, Red) == 1);

    // On a ring, one that comes onto it just past the arm gets there the long way round.
    world.Row(Belt, {10, 20}, East, 3);
    world.Row(Belt, {13, 20}, South, 3);
    world.Row(Belt, {13, 23}, West, 3);
    world.Row(Belt, {10, 23}, North, 3);
    world.Put(Arm, {11, 19});
    world.Put(Chest, {11, 18});
    world.Run(10);
    world.Ground({12, 18}, Blue, 1);
    world.Put(Miner, {12, 18}, South);
    world.Run(700);
    CHECK(world.In({11, 18}, Blue) == 1);
}

TEST_CASE("GridSim: arms take from a ring, a moving belt and a full one")
{
    World world;
    world.Row(Belt, {10, 10}, East, 3);
    world.Row(Belt, {13, 10}, South, 3);
    world.Row(Belt, {13, 13}, West, 3);
    world.Row(Belt, {10, 13}, North, 3);
    world.Ground({7, 11}, Red, 8);
    world.Put(LongMiner, {7, 11});
    world.Run(400);
    REQUIRE(world.Items().size() == 8);
    for (const auto &[at, turn] : std::map<int, Direction>{{0, North}, {1, East}, {2, South}, {3, West}})
    {
        const TilePos places[] = {{11, 9}, {14, 11}, {12, 14}, {9, 12}};
        world.Put(Arm, places[at], turn);
        world.Put(Chest, places[at] + Offset(turn));
    }
    world.Run(400);
    CHECK(world.Items().empty());
    CHECK(world.In({11, 8}, Red) + world.In({15, 11}, Red) + world.In({12, 15}, Red) + world.In({8, 12}, Red) == 8);

    // A full belt closes the gap behind an item that is taken.
    world.Row(Belt, {20, 20}, East, 6);
    world.Ground({17, 20}, Blue);
    world.Put(LongMiner, {17, 20});
    world.Run(600);
    REQUIRE(world.Items({20, 20}, {25, 20}).size() == 22);
    world.Put(Arm, {22, 21}, South);
    world.Put(Chest, {22, 22});
    world.Run(21 * 5);
    CHECK(world.In({22, 22}, Blue) == 5);
    world.Run(1000);
    CHECK(world.In({22, 22}, Blue) == 20);
    CHECK(world.Items({20, 20}, {25, 20}).size() == 22);
}

TEST_CASE("GridSim: removing hands back what was inside")
{
    World world;
    world.Put(Chest, {5, 5});
    CHECK(world.sim.PutIn({5, 5}, Red, 7) == 7);
    CHECK_MESSAGE(world.sim.PutIn({5, 5}, Blue, 50) == 13, "only what fits");
    CHECK(world.sim.Remove({5, 5}, world.left) == EditResult::Done);
    REQUIRE(world.left.size() == 2);
    CHECK(world.left[0].count + world.left[1].count == 20);
}

namespace
{
    /// Runs a grid under random edits. Same seed, same edits.
    class RandomRun
    {
    public:
        explicit RandomRun(unsigned seed) : m_random(seed), m_sim(TestCatalog(), 14, 14)
        {
            for (int i = 0; i < 30; ++i)
            {
                const TilePos at{Pick(14), Pick(14)};
                const Deposit deposit{static_cast<ItemID>(1 + Pick(2)), static_cast<std::uint32_t>(50 + Pick(500))};
                m_start += deposit.amount;
                m_start -= m_sim.DepositAt(at).amount;
                m_sim.SetDeposit(at, deposit);
            }
            // Edits alone hardly ever make a chain that works, so there are some from the start: makers with arms
            // around them, and chests next to those.
            std::vector<ItemStack> none;
            for (int i = 0; i < 6; ++i)
            {
                const TilePos at{2 + Pick(9), 2 + Pick(9)};
                if (m_sim.Place(Mixer, at, North, none) != EditResult::Done)
                {
                    continue;
                }
                m_sim.SetRecipe(at, Pick(3) == 0 ? Unmix : Mix, none);
                for (int side = 0; side < 4; ++side)
                {
                    const TilePos arms[] = {{0, -1}, {2, 0}, {1, 2}, {-1, 1}};
                    const auto out = static_cast<Direction>(side);
                    m_sim.Place(Arm, at + arms[side], Pick(3) == 0 ? out : Opposite(out), none);
                    const TilePos chest = at + arms[side] + Offset(out);
                    if (Pick(2) == 0 && m_sim.Place(Chest, chest, North, none) == EditResult::Done)
                    {
                        for (const ItemID item : {Red, Blue, Green})
                        {
                            m_start += m_sim.PutIn(chest, item, static_cast<std::uint32_t>(Pick(8)));
                        }
                    }
                }
            }
        }

        /// @param check Checks the bookkeeping and counts all items
        /// @param sleepless Wakes everything before each step
        void Go(int rounds, bool check, bool sleepless = false)
        {
            for (int round = 0; round < rounds; ++round)
            {
                for (int edits = Pick(4); edits > 0; --edits)
                {
                    Edit();
                }
                for (int steps = Pick(60); steps > 0; --steps)
                {
                    if (sleepless)
                    {
                        m_sim.WakeAll();
                    }
                    m_sim.Step();
                    if (check)
                    {
                        REQUIRE(m_sim.FindMistake() == "");
                    }
                }
                for (int i = 0; i < 14 * 14; ++i)
                {
                    m_makersSeen += m_sim.MakerAt({i % 14, i / 14}).state == MakerState::Making ? 1 : 0;
                    m_armsSeen += m_sim.ArmAt({i % 14, i / 14}).item != None ? 1 : 0;
                }
                if (check)
                {
                    REQUIRE_MESSAGE(Everything() == m_start, "no item is lost or made up");
                }
            }
        }

        const GridSim &Sim() const { return m_sim; }
        /// How often a round ended with a maker at work, or an arm with something in its hand
        int MakersSeen() const { return m_makersSeen; }
        int ArmsSeen() const { return m_armsSeen; }

        /// Goes on with a saved and loaded copy of the grid.
        void SaveAndLoad()
        {
            std::string error;
            auto loaded = GridSim::Load(TestCatalog(), m_sim.Save(), error);
            REQUIRE_MESSAGE(loaded, error);
            m_sim = std::move(*loaded);
        }

    private:
        int Pick(int count) { return static_cast<int>(m_random() % static_cast<unsigned>(count)); }

        void Edit()
        {
            const TilePos at{Pick(14), Pick(14)};
            const auto turn = static_cast<Direction>(Pick(4));
            std::vector<ItemStack> left;
            const int what = Pick(27);
            if (what < 13)
            {
                m_sim.Place(static_cast<TypeID>(what < 9     ? Belt
                                                : what == 9  ? FastBelt
                                                : what == 10 ? Chest
                                                             : 3 + 2 * Pick(2)),
                            at, turn, left);
            }
            else if (what >= 23)
            {
                m_sim.Place(Arm, at, turn, left);
            }
            else if (what == 22)
            {
                if (m_sim.Place(Pick(3) == 0 ? Press : Mixer, at, turn, left) == EditResult::Done)
                {
                    m_sim.SetRecipe(at, Pick(3) == 0 ? Unmix : Mix, left);
                }
            }
            else if (what == 21)
            {
                m_sim.SetRecipe(at, static_cast<RecipeID>(Pick(3)), left);
            }
            else if (what == 20)
            {
                // Something into every maker, or a chest.
                for (int i = Pick(14); i < 14 * 14; i += 1 + Pick(3))
                {
                    const TilePos to{i % 14, i / 14};
                    const auto count = static_cast<std::uint32_t>(std::min<std::uint64_t>(m_hand, Pick(4)));
                    m_hand -= m_sim.PutIn(to, static_cast<ItemID>(1 + Pick(3)), count);
                }
            }
            else if (what < 16)
            {
                m_sim.Turn(at, turn, left);
            }
            else if (what < 18)
            {
                m_sim.Remove(at, left);
            }
            else
            {
                const auto contents = m_sim.Contents(at);
                if (!contents.empty())
                {
                    left.push_back({contents[0].item, m_sim.TakeOut(at, contents[0].item, 1 + Pick(10))});
                }
            }
            for (const ItemStack &stack : left)
            {
                m_hand += stack.count;
            }
        }

        std::uint64_t Everything() const
        {
            std::uint64_t total = m_hand + m_sim.Count().itemsOnBelts;
            std::map<PieceID, bool> seen; // Large ones are on more than one tile.
            for (int i = 0; i < 14 * 14; ++i)
            {
                const TilePos at{i % 14, i / 14};
                total += m_sim.DepositAt(at).amount;
                if (std::exchange(seen[m_sim.At(at)], true))
                {
                    continue;
                }
                for (const ItemStack &stack : m_sim.Contents(at))
                {
                    total += stack.count;
                }
                total += m_sim.StateOfMiner(at) == MinerState::Blocked ? 1 : 0;
            }
            return total;
        }

        std::mt19937 m_random;
        GridSim m_sim;
        std::uint64_t m_start = 0;
        std::uint64_t m_hand = 0;
        int m_makersSeen = 0;
        int m_armsSeen = 0;
    };
} // namespace

TEST_CASE("GridSim: under random edits nothing is lost and nothing gets stuck asleep")
{
    int makers = 0;
    int arms = 0;
    for (unsigned seed = 1; seed <= 40; ++seed)
    {
        CAPTURE(seed);
        RandomRun run(seed);
        run.Go(150, true);
        makers += run.MakersSeen();
        arms += run.ArmsSeen();
    }
    MESSAGE(makers << " makers at work, " << arms << " arms with an item");
    CHECK_MESSAGE(makers > 500, "a run in which they do nothing would prove little");
    CHECK(arms > 1000);
}

namespace
{
    /// Steps once, and compares what the belts said with what their items did.
    /// @return How many belts stood still with items on them, and how many moved theirs
    std::pair<int, int> StepAndWatchBelts(World &world)
    {
        using Places = std::map<std::pair<float, float>, ItemID>;
        const auto itemsOn = [&world](TilePos tile)
        {
            Places places;
            for (const BeltItem &item : world.Items(tile, tile))
            {
                places[{item.x, item.y}] = item.item;
            }
            return places;
        };
        std::map<std::pair<int, int>, Places> before;
        std::map<std::pair<int, int>, bool> ran;
        for (int i = 0; i < world.sim.Width() * world.sim.Height(); ++i)
        {
            const TilePos tile{i % world.sim.Width(), i / world.sim.Width()};
            if (Places places = itemsOn(tile); !places.empty())
            {
                before[{tile.x, tile.y}] = std::move(places);
                ran[{tile.x, tile.y}] = world.sim.IsBeltRunning(tile);
            }
            else if (const PieceID id = world.sim.At(tile); id != NoPiece)
            {
                const TypeID type = world.sim.Get(id).type;
                REQUIRE_MESSAGE(world.sim.IsBeltRunning(tile) == (type == Belt || type == FastBelt), "empty");
            }
        }
        world.Run(1);
        std::pair<int, int> count;
        for (const auto &[tile, items] : before)
        {
            CAPTURE(tile.first);
            CAPTURE(tile.second);
            const Places after = itemsOn({tile.first, tile.second});
            const auto same = std::count_if(items.begin(), items.end(),
                                            [&after](const auto &item) { return after.count(item.first) > 0; });
            const auto gone = static_cast<std::ptrdiff_t>(items.size()) - same;
            // One can be handed on and one taken by the arm, also where the belt stands still.
            REQUIRE((ran[tile] ? gone > 0 : gone <= 2));
            ++(ran[tile] ? count.second : count.first);
        }
        return count;
    }
} // namespace

TEST_CASE("GridSim: a belt says that it stands still exactly where its items do")
{
    std::pair<int, int> seen;
    for (unsigned seed = 1; seed <= 20; ++seed)
    {
        CAPTURE(seed);
        std::mt19937 random(seed);
        const auto pick = [&random](int count)
        {
            return static_cast<int>(random() % static_cast<unsigned>(count));
        };
        // A belt with a chest at its end, belts that join it from both sides, and arms that take from it
        World world;
        world.Row(pick(2) == 0 ? Belt : FastBelt, {10, 10}, East, 8);
        world.Put(Chest, {18, 10});
        std::vector<TilePos> chests{{18, 10}};
        for (int x = 10; x < 18; x += 2)
        {
            for (const Direction turn : {North, South})
            {
                const int way = turn == North ? 1 : -1;
                const int what = pick(4);
                if (what < 2)
                {
                    world.Row(Belt, {x, 10 + 3 * way}, turn, 3);
                    const TilePos miner{x, turn == North ? 14 : 5};
                    world.Ground(miner, Red);
                    world.Put(Miner, miner, turn);
                }
                else if (what == 2)
                {
                    world.Put(Arm, {x, 10 + way}, Opposite(turn));
                    world.Put(Chest, {x, 10 + 2 * way});
                    chests.push_back({x, 10 + 2 * way});
                }
            }
        }
        for (int step = 0; step < 1200; ++step)
        {
            if (pick(60) == 0)
            {
                world.sim.TakeOut(chests[static_cast<std::size_t>(pick(static_cast<int>(chests.size())))], Red,
                                  static_cast<std::uint32_t>(pick(12)));
            }
            const std::pair<int, int> now = StepAndWatchBelts(world);
            seen.first += now.first;
            seen.second += now.second;
        }
    }
    MESSAGE(seen.first << " stood still, " << seen.second << " ran");
    CHECK_MESSAGE(seen.first > 5000, "belts that never fill up would prove little");
    CHECK(seen.second > 10000);
}

TEST_CASE("GridSim: the same start and the same edits give the same result")
{
    for (unsigned seed = 1; seed <= 10; ++seed)
    {
        CAPTURE(seed);
        RandomRun first(seed);
        RandomRun second(seed);
        first.Go(200, false);
        second.Go(200, false);
        CHECK(Describe(first.Sim()) == Describe(second.Sim()));
    }
}

TEST_CASE("GridSim: sleeping changes nothing but the cost")
{
    for (unsigned seed = 1; seed <= 60; ++seed)
    {
        CAPTURE(seed);
        RandomRun sleeping(seed);
        RandomRun sleepless(seed);
        for (int part = 0; part < 20; ++part)
        {
            sleeping.Go(10, false);
            sleepless.Go(10, false, true);
            REQUIRE(Describe(sleeping.Sim()) == Describe(sleepless.Sim()));
        }
    }
}

TEST_CASE("GridSim: sleeping changes nothing where arms take from the middle of a belt")
{
    for (const bool ring : {false, true})
    {
        CAPTURE(ring);
        World worlds[2];
        for (World &world : worlds)
        {
            // Belts that fill up, with a miner and an arm at the same tile, and arms that want only some.
            world.Row(Belt, {10, 10}, East, 6);
            world.Row(Belt, {16, 10}, South, 3);
            if (ring)
            {
                world.Row(Belt, {16, 13}, West, 6);
                world.Row(Belt, {10, 13}, North, 3);
            }
            world.Ground({11, 11}, Red);
            world.Put(Miner, {11, 11});
            world.Ground({13, 11}, Blue);
            world.Put(Miner, {13, 11});
            world.Put(Arm, {13, 9});
            world.Put(Chest, {13, 8});
            for (const int x : {11, 15}) // On a ring, blue comes to the first one only the long way round.
            {
                world.Put(Arm, {x, 9});
                world.Put(Mixer, {x, 7});
                world.Recipe({x, 7}, Mix);
            }
        }
        std::mt19937 random(7);
        std::map<int, std::uint32_t> made;
        for (int step = 0; step < 6000; ++step)
        {
            if (random() % 200 == 0)
            {
                const auto item = static_cast<ItemID>(1 + random() % 3);
                const TilePos from{11 + 2 * static_cast<int>(random() % 3), 8};
                const std::uint32_t count = random() % 8;
                const std::uint32_t taken = worlds[0].sim.TakeOut(from, item, count);
                CHECK(worlds[1].sim.TakeOut(from, item, count) == taken);
                made[from.x] += item == Green ? taken : 0;
            }
            worlds[1].sim.WakeAll();
            worlds[0].Run(1);
            worlds[1].Run(1);
            REQUIRE(worlds[0].sim.Save() == worlds[1].sim.Save());
        }
        CHECK(made[15] > 0);
        CHECK((made[11] > 0) == ring);
    }
}

TEST_CASE("GridSim: a loaded grid goes on exactly as the saved one")
{
    for (unsigned seed = 1; seed <= 60; ++seed)
    {
        CAPTURE(seed);
        RandomRun original(seed);
        RandomRun loaded(seed);
        for (int part = 0; part < 20; ++part)
        {
            original.Go(10, false);
            loaded.Go(10, false);
            REQUIRE(Describe(original.Sim()) == Describe(loaded.Sim()));
            REQUIRE_MESSAGE(original.Sim().Save() == loaded.Sim().Save(), "down to the last byte");
            loaded.SaveAndLoad();
            REQUIRE(loaded.Sim().Save() == original.Sim().Save());
        }
    }
}

TEST_CASE("GridSim: a damaged save is turned down, never a crash")
{
    RandomRun run(5);
    run.Go(60, false);
    const std::string saved = run.Sim().Save();
    std::string error;
    REQUIRE(GridSim::Load(TestCatalog(), saved, error));
    std::mt19937 random(1);
    for (std::size_t size = 0; size < saved.size(); size += 1 + saved.size() / 200)
    {
        CHECK_FALSE(GridSim::Load(TestCatalog(), saved.substr(0, size), error));
    }
    // With the checksum put right again, so that the checks behind it are tested too.
    int turnedDown = 0;
    for (int i = 0; i < 3000; ++i)
    {
        std::string damaged = saved.substr(0, saved.size() - 8);
        for (int changes = 1 + static_cast<int>(random() % 3); changes > 0; --changes)
        {
            damaged[5 + random() % (damaged.size() - 5)] = static_cast<char>(random());
        }
        std::uint64_t sum = 14695981039346656037ull;
        for (const char byte : damaged)
        {
            sum = (sum ^ static_cast<unsigned char>(byte)) * 1099511628211ull;
        }
        for (int byte = 0; byte < 8; ++byte)
        {
            damaged.push_back(static_cast<char>(sum >> (8 * byte)));
        }
        if (auto loaded = GridSim::Load(TestCatalog(), damaged, error))
        {
            for (int step = 0; step < 100; ++step)
            {
                loaded->Step(); // A change that still makes sense, such as another amount
            }
            CHECK(loaded->FindMistake() == "");
        }
        else
        {
            ++turnedDown;
        }
    }
    CHECK(turnedDown > 1500);
}

TEST_CASE("GridSim: a save from before there were makers and arms still loads")
{
    // Saved by format version 1 after 200 steps: a miner, two belts and a chest with 4 items, 11 after 200 more.
    const std::string hex = "494d475301020372656404626c7565030462656c74056d696e65720563686573740808c801010102015e05"
                            "0201020001010101010201010303010000010202030002240178010001010c0001000104010104005cedf74d"
                            "1023c9c0";
    std::string saved;
    for (std::size_t i = 0; i < hex.size(); i += 2)
    {
        saved.push_back(static_cast<char>(std::stoi(hex.substr(i, 2), nullptr, 16)));
    }
    std::string error;
    const auto loaded = GridSim::Load(TestCatalog(), saved, error);
    REQUIRE_MESSAGE(loaded, error);
    CHECK(loaded->Contents({3, 1})[0].count == 4);
    for (int step = 0; step < 200; ++step)
    {
        loaded->Step();
    }
    CHECK(loaded->Contents({3, 1})[0].count == 11);
}

TEST_CASE("GridSim: a save goes on with recipes that changed since")
{
    World world;
    world.Put(Mixer, {5, 5});
    world.Recipe({5, 5}, Mix);
    world.sim.PutIn({5, 5}, Red, 4);
    world.sim.PutIn({5, 5}, Blue, 2);
    world.Run(5);
    REQUIRE(world.sim.MakerAt({5, 5}).state == MakerState::Making);
    const std::string saved = world.sim.Save();
    std::string error;
    const auto with = [&](std::vector<Recipe> recipes)
    {
        auto catalog = std::make_shared<Catalog>();
        for (const char *item : {"red", "blue", "green"})
        {
            catalog->AddItem(item, error);
        }
        PieceType mixer = TestCatalog()->Piece(Mixer);
        mixer.recipes.clear();
        for (const Recipe &recipe : recipes)
        {
            mixer.recipes.push_back(catalog->AddRecipe(recipe, error));
        }
        REQUIRE(catalog->AddPiece(mixer, error) != None);
        auto loaded = GridSim::Load(catalog, saved, error);
        REQUIRE_MESSAGE(loaded, error);
        return loaded;
    };

    const auto same = with({{"other", {{Red, 1}}, {{Red, 1}}, 5}, {"mix", {{Red, 2}, {Blue, 1}}, {{Green, 9}}, 20}});
    CHECK_MESSAGE(same->MakerAt({5, 5}).recipe == 2, "found by its name");
    CHECK(same->MakerAt({5, 5}).state == MakerState::Making);

    const auto without = with({{"mix", {{Red, 5}}, {{Green, 1}}, 20}, {"other", {{Red, 1}}, {{Red, 1}}, 5}});
    CHECK_MESSAGE(without->MakerAt({5, 5}).state == MakerState::Waiting, "4 red are too few now");
    CHECK_MESSAGE(without->TakeOut({5, 5}, Blue, 5) == 2, "what it no longer needs can be taken out");
    CHECK(without->PutIn({5, 5}, Blue, 1) == 0);

    const auto gone = with({{"other", {{Red, 1}}, {{Red, 1}}, 5}, {"another", {{Red, 1}}, {{Red, 1}}, 5}});
    CHECK(gone->MakerAt({5, 5}).state == MakerState::NoRecipe);
    CHECK_MESSAGE(gone->TakeOut({5, 5}, Red, 9) == 4, "nothing is lost with the recipe");
}

TEST_CASE("GridSim: a save follows types by name, and says what is missing")
{
    World world;
    world.Ground({4, 10}, Blue, 100);
    world.Put(Miner, {4, 10});
    world.Row(Belt, {4, 9}, East, 5);
    world.Put(Chest, {9, 9});
    world.Run(500);
    const std::string saved = world.sim.Save();
    const std::uint32_t before = world.In({9, 9}, Blue);
    REQUIRE(before > 0);

    // The same names in another order, with other numbers.
    Catalog changed;
    std::string error;
    changed.AddItem("green", error);
    changed.AddItem("blue", error);
    const auto old = TestCatalog();
    PieceType chest = old->Piece(Chest);
    chest.capacity = 1;
    changed.AddPiece(chest, error);
    changed.AddPiece(old->Piece(Miner), error);
    PieceType belt = old->Piece(Belt);
    belt.beltSpeed = 30;
    changed.AddPiece(belt, error);
    auto loaded = GridSim::Load(std::make_shared<Catalog>(changed), saved, error);
    REQUIRE_MESSAGE(loaded, error);
    REQUIRE(loaded->Contents({9, 9}).size() == 1);
    CHECK(loaded->Types().ItemName(loaded->Contents({9, 9})[0].item) == "blue");
    CHECK_MESSAGE(loaded->PutIn({9, 9}, 2, 5) == 0, "fuller than it may be now, so nothing goes in");
    CHECK(loaded->Types().Piece(loaded->Get(loaded->At({5, 11})).type).name == "miner");

    Catalog less;
    less.AddItem("blue", error);
    less.AddPiece(old->Piece(Miner), error);
    CHECK_FALSE(GridSim::Load(std::make_shared<Catalog>(less), saved, error));
    CHECK(error == "the saved grid has 'belt', which no longer exists");
}

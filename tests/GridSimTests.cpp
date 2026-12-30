/**
 * @file GridSimTests.cpp
 * @brief Belts, miners and chests on a grid: what they do, that nothing gets lost, and that runs repeat
 */

#include "gridsim/GridSim.h"

#include <doctest/doctest.h>

#include <map>
#include <random>
#include <sstream>

using namespace imhotep::gridsim;

namespace
{
    constexpr TypeID Belt = 1, FastBelt = 2, Miner = 3, Chest = 4, LongMiner = 5;
    constexpr ItemID Red = 1, Blue = 2;
    constexpr Direction North = Direction::North, East = Direction::East, South = Direction::South,
                        West = Direction::West;

    std::shared_ptr<const Catalog> TestCatalog()
    {
        auto catalog = std::make_shared<Catalog>();
        std::string error;
        catalog->AddItem("red", error);
        catalog->AddItem("blue", error);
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
                if (check)
                {
                    REQUIRE_MESSAGE(Everything() == m_start, "no item is lost or made up");
                }
            }
        }

        const GridSim &Sim() const { return m_sim; }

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
            const int what = Pick(20);
            if (what < 13)
            {
                m_sim.Place(static_cast<TypeID>(what < 9     ? Belt
                                                : what == 9  ? FastBelt
                                                : what == 10 ? Chest
                                                             : 3 + 2 * Pick(2)),
                            at, turn, left);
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
            std::map<PieceID, bool> miners;
            for (int i = 0; i < 14 * 14; ++i)
            {
                const TilePos at{i % 14, i / 14};
                total += m_sim.DepositAt(at).amount;
                for (const ItemStack &stack : m_sim.Contents(at))
                {
                    total += stack.count;
                }
                if (m_sim.StateOfMiner(at) == MinerState::Blocked && !miners[m_sim.At(at)])
                {
                    miners[m_sim.At(at)] = true;
                    ++total;
                }
            }
            return total;
        }

        std::mt19937 m_random;
        GridSim m_sim;
        std::uint64_t m_start = 0;
        std::uint64_t m_hand = 0;
    };
} // namespace

TEST_CASE("GridSim: under random edits nothing is lost and nothing gets stuck asleep")
{
    for (unsigned seed = 1; seed <= 40; ++seed)
    {
        CAPTURE(seed);
        RandomRun(seed).Go(150, true);
    }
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

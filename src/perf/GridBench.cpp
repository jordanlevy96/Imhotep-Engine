/**
 * @file GridBench.cpp
 * @brief imhotep-grid-bench: build a large grid of belts, miners and chests and time its steps
 *
 * Prints one JSON object to stdout and exits 0, or an error to stderr and exits nonzero. Needs no
 * display and no files. Rows of miners fill one belt each, which ends at a chest. With --makers an arm
 * takes the items to a maker first, and another one takes what it makes to the chest. By default the
 * chests never fill, so everything keeps moving. With --blocked they are full, so all of it sleeps.
 */

#include "gridsim/GridSim.h"
#include "perf/SystemTimings.h"

#include <chrono>
#include <cstdio>
#include <iostream>
#include <string>

using namespace imhotep::gridsim;
using imhotep::perf::SystemTimings;

namespace
{
    const char *kUsage = "usage: imhotep-grid-bench [--lines N] [--belts N] [--miners N] [--steps N] [--warmup N] "
                         "[--blocked] [--makers]\n"
                         "  --lines   copies of the line (default 1000)\n"
                         "  --belts   belts in each line (default 10)\n"
                         "  --miners  miners along each line (default 1)\n"
                         "  --makers  put a maker and two arms between each line and its chest\n";

    struct Options
    {
        int lines = 1000;
        int belts = 10;
        int miners = 1;
        int steps = 600;
        int warmup = 1200;
        bool blocked = false;
        bool makers = false;
    };

    bool ParseNumber(const std::string &text, int min, int max, int &value)
    {
        if (text.empty() || text.size() > 8 || text.find_first_not_of("0123456789") != std::string::npos)
        {
            return false;
        }
        value = std::stoi(text);
        return value >= min && value <= max;
    }

    bool Parse(int argc, char **argv, Options &options)
    {
        for (int i = 1; i < argc; ++i)
        {
            const std::string flag = argv[i];
            if (flag == "--blocked")
            {
                options.blocked = true;
                continue;
            }
            if (flag == "--makers")
            {
                options.makers = true;
                continue;
            }
            const std::string text = i + 1 < argc ? argv[++i] : "";
            const bool ok = flag == "--lines"    ? ParseNumber(text, 1, 1000000, options.lines)
                            : flag == "--belts"  ? ParseNumber(text, 1, 10000, options.belts)
                            : flag == "--miners" ? ParseNumber(text, 0, 5000, options.miners)
                            : flag == "--steps"  ? ParseNumber(text, 1, 100000, options.steps)
                            : flag == "--warmup" ? ParseNumber(text, 0, 1000000, options.warmup)
                                                 : false;
            if (!ok)
            {
                std::cerr << "invalid option or value: " << flag << ' ' << text << '\n' << kUsage;
                return false;
            }
        }
        if (options.miners * 2 > options.belts)
        {
            std::cerr << "each miner needs two belts of the line\n" << kUsage;
            return false;
        }
        if (static_cast<long long>(options.lines) * (options.belts + 1) > 20000000)
        {
            std::cerr << "that is more than 20 million belts\n";
            return false;
        }
        return true;
    }

    std::shared_ptr<const Catalog> MakeCatalog(bool blocked)
    {
        auto catalog = std::make_shared<Catalog>();
        std::string error;
        catalog->AddItem("item", error);
        PieceType belt;
        belt.name = "belt";
        belt.kind = PieceKind::Belt;
        belt.beltSpeed = 6;
        catalog->AddPiece(belt, error);
        PieceType miner;
        miner.name = "miner";
        miner.kind = PieceKind::Miner;
        miner.width = miner.height = 2;
        miner.mineSteps = 60;
        miner.outlet = {0, -1};
        catalog->AddPiece(miner, error);
        PieceType chest;
        chest.name = "chest";
        chest.kind = PieceKind::Chest;
        chest.capacity = blocked ? 1 : 1000000000;
        catalog->AddPiece(chest, error);
        PieceType maker;
        maker.name = "maker";
        maker.kind = PieceKind::Maker;
        maker.recipes = {catalog->AddRecipe({"recipe", {{1, 1}}, {{1, 1}}, 45}, error)};
        catalog->AddPiece(maker, error);
        PieceType arm;
        arm.name = "arm";
        arm.kind = PieceKind::Arm;
        arm.armSteps = 40;
        catalog->AddPiece(arm, error);
        return catalog;
    }
} // namespace

int main(int argc, char **argv)
{
    Options options;
    if (argc == 2 && (std::string(argv[1]) == "--help" || std::string(argv[1]) == "-h"))
    {
        std::cout << kUsage;
        return 0;
    }
    if (!Parse(argc, argv, options))
    {
        return 2;
    }

    // Each line takes three rows: the belt, and its miners below it. Lines stand in columns, about square.
    const int across = options.belts + (options.makers ? 4 : 1);
    int columns = 1;
    while (static_cast<long long>(columns) * across * columns * across <
           static_cast<long long>(options.lines) * across * 3)
    {
        ++columns;
    }
    const int rows = (options.lines + columns - 1) / columns;

    const auto now = []
    {
        return std::chrono::steady_clock::now();
    };
    const auto msSince = [&now](auto start)
    {
        return std::chrono::duration<double, std::milli>(now() - start).count();
    };

    const auto buildStart = now();
    GridSim sim(MakeCatalog(options.blocked), columns * across, rows * 3);
    std::vector<ItemStack> left;
    for (int line = 0; line < options.lines; ++line)
    {
        const TilePos start{line % columns * across, line / columns * 3};
        for (int belt = 0; belt < options.belts; ++belt)
        {
            sim.Place(1, start + TilePos{belt, 0}, Direction::East, left);
        }
        if (options.makers)
        {
            sim.Place(5, start + TilePos{options.belts, 0}, Direction::East, left);
            sim.Place(4, start + TilePos{options.belts + 1, 0}, Direction::North, left);
            sim.Place(5, start + TilePos{options.belts + 2, 0}, Direction::East, left);
        }
        sim.Place(3, start + TilePos{across - 1, 0}, Direction::North, left);
        for (int miner = 0; miner < options.miners; ++miner)
        {
            const TilePos at = start + TilePos{miner * 2, 1};
            sim.SetDeposit(at, {1, Deposit::Endless});
            sim.Place(2, at, Direction::North, left);
        }
    }
    const double buildMs = msSince(buildStart);

    for (int i = 0; i < options.warmup; ++i)
    {
        sim.Step();
    }
    std::vector<double> samples;
    samples.reserve(static_cast<std::size_t>(options.steps));
    for (int i = 0; i < options.steps; ++i)
    {
        const auto start = now();
        sim.Step();
        samples.push_back(msSince(start));
    }
    if (const std::string mistake = sim.FindMistake(); !mistake.empty())
    {
        std::cerr << mistake << '\n';
        return 1;
    }

    const auto saveStart = now();
    const std::string saved = sim.Save();
    const double saveMs = msSince(saveStart);
    const auto loadStart = now();
    std::string error;
    if (!GridSim::Load(MakeCatalog(options.blocked), saved, error))
    {
        std::cerr << error << '\n';
        return 1;
    }
    const double loadMs = msSince(loadStart);

    const GridSim::Counts counts = sim.Count();
    std::cout << std::fixed;
    std::cout.precision(4);
    std::cout << "{\n  \"benchmark\": \"grid\",\n"
              << "  \"config\": {\"lines\": " << options.lines << ", \"belts\": " << options.belts
              << ", \"miners\": " << options.miners << ", \"steps\": " << options.steps
              << ", \"warmup\": " << options.warmup << ", \"blocked\": " << (options.blocked ? "true" : "false")
              << ", \"makers\": " << (options.makers ? "true" : "false") << "},\n"
              << "  \"grid\": {\"width\": " << sim.Width() << ", \"height\": " << sim.Height()
              << ", \"belts\": " << counts.belts << ", \"miners\": " << counts.miners
              << ", \"chests\": " << counts.chests << ", \"makers\": " << counts.makers << ", \"arms\": " << counts.arms
              << ", \"arms_awake\": " << counts.armsAwake << ", \"items_on_belts\": " << counts.itemsOnBelts
              << ", \"lines_awake\": " << counts.linesAwake << ", \"build_ms\": " << buildMs << "},\n"
              << "  \"save\": {\"bytes\": " << saved.size() << ", \"save_ms\": " << saveMs
              << ", \"load_ms\": " << loadMs << "},\n"
              << "  \"step\": {";
    SystemTimings::WriteSummaryJsonFields(std::cout, SystemTimings::SummarizeSamples("step", std::move(samples)),
                                          "ms_per_step");
    std::cout << "}\n}\n";
    return 0;
}

/**
 * @file RenderCompare.cpp
 * @brief imhotep-render-compare: checks a captured frame against its golden reference image
 *
 * Program contract:
 *   imhotep-render-compare <actual> <reference.png> --out-dir <dir> [--channel-delta <0-255>]
 *                          [--max-diff-fraction <0-1>] [--update]
 * Exit 0 when the images match, the reference was updated, or there is no reference yet
 * (prints RENDER_TEST_SKIPPED, which CTest reports as skipped). Exit 1 on a mismatch, after
 * writing actual.png, diff.png and compare.png (reference | actual | diff) to the output directory.
 * Exit 2 on bad arguments or unreadable images.
 */

#include "util/ImageCompare.h"

#include <cstdlib>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <string>

namespace
{
    int Usage()
    {
        std::cerr << "Usage: imhotep-render-compare <actual> <reference.png> --out-dir <dir> "
                     "[--channel-delta <0-255>] [--max-diff-fraction <0-1>] [--update]\n";
        return 2;
    }
}

int main(int argc, char *argv[])
{
    std::string actualPath;
    std::string referencePath;
    std::string outDir;
    bool update = false;
    ImageCompare::Tolerance tolerance;

    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        if (arg == "--out-dir" && i + 1 < argc)
        {
            outDir = argv[++i];
        }
        else if (arg == "--channel-delta" && i + 1 < argc)
        {
            tolerance.channelDelta = std::atoi(argv[++i]);
            if (tolerance.channelDelta < 0 || tolerance.channelDelta > 255)
            {
                return Usage();
            }
        }
        else if (arg == "--max-diff-fraction" && i + 1 < argc)
        {
            tolerance.maxDifferingFraction = std::atof(argv[++i]);
            if (tolerance.maxDifferingFraction < 0.0 || tolerance.maxDifferingFraction > 1.0)
            {
                return Usage();
            }
        }
        else if (arg == "--update")
        {
            update = true;
        }
        else if (!arg.empty() && arg[0] != '-' && actualPath.empty())
        {
            actualPath = arg;
        }
        else if (!arg.empty() && arg[0] != '-' && referencePath.empty())
        {
            referencePath = arg;
        }
        else
        {
            return Usage();
        }
    }
    if (actualPath.empty() || referencePath.empty() || outDir.empty())
    {
        return Usage();
    }

    std::string error;
    ImageCompare::Image actual;
    if (!ImageCompare::Load(actualPath, actual, error))
    {
        std::cerr << "[RenderCompare] FAIL: " << error << '\n';
        return 2;
    }
    const std::string actualPng = (std::filesystem::path(outDir) / "actual.png").string();
    if (!ImageCompare::WritePNG(actualPng, actual, error))
    {
        std::cerr << "[RenderCompare] FAIL: " << error << '\n';
        return 2;
    }

    if (update)
    {
        if (!ImageCompare::WritePNG(referencePath, actual, error))
        {
            std::cerr << "[RenderCompare] FAIL: " << error << '\n';
            return 2;
        }
        std::cout << "[RenderCompare] UPDATED reference " << referencePath << " (" << actual.width << "x"
                  << actual.height << ")\n";
        return 0;
    }

    std::error_code filesystemError;
    if (!std::filesystem::exists(referencePath, filesystemError))
    {
        std::cout << "RENDER_TEST_SKIPPED: no reference image for this platform yet: " << referencePath << '\n'
                  << "  Capture: " << actualPng << '\n'
                  << "  If the capture looks right, run scripts/render-tests.sh --update and commit the new reference.\n";
        return 0;
    }

    ImageCompare::Image reference;
    if (!ImageCompare::Load(referencePath, reference, error))
    {
        std::cerr << "[RenderCompare] FAIL: " << error << '\n';
        return 2;
    }

    const ImageCompare::Result result = ImageCompare::Compare(actual, reference, tolerance);
    if (!result.sizeMatches)
    {
        std::cerr << "[RenderCompare] FAIL: size " << actual.width << "x" << actual.height
                  << " does not match reference " << reference.width << "x" << reference.height << '\n'
                  << "  Reference: " << referencePath << "\n  Actual:    " << actualPng << '\n';
        return 1;
    }

    std::cout << std::fixed << std::setprecision(4) << "[RenderCompare] " << (result.passed ? "PASS" : "FAIL")
              << ": " << result.differingPixels << " of " << result.totalPixels << " pixels differ ("
              << result.DifferingFraction() * 100.0 << "%, limit " << tolerance.maxDifferingFraction * 100.0
              << "%), largest channel change " << result.maxChannelDelta << " (limit " << tolerance.channelDelta
              << ")\n";
    if (result.passed)
    {
        return 0;
    }

    const std::string diffPng = (std::filesystem::path(outDir) / "diff.png").string();
    const std::string comparePng = (std::filesystem::path(outDir) / "compare.png").string();
    const ImageCompare::Image sideBySide = ImageCompare::SideBySide({&reference, &actual, &result.diff});
    if (!ImageCompare::WritePNG(diffPng, result.diff, error) ||
        !ImageCompare::WritePNG(comparePng, sideBySide, error))
    {
        std::cerr << "[RenderCompare] could not write diff images: " << error << '\n';
    }
    std::cerr << "  Reference: " << referencePath << "\n  Actual:    " << actualPng << "\n  Diff:      " << diffPng
              << " (changed pixels in magenta)\n  Side by side (reference | actual | diff): " << comparePng << '\n'
              << "  If the change is intended, run scripts/render-tests.sh --update and commit the new reference.\n";
    return 1;
}

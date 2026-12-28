/** @file TerrainHeightTests.cpp Terrain heights: today's "folds" stay exactly as they are, what "peaks" adds, and the valley. */

#include "systems/TerrainHeight.h"
#include "systems/TiledBackgroundRenderer.h"
#include "util/Shader.h" // TiledBackgroundRenderer.h only names it

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace
{
    // VaporQube's settings (res/scripts/backgrounds/TiledBackground.lua).
    const TerrainNoiseSettings FoldsNoise{1.0f / 100.0f, 0.88f};
    const TerrainNoiseSettings PeaksNoise{1.0f / 110.0f, 0.4f};
    const TerrainValleySettings Valley{1.0f, 60.0f, 40.0f, 0.02f};

    std::vector<std::uint16_t> Tile(const TerrainHeights &heights, float originX, float originZ, float size, int resolution)
    {
        std::vector<std::uint16_t> tile;
        FillHeightTile(heights, originX, originZ, size, resolution, tile);
        return tile;
    }

    /// Average height change over a step, along X or along Z, in the area VaporQube shows.
    float AverageChange(const TerrainHeights &heights, float stepX, float stepZ)
    {
        float sum = 0.0f;
        int count = 0;
        for (float z = -600.0f; z <= 0.0f; z += 17.0f)
        {
            for (float x = -300.0f; x <= 300.0f; x += 17.0f)
            {
                sum += std::abs(heights(x + stepX, z + stepZ) - heights(x, z));
                count++;
            }
        }
        return sum / static_cast<float>(count);
    }
}

TEST_CASE("The first terrain is the default")
{
    CHECK(TiledBackgroundConfig{}.mountainSource == TerrainSource::Folds);
    CHECK_FALSE(TiledBackgroundConfig{}.mountainOcclusion);
}

TEST_CASE("Folds keep the heights they had before other sources existed")
{
    // Written by the generator as it was in commit 22ec05d, for X -256 to 256 and Z -256 to 0. If this fails, VaporQube's
    // mountains have changed: fix the code, not the numbers.
    static constexpr std::uint16_t Left[64] = {
        12849,  9610,  9601,  9769,  8354,  6062,  1063,   174,
        12884,  9608,  9567,  9721,  8294,  6003,  1052,   172,
        12922,  9612,  9538,  9676,  8230,  5946,  1041,   170,
        13013,  9657,  9552,  9655,  8168,  5878,  1025,   167,
        13141,  9727,  9596,  9654,  8115,  5828,  1026,   165,
        13301,  9838,  9687,  9693,  8098,  5747,   989,   161,
        13511, 10039,  9880,  9834,  8168,  5739,   971,   156,
        13709, 10220, 10049,  9962,  8275,  5786,   964,   152};
    static constexpr std::uint16_t Right[64] = {
          174,  1088,  6425,  3775,  3634,  3641,  4155,  4065,
          172,  1077,  6355,  3732,  3590,  3600,  4112,  4015,
          170,  1064,  6280,  3685,  3545,  3554,  4057,  3960,
          167,  1047,  6172,  3618,  3480,  3485,  3976,  3885,
          165,  1027,  6049,  3542,  3404,  3407,  3885,  3801,
          161,  1003,  5905,  3455,  3320,  3325,  3794,  3712,
          156,   972,  5708,  3323,  3207,  3236,  3698,  3610,
          152,   948,  5560,  3218,  3117,  3143,  3587,  3498};

    const TerrainHeights folds = WithValley(MakeTerrainNoise(TerrainSource::Folds, FoldsNoise), Valley);
    const auto left = Tile(folds, -256.0f, -256.0f, 256.0f, 8);
    const auto right = Tile(folds, 0.0f, -256.0f, 256.0f, 8);

    for (std::size_t i = 0; i < 64; i++)
    {
        // Compilers may round the last bits differently: 4 of 65535 is 0.015 units on a mountain 240 high.
        CHECK_MESSAGE(std::abs(left[i] - Left[i]) <= 4, "left ", i, ": ", left[i], " instead of ", Left[i]);
        CHECK_MESSAGE(std::abs(right[i] - Right[i]) <= 4, "right ", i, ": ", right[i], " instead of ", Right[i]);
    }
}

TEST_CASE("Peaks vary as much front to back as side to side, folds don't")
{
    const TerrainHeights folds = MakeTerrainNoise(TerrainSource::Folds, FoldsNoise);
    const TerrainHeights peaks = MakeTerrainNoise(TerrainSource::Peaks, PeaksNoise);

    CHECK(AverageChange(folds, 0.0f, 25.0f) < 0.3f * AverageChange(folds, 25.0f, 0.0f));

    const float ratio = AverageChange(peaks, 0.0f, 25.0f) / AverageChange(peaks, 25.0f, 0.0f);
    CHECK(ratio > 0.7f);
    CHECK(ratio < 1.4f);
}

TEST_CASE("Every source repeats itself and stays between 0 and 1")
{
    for (const TerrainSource source : {TerrainSource::Folds, TerrainSource::Peaks})
    {
        const TerrainHeights heights = MakeTerrainNoise(source, {0.01f, 1.0f});
        float highest = 0.0f;
        for (float z = -900.0f; z <= 900.0f; z += 37.0f)
        {
            for (float x = -900.0f; x <= 900.0f; x += 37.0f)
            {
                const float height = heights(x, z);
                REQUIRE(height >= 0.0f);
                REQUIRE(height <= 1.0f);
                REQUIRE(height == heights(x, z));
                highest = std::max(highest, height);
            }
        }
        CHECK(highest > 0.1f);
        CHECK(MakeTerrainNoise(source, {0.0f, 1.0f})(120.0f, -80.0f) == 0.0f);
    }
}

TEST_CASE("Any function can be a source, with a valley and in tiles")
{
    // A ramp along Z stands in for a height map.
    const TerrainHeights ramp = [](float, float worldZ) { return worldZ / 100.0f; };

    const TerrainHeights valley = WithValley(ramp, {1.0f, 60.0f, 40.0f, 0.1f});
    CHECK(valley(0.0f, 50.0f) == doctest::Approx(0.05f));
    CHECK(valley(60.0f, 50.0f) == doctest::Approx(0.275f));
    CHECK(valley(100.0f, 50.0f) == doctest::Approx(0.5f));
    CHECK(valley(-100.0f, 50.0f) == doctest::Approx(0.5f));
    CHECK(WithValley(ramp, {})(0.0f, 50.0f) == 0.5f);

    // Rows run along Z, edges included; heights outside 0 to 1 are cut off.
    CHECK(Tile(ramp, 0.0f, 0.0f, 200.0f, 3) == std::vector<std::uint16_t>{0, 0, 0, 65535, 65535, 65535, 65535, 65535, 65535});
    CHECK(Tile(ramp, 0.0f, 50.0f, 10.0f, 1) == std::vector<std::uint16_t>{32768});
}

TEST_CASE("Neighbouring tiles share the heights on their edge")
{
    const TerrainHeights peaks = MakeTerrainNoise(TerrainSource::Peaks, PeaksNoise);
    const auto west = Tile(peaks, -128.0f, -256.0f, 128.0f, 16);
    const auto east = Tile(peaks, 0.0f, -256.0f, 128.0f, 16);
    for (std::size_t row = 0; row < 16; row++)
    {
        CHECK(west[row * 16 + 15] == east[row * 16]);
    }
}

TEST_CASE("Sources have names for scripts")
{
    CHECK(TerrainSourceFromName("folds") == TerrainSource::Folds);
    CHECK(TerrainSourceFromName("peaks") == TerrainSource::Peaks);
    CHECK_FALSE(TerrainSourceFromName("Peaks").has_value());
}

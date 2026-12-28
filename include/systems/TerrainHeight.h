/**
 * @file TerrainHeight.h
 * @brief Where the height of the terrain comes from
 *
 * A terrain is a function from a world position to a height between 0 (flat) and 1 (highest). The tiled background
 * samples it into its height tiles and never asks how the number was made, so a new source (such as a height map
 * image) is one more function that returns a TerrainHeights. No OpenGL here.
 */

#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

/// Height in [0..1] at a world position. The same position must always give the same height.
using TerrainHeights = std::function<float(float worldX, float worldZ)>;

/// Built-in sources
enum class TerrainSource
{
    Folds, ///< Long folds that run away from the camera. The first terrain, and the default
    Peaks  ///< Separate peaks and passes in every direction
};

/// Source for its name in scripts ("folds" or "peaks"), or nothing for a name that isn't one
std::optional<TerrainSource> TerrainSourceFromName(const std::string &name);

/// How a noise source looks
struct TerrainNoiseSettings
{
    float scale = 0.0f;  ///< World units to noise space (1 / feature size); 0 is flat
    float detail = 0.0f; ///< [0..1] 0 = smooth hills, 1 = sharp ridges
};

/// Heights of a built-in source
TerrainHeights MakeTerrainNoise(TerrainSource source, const TerrainNoiseSettings &settings);

/// Flat valley along X = 0 with a range on each side
struct TerrainValleySettings
{
    float strength = 0.0f;   ///< [0..1] 0 = no valley
    float halfWidth = 0.0f;  ///< World units from X = 0 to the middle of the slope
    float slopeWidth = 0.0f; ///< World units the slope takes on each side of halfWidth
    float base = 0.0f;       ///< [0..1] Share of the height that is left in the valley
};

/// The same terrain with a valley in it. Works on any source
TerrainHeights WithValley(TerrainHeights heights, const TerrainValleySettings &valley);

/**
 * @brief Sample a square tile into 16-bit heights, edge to edge, row by row along Z
 * @param resolution Samples per side; neighbouring tiles share the samples on their common edge
 */
void FillHeightTile(const TerrainHeights &heights, float originX, float originZ, float tileSize, int resolution,
                    std::vector<std::uint16_t> &outHeights);

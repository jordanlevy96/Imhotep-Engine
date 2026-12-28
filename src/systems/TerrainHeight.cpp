/** @file TerrainHeight.cpp Built-in terrain heights: value noise folds, gradient noise peaks, and the valley between two ranges. */

#include "systems/TerrainHeight.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace
{
    float Clamp01(float x)
    {
        return std::clamp(x, 0.0f, 1.0f);
    }

    std::uint32_t Hash2D(std::int32_t x, std::int32_t y)
    {
        // FNV-1a style. Neighbouring y values give almost the same low bits, which is what makes Folds run along Z.
        std::uint32_t h = 2166136261u;
        h = (h ^ static_cast<std::uint32_t>(x)) * 16777619u;
        h = (h ^ static_cast<std::uint32_t>(y)) * 16777619u;
        return h;
    }

    std::uint32_t MixedHash2D(std::int32_t x, std::int32_t y)
    {
        // MurmurHash3's last step: every input bit reaches every output bit, so neighbours are unrelated.
        std::uint32_t h = Hash2D(x, y);
        h = (h ^ (h >> 16)) * 0x85ebca6bu;
        h = (h ^ (h >> 13)) * 0xc2b2ae35u;
        return h ^ (h >> 16);
    }

    float Hash01(std::int32_t x, std::int32_t y)
    {
        // 24-bit mantissa for stable [0..1) float conversion.
        const std::uint32_t h = Hash2D(x, y);
        return static_cast<float>(h & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
    }

    float Fade(float t)
    {
        // Smoothstep polynomial used in classic value noise.
        return t * t * (3.0f - 2.0f * t);
    }

    float Lerp(float a, float b, float t)
    {
        return a + (b - a) * t;
    }

    /// Noise in [0..1], 0.5 on average
    using Noise2D = float (*)(float x, float y);

    float ValueNoise2D(float x, float y)
    {
        const std::int32_t xi = static_cast<std::int32_t>(std::floor(x));
        const std::int32_t yi = static_cast<std::int32_t>(std::floor(y));
        const float xf = x - static_cast<float>(xi);
        const float yf = y - static_cast<float>(yi);

        const float a = Hash01(xi, yi);
        const float b = Hash01(xi + 1, yi);
        const float c = Hash01(xi, yi + 1);
        const float d = Hash01(xi + 1, yi + 1);

        const float u = Fade(xf);
        const float v = Fade(yf);

        return Lerp(Lerp(a, b, u), Lerp(c, d, u), v);
    }

    float GradientNoise2D(float x, float y)
    {
        // Perlin noise: a random slope at each grid point instead of a random height, so no grid shows through.
        const std::int32_t xi = static_cast<std::int32_t>(std::floor(x));
        const std::int32_t yi = static_cast<std::int32_t>(std::floor(y));
        const float xf = x - static_cast<float>(xi);
        const float yf = y - static_cast<float>(yi);

        const auto corner = [&](std::int32_t dx, std::int32_t dy)
        {
            constexpr float Diagonal = 0.70710678f;
            constexpr float Slopes[8][2] = {{1.0f, 0.0f}, {Diagonal, Diagonal}, {0.0f, 1.0f}, {-Diagonal, Diagonal},
                                            {-1.0f, 0.0f}, {-Diagonal, -Diagonal}, {0.0f, -1.0f}, {Diagonal, -Diagonal}};
            const float *slope = Slopes[MixedHash2D(xi + dx, yi + dy) & 7u];
            return slope[0] * (xf - static_cast<float>(dx)) + slope[1] * (yf - static_cast<float>(dy));
        };

        // Quintic fade: no creases in the slope along grid lines.
        const float u = xf * xf * xf * (xf * (xf * 6.0f - 15.0f) + 10.0f);
        const float v = yf * yf * yf * (yf * (yf * 6.0f - 15.0f) + 10.0f);

        const float n = Lerp(Lerp(corner(0, 0), corner(1, 0), u), Lerp(corner(0, 1), corner(1, 1), u), v);
        return Clamp01(0.5f + n * 0.70710678f); // n is within +-sqrt(0.5)
    }

    template <Noise2D Noise>
    float Fbm2D(float x, float y, int octaves)
    {
        float v = 0.0f;
        float a = 0.5f;
        float f = 1.0f;
        for (int i = 0; i < octaves; i++)
        {
            v += a * Noise(x * f, y * f);
            f *= 2.0f;
            a *= 0.5f;
        }
        return v;
    }

    template <Noise2D Noise>
    float RidgedFbm2D(float x, float y, int octaves)
    {
        // Ridged multifractal style noise (good for mountain-like silhouettes).
        // Produces sharper peaks than plain FBM.
        float v = 0.0f;
        float a = 0.5f;
        float f = 1.0f;
        float weight = 1.0f;

        for (int i = 0; i < octaves; i++)
        {
            float n = Noise(x * f, y * f);
            // Map [0..1] to ridges: peak at 0.5, valleys at 0 and 1.
            float ridge = 1.0f - std::abs(2.0f * n - 1.0f);
            ridge = ridge * ridge; // sharpen

            ridge *= weight;
            weight = std::clamp(ridge * 2.0f, 0.0f, 1.0f);

            v += ridge * a;
            f *= 2.0f;
            a *= 0.5f;
        }

        return v;
    }

    /**
     * Mountain shape shared by the noise sources:
     * - a low-frequency range mask (broad massing)
     * - a high-frequency ridge field (peaks / crags)
     *
     * Detail (ruggedness) blends between smooth hills (0) and sharp ridges (1). As it increases, so does the ridge
     * frequency, so distant silhouettes read less like a smooth band.
     */
    template <Noise2D Noise>
    float MountainHeight(float nx, float nz, float ruggedness)
    {
        const float rangeMask = std::pow(Clamp01(Fbm2D<Noise>(nx * 0.25f, nz * 0.25f, 3)), 1.35f);

        const float warpAmp = ruggedness * 0.75f;
        const float wx = (Fbm2D<Noise>(nx * 0.50f + 10.1f, nz * 0.50f + 32.7f, 2) - 0.5f) * warpAmp;
        const float wz = (Fbm2D<Noise>(nx * 0.50f + 91.7f, nz * 0.50f + 7.3f, 2) - 0.5f) * warpAmp;

        const float smooth = Fbm2D<Noise>(nx + wx, nz + wz, 4);

        const float ridgeFreq = Lerp(1.0f, 4.0f, ruggedness);
        const float ridged = RidgedFbm2D<Noise>((nx + wx) * ridgeFreq + 12.3f, (nz + wz) * ridgeFreq + 4.7f, 5);

        float n = Lerp(smooth, ridged, ruggedness);
        n *= (0.35f + 0.65f * rangeMask);

        // Final shaping: emphasize peaks while keeping valleys near the horizon flatter.
        return Clamp01(std::pow(Clamp01(n), 1.85f));
    }
}

std::optional<TerrainSource> TerrainSourceFromName(const std::string &name)
{
    if (name == "folds")
    {
        return TerrainSource::Folds;
    }
    if (name == "peaks")
    {
        return TerrainSource::Peaks;
    }
    return std::nullopt;
}

TerrainHeights MakeTerrainNoise(TerrainSource source, const TerrainNoiseSettings &settings)
{
    if (settings.scale <= 0.0f)
    {
        return [](float, float) { return 0.0f; };
    }

    const float scale = settings.scale;
    const float ruggedness = Clamp01(settings.detail);
    const auto shape = source == TerrainSource::Peaks ? &MountainHeight<GradientNoise2D> : &MountainHeight<ValueNoise2D>;
    return [=](float worldX, float worldZ) { return shape(worldX * scale, worldZ * scale, ruggedness); };
}

TerrainHeights WithValley(TerrainHeights heights, const TerrainValleySettings &valley)
{
    if (valley.strength <= 0.0f)
    {
        return heights;
    }

    const float strength = Clamp01(valley.strength);
    const float halfWidth = std::max(0.0f, valley.halfWidth);
    const float slopeWidth = std::max(0.0001f, valley.slopeWidth);
    const float base = Clamp01(valley.base);

    // A slope at least as wide as the valley makes a smooth bowl; a narrower one leaves a flat band in the middle.
    const float start = std::max(0.0f, halfWidth - slopeWidth);
    const float end = halfWidth + slopeWidth;
    const float denom = std::max(end - start, 0.0001f);

    return [=, heights = std::move(heights)](float worldX, float worldZ)
    {
        const float t = Fade(Clamp01((std::abs(worldX) - start) / denom));
        const float mask = Lerp(base, 1.0f, t);
        return Clamp01(heights(worldX, worldZ) * Lerp(1.0f, mask, strength));
    };
}

void FillHeightTile(const TerrainHeights &heights, float originX, float originZ, float tileSize, int resolution,
                    std::vector<std::uint16_t> &outHeights)
{
    outHeights.resize(static_cast<std::size_t>(resolution) * static_cast<std::size_t>(resolution));

    const auto offset = [&](int i)
    {
        const float t = (resolution == 1) ? 0.0f : (static_cast<float>(i) / static_cast<float>(resolution - 1));
        return t * tileSize;
    };

    std::size_t out = 0;
    for (int row = 0; row < resolution; row++)
    {
        const float worldZ = originZ + offset(row);
        for (int column = 0; column < resolution; column++)
        {
            const float height = heights(originX + offset(column), worldZ);
            outHeights[out++] = static_cast<std::uint16_t>(std::lround(Clamp01(height) * 65535.0f));
        }
    }
}

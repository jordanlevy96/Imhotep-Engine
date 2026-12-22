/**
 * @file ImageCompare.h
 * @brief CPU-only image loading, tolerant comparison and diff images for golden-image render tests
 *
 * No OpenGL or engine dependency, so the render-compare tool and headless unit tests can use it.
 */

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ImageCompare
{
    /** @brief 8-bit RGB image, rows top to bottom. */
    struct Image
    {
        int width = 0;
        int height = 0;
        std::vector<std::uint8_t> rgb;

        bool Empty() const { return width <= 0 || height <= 0 || rgb.empty(); }
    };

    /** @brief How different two images may be and still count as a match. */
    struct Tolerance
    {
        /** A pixel differs when any channel moves by more than this (0-255). */
        int channelDelta = 8;
        /** The images match while at most this fraction of pixels differ (0.0-1.0). */
        double maxDifferingFraction = 0.0002;
    };

    /** @brief Outcome of comparing an actual image against a reference. */
    struct Result
    {
        bool sizeMatches = false;
        bool passed = false;
        std::uint64_t differingPixels = 0;
        std::uint64_t totalPixels = 0;
        int maxChannelDelta = 0;
        /** Differing pixels highlighted over a dimmed copy of the reference (empty on size mismatch). */
        Image diff;

        double DifferingFraction() const
        {
            return totalPixels == 0 ? 0.0 : static_cast<double>(differingPixels) / static_cast<double>(totalPixels);
        }
    };

    /**
     * @brief Load a PNG, JPEG or PPM file as RGB
     * @return false with @p error set when the file is missing or unreadable
     */
    bool Load(const std::string &path, Image &image, std::string &error);

    /** @brief Write an image as PNG, creating parent directories. */
    bool WritePNG(const std::string &path, const Image &image, std::string &error);

    /** @brief Compare @p actual against @p reference using @p tolerance. */
    Result Compare(const Image &actual, const Image &reference, const Tolerance &tolerance);

    /**
     * @brief Place images side by side (reference | actual | diff) on a dark background for review
     * @note Images of different sizes are top-aligned.
     */
    Image SideBySide(const std::vector<const Image *> &images, int gap = 16);
}

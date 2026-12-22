/**
 * @file ImageCompare.cpp
 * @brief Image loading, tolerant comparison and diff images for golden-image render tests
 */

#include "util/ImageCompare.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>

// Private copies of stb so this library never clashes with the ones compiled into core.
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

namespace ImageCompare
{
    bool Load(const std::string &path, Image &image, std::string &error)
    {
        image = Image{};
        int width = 0;
        int height = 0;
        int channels = 0;
        unsigned char *pixels = stbi_load(path.c_str(), &width, &height, &channels, 3);
        if (!pixels)
        {
            const char *reason = stbi_failure_reason();
            error = "cannot read image " + path + (reason ? std::string(" (") + reason + ")" : std::string());
            return false;
        }
        image.width = width;
        image.height = height;
        image.rgb.assign(pixels, pixels + static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3);
        stbi_image_free(pixels);
        return true;
    }

    bool WritePNG(const std::string &path, const Image &image, std::string &error)
    {
        if (image.Empty())
        {
            error = "cannot write an empty image to " + path;
            return false;
        }
        std::error_code filesystemError;
        const std::filesystem::path parent = std::filesystem::path(path).parent_path();
        if (!parent.empty())
        {
            std::filesystem::create_directories(parent, filesystemError);
        }
        if (!stbi_write_png(path.c_str(), image.width, image.height, 3, image.rgb.data(), image.width * 3))
        {
            error = "cannot write PNG " + path;
            return false;
        }
        return true;
    }

    Result Compare(const Image &actual, const Image &reference, const Tolerance &tolerance)
    {
        Result result;
        result.sizeMatches = !actual.Empty() && actual.width == reference.width && actual.height == reference.height &&
                             actual.rgb.size() == reference.rgb.size();
        if (!result.sizeMatches)
        {
            return result;
        }

        result.totalPixels = static_cast<std::uint64_t>(actual.width) * static_cast<std::uint64_t>(actual.height);
        result.diff.width = actual.width;
        result.diff.height = actual.height;
        result.diff.rgb.resize(actual.rgb.size());

        for (std::size_t index = 0; index < actual.rgb.size(); index += 3)
        {
            int pixelDelta = 0;
            for (std::size_t channel = 0; channel < 3; ++channel)
            {
                const int delta = std::abs(static_cast<int>(actual.rgb[index + channel]) -
                                           static_cast<int>(reference.rgb[index + channel]));
                pixelDelta = std::max(pixelDelta, delta);
            }
            result.maxChannelDelta = std::max(result.maxChannelDelta, pixelDelta);

            if (pixelDelta > tolerance.channelDelta)
            {
                ++result.differingPixels;
                result.diff.rgb[index] = 255;
                result.diff.rgb[index + 1] = 0;
                result.diff.rgb[index + 2] = 255;
            }
            else
            {
                // Dimmed grayscale reference, so the highlighted pixels stand out.
                const int luma = (reference.rgb[index] * 77 + reference.rgb[index + 1] * 150 +
                                  reference.rgb[index + 2] * 29) >> 8;
                const auto dimmed = static_cast<std::uint8_t>(luma * 35 / 100);
                result.diff.rgb[index] = dimmed;
                result.diff.rgb[index + 1] = dimmed;
                result.diff.rgb[index + 2] = dimmed;
            }
        }

        result.passed = result.DifferingFraction() <= tolerance.maxDifferingFraction;
        return result;
    }

    Image SideBySide(const std::vector<const Image *> &images, int gap)
    {
        Image combined;
        for (const Image *image : images)
        {
            if (!image || image->Empty())
            {
                continue;
            }
            combined.width += image->width + (combined.width > 0 ? gap : 0);
            combined.height = std::max(combined.height, image->height);
        }
        if (combined.width <= 0 || combined.height <= 0)
        {
            return Image{};
        }

        combined.rgb.assign(static_cast<std::size_t>(combined.width) * static_cast<std::size_t>(combined.height) * 3,
                            24);
        int offsetX = 0;
        for (const Image *image : images)
        {
            if (!image || image->Empty())
            {
                continue;
            }
            const std::size_t rowBytes = static_cast<std::size_t>(image->width) * 3;
            for (int row = 0; row < image->height; ++row)
            {
                std::copy_n(image->rgb.begin() + static_cast<std::ptrdiff_t>(row * rowBytes), rowBytes,
                            combined.rgb.begin() +
                                static_cast<std::ptrdiff_t>((static_cast<std::size_t>(row) * combined.width + offsetX) * 3));
            }
            offsetX += image->width + gap;
        }
        return combined;
    }
}

/** @file ImageCompareTests.cpp Tolerance, diff and PNG round trip for the render-test image comparison. */

#include "util/ImageCompare.h"

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

namespace
{
    void Require(bool condition, const std::string &message)
    {
        if (!condition)
        {
            throw std::runtime_error(message);
        }
    }

    ImageCompare::Image Solid(int width, int height, std::uint8_t r, std::uint8_t g, std::uint8_t b)
    {
        ImageCompare::Image image;
        image.width = width;
        image.height = height;
        image.rgb.resize(static_cast<std::size_t>(width) * height * 3);
        for (std::size_t i = 0; i < image.rgb.size(); i += 3)
        {
            image.rgb[i] = r;
            image.rgb[i + 1] = g;
            image.rgb[i + 2] = b;
        }
        return image;
    }

    void SetPixel(ImageCompare::Image &image, int x, int y, std::uint8_t r, std::uint8_t g, std::uint8_t b)
    {
        const std::size_t index = (static_cast<std::size_t>(y) * image.width + x) * 3;
        image.rgb[index] = r;
        image.rgb[index + 1] = g;
        image.rgb[index + 2] = b;
    }
}

int main()
{
    try
    {
        const ImageCompare::Tolerance tolerance{8, 0.01};
        const ImageCompare::Image reference = Solid(100, 100, 40, 80, 120);

        ImageCompare::Result same = ImageCompare::Compare(reference, reference, tolerance);
        Require(same.passed && same.differingPixels == 0 && same.maxChannelDelta == 0, "identical images must match");

        ImageCompare::Image noisy = Solid(100, 100, 46, 74, 120);
        ImageCompare::Result withinDelta = ImageCompare::Compare(noisy, reference, tolerance);
        Require(withinDelta.passed && withinDelta.differingPixels == 0 && withinDelta.maxChannelDelta == 6,
                "changes within the channel tolerance must not count");

        ImageCompare::Image fewChanged = reference;
        for (int x = 0; x < 50; ++x)
        {
            SetPixel(fewChanged, x, 0, 255, 255, 255);
        }
        ImageCompare::Result underLimit = ImageCompare::Compare(fewChanged, reference, tolerance);
        Require(underLimit.passed && underLimit.differingPixels == 50, "0.5% changed pixels must pass a 1% limit");
        Require(underLimit.diff.rgb[0] == 255 && underLimit.diff.rgb[1] == 0 && underLimit.diff.rgb[2] == 255,
                "changed pixels must be magenta in the diff");

        ImageCompare::Image manyChanged = reference;
        for (int x = 0; x < 100; ++x)
        {
            SetPixel(manyChanged, x, 0, 255, 255, 255);
            SetPixel(manyChanged, x, 1, 255, 255, 255);
        }
        ImageCompare::Result overLimit = ImageCompare::Compare(manyChanged, reference, tolerance);
        Require(!overLimit.passed && overLimit.differingPixels == 200, "2% changed pixels must fail a 1% limit");

        ImageCompare::Result wrongSize = ImageCompare::Compare(Solid(50, 100, 40, 80, 120), reference, tolerance);
        Require(!wrongSize.sizeMatches && !wrongSize.passed, "different sizes must fail");

        const ImageCompare::Image strip = ImageCompare::SideBySide({&reference, &noisy}, 10);
        Require(strip.width == 210 && strip.height == 100, "side by side must place images in a row with a gap");

        const auto path = std::filesystem::temp_directory_path() / "imhotep-image-compare" / "roundtrip.png";
        std::string error;
        Require(ImageCompare::WritePNG(path.string(), manyChanged, error), "PNG write failed: " + error);
        ImageCompare::Image loaded;
        Require(ImageCompare::Load(path.string(), loaded, error), "PNG read failed: " + error);
        Require(ImageCompare::Compare(loaded, manyChanged, ImageCompare::Tolerance{0, 0.0}).passed,
                "PNG round trip must be lossless");
        std::filesystem::remove_all(path.parent_path());

        Require(!ImageCompare::Load("/nonexistent/imhotep.png", loaded, error) && !error.empty(),
                "missing files must report an error");
    }
    catch (const std::exception &exception)
    {
        std::cerr << "FAIL: " << exception.what() << '\n';
        return 1;
    }
    std::cout << "PASS: image compare\n";
    return 0;
}

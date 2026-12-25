/** @file ImageCompareTests.cpp Tolerance, diff and PNG round trip for the render-test image comparison. */

#include "util/ImageCompare.h"
#include "support/TestFiles.h"

#include <doctest/doctest.h>

#include <string>

namespace
{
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

TEST_CASE("Compare counts pixels past the tolerance")
{
    const ImageCompare::Tolerance tolerance{8, 0.01};
    const ImageCompare::Image reference = Solid(100, 100, 40, 80, 120);

    ImageCompare::Result same = ImageCompare::Compare(reference, reference, tolerance);
    CHECK_MESSAGE(same.passed, "identical images must match");
    CHECK_MESSAGE(same.differingPixels == 0, "identical images must match");
    CHECK_MESSAGE(same.maxChannelDelta == 0, "identical images must match");

    ImageCompare::Image noisy = Solid(100, 100, 46, 74, 120);
    ImageCompare::Result withinDelta = ImageCompare::Compare(noisy, reference, tolerance);
    CHECK_MESSAGE(withinDelta.passed, "changes within the channel tolerance must not count");
    CHECK_MESSAGE(withinDelta.differingPixels == 0, "changes within the channel tolerance must not count");
    CHECK_MESSAGE(withinDelta.maxChannelDelta == 6, "changes within the channel tolerance must not count");

    ImageCompare::Image fewChanged = reference;
    for (int x = 0; x < 50; ++x)
    {
        SetPixel(fewChanged, x, 0, 255, 255, 255);
    }
    ImageCompare::Result underLimit = ImageCompare::Compare(fewChanged, reference, tolerance);
    CHECK_MESSAGE(underLimit.passed, "0.5% changed pixels must pass a 1% limit");
    CHECK_MESSAGE(underLimit.differingPixels == 50, "0.5% changed pixels must pass a 1% limit");
    CHECK_MESSAGE(underLimit.diff.rgb[0] == 255, "changed pixels must be magenta in the diff");
    CHECK_MESSAGE(underLimit.diff.rgb[1] == 0, "changed pixels must be magenta in the diff");
    CHECK_MESSAGE(underLimit.diff.rgb[2] == 255, "changed pixels must be magenta in the diff");

    ImageCompare::Image manyChanged = reference;
    for (int x = 0; x < 100; ++x)
    {
        SetPixel(manyChanged, x, 0, 255, 255, 255);
        SetPixel(manyChanged, x, 1, 255, 255, 255);
    }
    ImageCompare::Result overLimit = ImageCompare::Compare(manyChanged, reference, tolerance);
    CHECK_MESSAGE(!overLimit.passed, "2% changed pixels must fail a 1% limit");
    CHECK_MESSAGE(overLimit.differingPixels == 200, "2% changed pixels must fail a 1% limit");

    ImageCompare::Result wrongSize = ImageCompare::Compare(Solid(50, 100, 40, 80, 120), reference, tolerance);
    CHECK_MESSAGE(!wrongSize.sizeMatches, "different sizes must fail");
    CHECK_MESSAGE(!wrongSize.passed, "different sizes must fail");
}

TEST_CASE("SideBySide places images in a row")
{
    const ImageCompare::Image left = Solid(100, 100, 40, 80, 120);
    const ImageCompare::Image right = Solid(100, 100, 46, 74, 120);
    const ImageCompare::Image strip = ImageCompare::SideBySide({&left, &right}, 10);
    CHECK_MESSAGE(strip.width == 210, "side by side must place images in a row with a gap");
    CHECK_MESSAGE(strip.height == 100, "side by side must place images in a row with a gap");
}

TEST_CASE("PNG round trip is lossless")
{
    const TemporaryDirectory directory("imhotep-image-compare");
    const auto path = directory.Path() / "nested" / "roundtrip.png"; // WritePNG creates the folder
    ImageCompare::Image image = Solid(100, 100, 40, 80, 120);
    SetPixel(image, 3, 1, 255, 255, 255);
    std::string error;
    REQUIRE_MESSAGE(ImageCompare::WritePNG(path.string(), image, error), "PNG write failed: ", error);
    ImageCompare::Image loaded;
    REQUIRE_MESSAGE(ImageCompare::Load(path.string(), loaded, error), "PNG read failed: ", error);
    CHECK_MESSAGE(ImageCompare::Compare(loaded, image, ImageCompare::Tolerance{0, 0.0}).passed,
                  "PNG round trip must be lossless");
}

TEST_CASE("A missing file reports an error")
{
    ImageCompare::Image loaded;
    std::string error;
    CHECK_MESSAGE(!ImageCompare::Load("/nonexistent/imhotep.png", loaded, error), "missing files must report an error");
    CHECK_MESSAGE(!error.empty(), "missing files must report an error");
}

/** @file FeedbackToolsTests.cpp Building blocks of the MCP screenshot and timing tools: crop, PNG, rolling timings. */

#include "perf/SystemTimings.h"
#include "util/FrameCapture.h"
#include "util/ImageCompare.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <sstream>
#include <string>
#include <vector>

namespace
{
    /// 4x3 image where each pixel encodes its own position: (x, y, x + y).
    std::vector<std::uint8_t> Gradient(int width, int height)
    {
        std::vector<std::uint8_t> rgb;
        for (int y = 0; y < height; ++y)
        {
            for (int x = 0; x < width; ++x)
            {
                rgb.push_back(static_cast<std::uint8_t>(x * 10));
                rgb.push_back(static_cast<std::uint8_t>(y * 10));
                rgb.push_back(static_cast<std::uint8_t>(x + y));
            }
        }
        return rgb;
    }
}

TEST_CASE("Crop an RGB frame")
{
    const auto rgb = Gradient(4, 3);
    std::vector<std::uint8_t> cropped;
    std::string error;
    REQUIRE_MESSAGE(FrameCapture::CropRGB(4, 3, rgb, 1, 1, 2, 2, cropped, error), "crop failed: ", error);
    const std::vector<std::uint8_t> expected = {10, 10, 2, 20, 10, 3, 10, 20, 3, 20, 20, 4};
    CHECK_MESSAGE(cropped == expected, "crop copied the wrong pixels");
    CHECK_MESSAGE(!FrameCapture::CropRGB(4, 3, rgb, 3, 0, 2, 1, cropped, error),
                  "crop past the right edge was accepted");
    CHECK_MESSAGE(!FrameCapture::CropRGB(4, 3, rgb, 0, 0, 0, 1, cropped, error), "empty crop was accepted");
    CHECK_MESSAGE(!FrameCapture::CropRGB(4, 3, rgb, -1, 0, 1, 1, cropped, error), "negative crop was accepted");
    CHECK_MESSAGE(!FrameCapture::CropRGB(5, 3, rgb, 0, 0, 1, 1, cropped, error), "mismatched buffer was accepted");
}

TEST_CASE("PNG round trip")
{
    const auto rgb = Gradient(4, 3);
    std::string png;
    std::string error;
    REQUIRE_MESSAGE(FrameCapture::EncodePNG(4, 3, rgb, png, error), "PNG encoding failed: ", error);
    CHECK_MESSAGE(png.rfind("\x89PNG\r\n\x1a\n", 0) == 0, "encoded bytes are not a PNG");

    const auto path = std::filesystem::temp_directory_path() / "imhotep-feedback-tools-test.png";
    REQUIRE_MESSAGE(FrameCapture::WritePNG(path.string(), 4, 3, rgb, error), "PNG write failed: ", error);
    ImageCompare::Image loaded;
    const bool readBack = ImageCompare::Load(path.string(), loaded, error);
    std::filesystem::remove(path);
    REQUIRE_MESSAGE(readBack, "written PNG did not load: ", error);
    CHECK_MESSAGE(loaded.width == 4, "PNG round trip changed the pixels");
    CHECK_MESSAGE(loaded.height == 3, "PNG round trip changed the pixels");
    CHECK_MESSAGE(loaded.rgb == rgb, "PNG round trip changed the pixels");
    CHECK_MESSAGE(!FrameCapture::EncodePNG(4, 4, rgb, png, error), "PNG of mismatched size was accepted");
}

TEST_CASE("Rolling timings keep the newest samples")
{
    imhotep::perf::SystemTimings timings;
    timings.SetSampleLimit(3);
    for (int i = 1; i <= 5; ++i)
    {
        timings.Record("TweenSystem", i);
    }
    timings.Record("frame", 7.0);
    const auto summaries = timings.Summarize();
    REQUIRE_MESSAGE(summaries.size() == 2, "summaries lost first-recorded order");
    CHECK_MESSAGE(summaries[0].name == "TweenSystem", "summaries lost first-recorded order");
    CHECK_MESSAGE(summaries[0].samples == 3, "sample limit did not keep the newest three samples");
    CHECK_MESSAGE(summaries[0].meanMs == 4.0, "sample limit did not keep the newest three samples");
    CHECK_MESSAGE(summaries[0].maxMs == 5.0, "sample limit did not keep the newest three samples");

    timings.SetSampleLimit(0);
    timings.Record("TweenSystem", 6.0);
    CHECK_MESSAGE(timings.Summarize()[0].samples == 4, "limit 0 did not keep every new sample");

    std::ostringstream json;
    imhotep::perf::SystemTimings::WriteSummaryJsonFields(json, summaries[1], "ms_per_frame");
    CHECK_MESSAGE(json.str().rfind("\"ms_per_frame\": {\"mean\": 7", 0) == 0,
                  "summary JSON fields are wrong: ", json.str());
    CHECK_MESSAGE(json.str() == doctest::Contains("\"samples\": 1"), "summary JSON fields are wrong: ", json.str());
}

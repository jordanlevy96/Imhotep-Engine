/** @file FeedbackToolsTests.cpp Building blocks of the MCP screenshot and timing tools: crop, PNG, rolling timings. */

#include "perf/SystemTimings.h"
#include "util/FrameCapture.h"
#include "util/ImageCompare.h"

#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
    void Require(bool condition, const std::string &message)
    {
        if (!condition)
        {
            throw std::runtime_error(message);
        }
    }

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

    void TestCrop()
    {
        const auto rgb = Gradient(4, 3);
        std::vector<std::uint8_t> cropped;
        std::string error;
        Require(FrameCapture::CropRGB(4, 3, rgb, 1, 1, 2, 2, cropped, error), "crop failed: " + error);
        const std::vector<std::uint8_t> expected = {10, 10, 2, 20, 10, 3, 10, 20, 3, 20, 20, 4};
        Require(cropped == expected, "crop copied the wrong pixels");
        Require(!FrameCapture::CropRGB(4, 3, rgb, 3, 0, 2, 1, cropped, error), "crop past the right edge was accepted");
        Require(!FrameCapture::CropRGB(4, 3, rgb, 0, 0, 0, 1, cropped, error), "empty crop was accepted");
        Require(!FrameCapture::CropRGB(4, 3, rgb, -1, 0, 1, 1, cropped, error), "negative crop was accepted");
        Require(!FrameCapture::CropRGB(5, 3, rgb, 0, 0, 1, 1, cropped, error), "mismatched buffer was accepted");
    }

    void TestPngRoundTrip()
    {
        const auto rgb = Gradient(4, 3);
        std::string png;
        std::string error;
        Require(FrameCapture::EncodePNG(4, 3, rgb, png, error), "PNG encoding failed: " + error);
        Require(png.rfind("\x89PNG\r\n\x1a\n", 0) == 0, "encoded bytes are not a PNG");

        const auto path = std::filesystem::temp_directory_path() / "imhotep-feedback-tools-test.png";
        Require(FrameCapture::WritePNG(path.string(), 4, 3, rgb, error), "PNG write failed: " + error);
        ImageCompare::Image loaded;
        const bool readBack = ImageCompare::Load(path.string(), loaded, error);
        std::filesystem::remove(path);
        Require(readBack, "written PNG did not load: " + error);
        Require(loaded.width == 4 && loaded.height == 3 && loaded.rgb == rgb, "PNG round trip changed the pixels");
        Require(!FrameCapture::EncodePNG(4, 4, rgb, png, error), "PNG of mismatched size was accepted");
    }

    void TestRollingTimings()
    {
        imhotep::perf::SystemTimings timings;
        timings.SetSampleLimit(3);
        for (int i = 1; i <= 5; ++i)
        {
            timings.Record("TweenSystem", i);
        }
        timings.Record("frame", 7.0);
        const auto summaries = timings.Summarize();
        Require(summaries.size() == 2 && summaries[0].name == "TweenSystem", "summaries lost first-recorded order");
        Require(summaries[0].samples == 3 && summaries[0].meanMs == 4.0 && summaries[0].maxMs == 5.0,
                "sample limit did not keep the newest three samples");

        timings.SetSampleLimit(0);
        timings.Record("TweenSystem", 6.0);
        Require(timings.Summarize()[0].samples == 4, "limit 0 did not keep every new sample");

        std::ostringstream json;
        imhotep::perf::SystemTimings::WriteSummaryJsonFields(json, summaries[1], "ms_per_frame");
        Require(json.str().rfind("\"ms_per_frame\": {\"mean\": 7", 0) == 0 &&
                    json.str().find("\"samples\": 1") != std::string::npos,
                "summary JSON fields are wrong: " + json.str());
    }
}

int main()
{
    try
    {
        TestCrop();
        TestPngRoundTrip();
        TestRollingTimings();
        std::cout << "Feedback tool tests passed (crop, PNG round trip, rolling timings)\n";
        return 0;
    }
    catch (const std::exception &exception)
    {
        std::cerr << "Feedback tool test failed: " << exception.what() << '\n';
        return 1;
    }
}

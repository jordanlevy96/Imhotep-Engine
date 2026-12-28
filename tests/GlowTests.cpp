/** @file GlowTests.cpp Glow around bright parts of a scene. Opens a window, so it runs with the render tests. */

#include "controllers/WindowManager.h"
#include "support/LoggedTestMain.h"
#include "systems/Glow.h"
#include "systems/SceneTarget.h"
#include "util/FrameCapture.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

int main(int argc, char **argv)
{
    // One window for every test. A second OpenGL context would not see the first one's shaders.
    if (!WindowManager::GetInstance().Initialize(640, 480))
    {
        std::cerr << "GlowTests needs a display (on headless Linux, run it under xvfb-run)\n";
        return 1;
    }
    WindowManager::GetInstance().SetVSync(false);
    const int result = RunLoggedTests(argc, argv, "../logs/glow_tests.log");
    WindowManager::GetInstance().Shutdown();
    return result;
}

namespace
{
    using Color = std::array<int, 3>;
    constexpr int kSize = 256;
    constexpr float kMagenta[3] = {1.0f, 0.0f, 0.8f};

    struct Picture
    {
        int width = 0;
        int height = 0;
        std::vector<std::uint8_t> rgb;

        /// x and y count from the bottom left, like OpenGL
        Color At(int x, int y) const
        {
            const size_t i = (static_cast<size_t>(height - 1 - y) * width + x) * 3;
            return {rgb[i], rgb[i + 1], rgb[i + 2]};
        }
    };

    void FillRect(int x, int y, int width, int height, const float (&color)[3])
    {
        glEnable(GL_SCISSOR_TEST);
        glScissor(x, y, width, height);
        glClearColor(color[0], color[1], color[2], 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glDisable(GL_SCISSOR_TEST);
    }

    /// A square of @p color, 32 pixels wide, in the middle of a black scene at @p left, @p bottom of a gray window
    Picture DrawSquare(const float (&color)[3], const GlowSettings &glow, int samples = 4, int left = 0, int bottom = 0)
    {
        Picture picture;
        const glm::ivec2 window = WindowManager::GetInstance().GetFramebufferSize();
        picture.width = window.x;
        picture.height = window.y;
        FillRect(0, 0, window.x, window.y, {0.5f, 0.5f, 0.5f});

        SceneTarget target;
        const SceneTarget::Rect area = target.Begin({left, bottom, kSize, kSize}, samples, glow);
        FillRect(area.x, area.y, kSize, kSize, {0.0f, 0.0f, 0.0f});
        FillRect(area.x + kSize / 2 - 16, area.y + kSize / 2 - 16, 32, 32, color);
        target.End();
        target.Shutdown();

        std::string error;
        REQUIRE_MESSAGE(FrameCapture::ReadBackBuffer(window.x, window.y, picture.rgb, error), error);
        CHECK(glGetError() == GL_NO_ERROR);
        return picture;
    }

    GlowSettings Strong(float size = 0.2f)
    {
        GlowSettings glow;
        glow.strength = 2.0f;
        glow.size = size;
        return glow;
    }

    /// Pixels from the square's edge to where its light is gone
    int Reach(const Picture &picture)
    {
        int reach = 0;
        while (reach < kSize / 2 - 16 && picture.At(kSize / 2 + 16 + reach, kSize / 2)[0] > 12)
        {
            ++reach;
        }
        return reach;
    }
}

TEST_CASE("Light bleeds evenly out of a bright shape and fades with distance")
{
    const Picture picture = DrawSquare(kMagenta, Strong());
    const int middle = kSize / 2;

    int last = 256;
    for (int distance : {1, 8, 16, 32, 64})
    {
        CAPTURE(distance);
        const Color right = picture.At(middle + 15 + distance, middle);
        CHECK(right[0] < last);
        last = right[0];
        // The same on every side, and the color of the shape: magenta has no green.
        CHECK(std::abs(right[0] - picture.At(middle - 16 - distance, middle)[0]) <= 1);
        CHECK(std::abs(right[0] - picture.At(middle, middle + 15 + distance)[0]) <= 1);
        CHECK(std::abs(right[0] - picture.At(middle, middle - 16 - distance)[0]) <= 1);
        CHECK(right[1] == 0);
    }
    CHECK(picture.At(middle + 24, middle)[0] > 60);
    CHECK(picture.At(1, 1)[0] < 5);
}

TEST_CASE("Colors below the threshold draw exactly the picture without glow")
{
    const float dim[3] = {0.8f, 0.2f, 0.7f};
    CHECK(DrawSquare(dim, Strong()).rgb == DrawSquare(dim, {}).rgb);
    CHECK(DrawSquare(kMagenta, Strong()).rgb != DrawSquare(kMagenta, {}).rgb);
}

TEST_CASE("With a threshold of 1, only full brightness glows")
{
    GlowSettings glow = Strong();
    glow.threshold = 1.0f;
    const float almost[3] = {0.97f, 0.0f, 0.7f};
    CHECK(DrawSquare(kMagenta, glow).At(kSize / 2 + 24, kSize / 2)[0] > 60);
    CHECK(DrawSquare(almost, glow).rgb == DrawSquare(almost, {}).rgb);
}

TEST_CASE("Glow stays inside the scene's rectangle, with and without anti-aliasing")
{
    for (int samples : {0, 4})
    {
        CAPTURE(samples);
        const Picture picture = DrawSquare(kMagenta, Strong(1.0f), samples, 100, 60);
        CHECK(picture.At(99, 60 + kSize / 2) == Color{128, 128, 128});
        CHECK(picture.At(100 + kSize, 60 + kSize / 2) == Color{128, 128, 128});
        CHECK(picture.At(100 + kSize / 2, 59) == Color{128, 128, 128});
        CHECK(picture.At(100 + kSize / 2 + 20, 60 + kSize / 2)[0] > 60);
        CHECK(picture.At(100 + kSize / 2, 60 + kSize / 2)[0] == 255);
    }
}

TEST_CASE("A larger size reaches further")
{
    int last = 0;
    for (float size : {0.05f, 0.1f, 0.2f, 0.4f})
    {
        const int reach = Reach(DrawSquare(kMagenta, Strong(size)));
        MESSAGE("size ", size, " reaches ", reach, " of ", kSize, " pixels");
        CHECK(reach > last);
        last = reach;
    }
}

TEST_CASE("The size is a share of the picture and changes without steps")
{
    const Glow::Spread small = Glow::SpreadFor(1400, 840, 0.1f);
    const Glow::Spread large = Glow::SpreadFor(2800, 1680, 0.1f);
    CHECK_MESSAGE(large.levels == small.levels + 1, "twice the pixels need one more blur to look the same");
    CHECK(large.lastWeight == doctest::Approx(small.lastWeight));

    float last = 0.0f;
    for (float size = 0.0f; size <= 1.0f; size += 0.001f)
    {
        const Glow::Spread spread = Glow::SpreadFor(1400, 840, size);
        CAPTURE(size);
        CHECK(spread.lastWeight > 0.0f);
        CHECK(spread.lastWeight <= 1.0f);
        const float amount = static_cast<float>(spread.levels - 1) + spread.lastWeight;
        CHECK(amount >= last);
        CHECK(amount - last < 1.01f);
        last = amount;
    }
    for (int tiny : {1, 2, 3, 5})
    {
        CHECK(Glow::SpreadFor(tiny, 1000, 1.0f).levels == 1);
    }
}

TEST_CASE("Glow leaves OpenGL state as it was")
{
    GLuint vao = 0;
    GLuint texture = 0;
    glGenVertexArrays(1, &vao);
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kSize, kSize, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glBindVertexArray(vao);
    glEnable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_SCISSOR_TEST);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glViewport(1, 2, 3, 4);
    glActiveTexture(GL_TEXTURE1);

    Glow glow;
    CHECK(glow.Draw(texture, 0, 0, kSize, kSize, Strong()));

    const auto get = [](GLenum name)
    {
        GLint value = 0;
        glGetIntegerv(name, &value);
        return value;
    };
    CHECK(glIsEnabled(GL_BLEND));
    CHECK(glIsEnabled(GL_DEPTH_TEST));
    CHECK(glIsEnabled(GL_SCISSOR_TEST));
    CHECK(get(GL_BLEND_SRC_RGB) == GL_SRC_ALPHA);
    CHECK(get(GL_BLEND_DST_ALPHA) == GL_ONE_MINUS_SRC_ALPHA);
    CHECK(get(GL_VERTEX_ARRAY_BINDING) == static_cast<GLint>(vao));
    CHECK(get(GL_DRAW_FRAMEBUFFER_BINDING) == 0);
    CHECK(get(GL_CURRENT_PROGRAM) == 0);
    CHECK(get(GL_ACTIVE_TEXTURE) == GL_TEXTURE1);
    CHECK(get(GL_TEXTURE_BINDING_2D) == 0);
    GLint viewport[4];
    glGetIntegerv(GL_VIEWPORT, viewport);
    CHECK(viewport[0] == 1);
    CHECK(viewport[3] == 4);
    CHECK(glGetError() == GL_NO_ERROR);

    glActiveTexture(GL_TEXTURE0);
    CHECK(get(GL_TEXTURE_BINDING_2D) == static_cast<GLint>(texture));
    glow.Shutdown();
    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteTextures(1, &texture);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
}

// Not a check: prints what glow costs on this machine. ./imhotep-glow-tests -ns -tc="Cost*"
TEST_CASE("Cost of glow per frame" * doctest::skip())
{
    std::cout << reinterpret_cast<const char *>(glGetString(GL_RENDERER)) << '\n';
    for (const glm::ivec2 size : {glm::ivec2(1400, 840), glm::ivec2(1920, 1080), glm::ivec2(3840, 2160)})
    {
        // Drawn into a texture, because a window can't be larger than the screen.
        GLuint framebuffer = 0;
        GLuint texture = 0;
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size.x, size.y, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glGenFramebuffers(1, &framebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);

        double milliseconds[2];
        for (int on = 0; on < 2; ++on)
        {
            SceneTarget target;
            GlowSettings glow;
            glow.strength = static_cast<float>(on);
            std::vector<double> frames;
            for (int frame = 0; frame < 60; ++frame)
            {
                const auto start = std::chrono::steady_clock::now();
                target.Begin({0, 0, size.x, size.y}, 4, glow);
                FillRect(size.x / 4, size.y / 4, size.x / 2, size.y / 2, kMagenta);
                target.End();
                glFinish();
                frames.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
            }
            std::nth_element(frames.begin(), frames.begin() + 30, frames.end());
            milliseconds[on] = frames[30];
            target.Shutdown();
        }
        std::cout << size.x << "x" << size.y << ": glow adds " << milliseconds[1] - milliseconds[0]
                  << " ms to a frame (median of 60)\n";
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteFramebuffers(1, &framebuffer);
        glDeleteTextures(1, &texture);
    }
}

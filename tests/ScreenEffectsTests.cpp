/** @file ScreenEffectsTests.cpp A scene's list of screen effects, drawn. Opens a window, so it runs with the render tests. */

#include "controllers/WindowManager.h"
#include "support/LoggedTestMain.h"
#include "support/SceneSquare.h"
#include "support/TestFiles.h"
#include "systems/ScreenEffects.h"

#include <doctest/doctest.h>

#include <iostream>

int main(int argc, char **argv)
{
    // One window for every test. A second OpenGL context would not see the first one's shaders.
    if (!WindowManager::GetInstance().Initialize(640, 480))
    {
        std::cerr << "ScreenEffectsTests needs a display (on headless Linux, run it under xvfb-run)\n";
        return 1;
    }
    WindowManager::GetInstance().SetVSync(false);
    const int result = RunLoggedTests(argc, argv, "../logs/screen_effects_tests.log");
    WindowManager::GetInstance().Shutdown();
    return result;
}

namespace
{
    constexpr float kGray[3] = {0.4f, 0.4f, 0.4f};

    /// Draws a square picture through effects in a folder of the test's own.
    struct EffectsFixture
    {
        TemporaryDirectory folder{"imhotep-effects"};
        ScreenEffects effects{folder.Path().generic_string()};
        GLuint picture = 0;

        EffectsFixture()
        {
            std::filesystem::create_directories(folder.Path() / "shaders/effects");
            // Bright on the left, dark on the right
            std::vector<std::uint8_t> pixels;
            for (int i = 0; i < 64 * 64; ++i)
            {
                pixels.insert(pixels.end(), 3, i % 64 < 32 ? 200 : 40);
            }
            glGenTextures(1, &picture);
            glBindTexture(GL_TEXTURE_2D, picture);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, 64, 64, 0, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glBindTexture(GL_TEXTURE_2D, 0);
            FillRect(0, 0, 640, 480, {0.0f, 0.0f, 0.0f});
        }

        ~EffectsFixture()
        {
            effects.Shutdown();
            glDeleteTextures(1, &picture);
        }

        /// An effect with these uniforms, whose result is an expression of `color`, the picture so far.
        void Write(const std::string &name, const std::string &uniforms, const std::string &result)
        {
            WriteFile(folder.Path() / "shaders/effects" / (name + ".shader"),
                      "#shader vertex\n#version 330 core\nout vec2 uv;\n"
                      "void main() { uv = vec2(gl_VertexID == 1 ? 2 : 0, gl_VertexID == 2 ? 2 : 0); gl_Position = vec4(uv * 2.0 - 1.0, 0, 1); }\n"
                      "#shader fragment\n#version 330 core\nin vec2 uv;\nout vec4 FragColor;\nuniform sampler2D picture;\n" +
                      uniforms + "\nvoid main()\n{\n    vec3 color = texture(picture, uv).rgb;\n    FragColor = vec4(" +
                      result + ", 1.0);\n}\n");
        }

        bool Draw(const std::vector<SceneEffect> &list, float seconds = 0.0f)
        {
            const bool drawn = effects.Draw(picture, 100, 50, 64, 64, list, seconds);
            CHECK(glGetError() == GL_NO_ERROR);
            return drawn;
        }

        /// @p x and @p y count from the drawn picture's bottom left.
        Color At(int x, int y) const
        {
            std::uint8_t rgb[3];
            glReadPixels(100 + x, 50 + y, 1, 1, GL_RGB, GL_UNSIGNED_BYTE, rgb);
            return {rgb[0], rgb[1], rgb[2]};
        }
    };
}

TEST_CASE_FIXTURE(EffectsFixture, "Effects run in the order of the list")
{
    Write("Half", "", "color * 0.5");
    Write("AddRed", "", "color + vec3(0.2, 0.0, 0.0)");
    REQUIRE(Draw({{"AddRed", true, {}}, {"Half", true, {}}}));
    CHECK(At(10, 10) == Color{126, 100, 100}); // (200 + 51) / 2
    REQUIRE(Draw({{"Half", true, {}}, {"AddRed", true, {}}}));
    CHECK(At(10, 10) == Color{151, 100, 100}); // 200 / 2 + 51
    REQUIRE(Draw({{"Half", true, {}}, {"AddRed", true, {}}, {"Half", true, {}}, {"Half", true, {}}}));
    CHECK(At(10, 10)[1] == 25);
    CHECK(At(-1, 10) == Color{0, 0, 0});
    CHECK(At(64, 63) == Color{0, 0, 0});
}

TEST_CASE_FIXTURE(EffectsFixture, "A setting is the shader's own until the scene gives one, also when one shader runs twice")
{
    Write("Tint",
          "uniform float amount = 0.5; // { min = 0, max = 1 }\n"
          "uniform int steps = 2;      // { min = 0, max = 4 }\n"
          "uniform bool flip = false;  // { }\n"
          "uniform vec3 tint = vec3(1.0, 0.0, 0.5); // { }",
          "(flip ? tint.bgr : tint) * amount * float(steps) * 0.5");
    REQUIRE(Draw({{"Tint", true, {}}}));
    CHECK(At(10, 10) == Color{128, 0, 64});
    REQUIRE(Draw({{"Tint", true, {{"amount", 1.0f}, {"tint.g", 1.0f}, {"flip", 1.0f}}}}));
    CHECK(At(10, 10) == Color{128, 255, 255});
    REQUIRE(Draw({{"Tint", true, {{"steps", 4.0f}}}, {"Tint", true, {}}}));
    CHECK_MESSAGE((At(10, 10) == Color{128, 0, 64}), "the first entry's settings stayed on for the second");
}

TEST_CASE_FIXTURE(EffectsFixture, "Time reaches the shader")
{
    Write("Clock", "uniform float time;", "vec3(time)");
    REQUIRE(Draw({{"Clock", true, {}}}, 0.25f));
    CHECK(At(10, 10) == Color{64, 64, 64});
}

TEST_CASE_FIXTURE(EffectsFixture, "An effect that can't be drawn is left out, with a reason, until the files are read again")
{
    Write("Half", "", "color * 0.5");
    Write("Broken", "", "colour * 0.5");
    CHECK_FALSE(Draw({{"Missing", true, {}}}));
    REQUIRE(Draw({{"Missing", true, {}}, {"Half", true, {{"nothing", 1.0f}}}, {"Broken", true, {}}}));
    CHECK(At(10, 10) == Color{100, 100, 100});
    CHECK(effects.GetErrors().size() == 2);
    CHECK(effects.GetErrors().at("Missing") == doctest::Contains("shaders/effects/Missing.shader is missing"));
    CHECK(effects.GetErrors().at("Broken") == doctest::Contains("colour"));
    // The number of the line in the file. Drivers put it in different places of their message.
    CHECK(effects.GetErrors().at("Broken") == doctest::Contains("14"));

    Write("Broken", "", "color * 0.5");
    REQUIRE(Draw({{"Broken", true, {}}, {"Half", true, {}}}));
    CHECK(At(10, 10)[0] == 100);
    effects.Reload();
    REQUIRE(Draw({{"Broken", true, {}}, {"Half", true, {}}}));
    CHECK(At(10, 10)[0] == 50);
    CHECK(effects.GetErrors().empty());
}

TEST_CASE("Effects that are off, and a bloom without strength, draw exactly the picture without effects")
{
    const auto plain = DrawSquare(kMagenta, {}).rgb;
    CHECK(DrawSquare(kMagenta, {{"OldTV", false, {}}}).rgb == plain);
    CHECK(DrawSquare(kMagenta, {{"Bloom", true, {{"strength", 0.0f}}}}).rgb == plain);
    CHECK(DrawSquare(kMagenta, {{"OldTV", true, {}}}).rgb != plain);
}

TEST_CASE("Bloom works before and after another effect")
{
    const SceneEffect bloom{"Bloom", true, {{"strength", 2.0f}, {"size", 0.2f}}};
    const SceneEffect still{"OldTV", true, {{"curve", 0.0f}, {"corners", 0.0f}, {"lines", 0.0f}, {"fringe", 0.0f},
                                            {"noise", 0.0f}, {"band", 0.0f}}};
    const Picture alone = DrawSquare(kMagenta, {bloom});
    for (const auto &list : {std::vector<SceneEffect>{bloom, still}, std::vector<SceneEffect>{still, bloom}})
    {
        const Picture both = DrawSquare(kMagenta, list);
        const Color near = both.At(kSize / 2 + 24, kSize / 2);
        CHECK(near[0] > 60);
        CHECK(std::abs(near[0] - alone.At(kSize / 2 + 24, kSize / 2)[0]) <= 2);
    }
}

TEST_CASE("Old TV: each setting does what its label says")
{
    const auto draw = [](std::map<std::string, float> settings, const float (&color)[3] = kGray)
    {
        for (const char *key : {"curve", "corners", "lines", "fringe", "noise", "band"})
        {
            settings.emplace(key, 0.0f); // Off, unless the test asks for it
        }
        return DrawSquare(color, {{"OldTV", true, settings}});
    };
    const int middle = kSize / 2;
    const Picture plain = DrawSquare(kGray, {});
    CHECK(draw({}).rgb == plain.rgb);

    CHECK_MESSAGE((draw({{"curve", 0.5f}}, kMagenta).At(middle, middle) == Color{255, 0, 204}), "the middle stays where it is");
    CHECK(draw({{"noise", 0.5f}}).rgb != plain.rgb);
    CHECK(draw({{"glass.r", 0.0f}}).At(middle, middle) == Color{0, 102, 102});

    const Picture lines = draw({{"lines", 1.0f}, {"lineCount", 32.0f}}); // 8 pixels each
    int darkest = 255;
    int brightest = 0;
    for (int y = middle - 8; y < middle + 8; ++y)
    {
        darkest = std::min(darkest, lines.At(middle, y)[0]);
        brightest = std::max(brightest, lines.At(middle, y)[0]);
    }
    CHECK(darkest < 15);
    CHECK(brightest > 90);
    CHECK_MESSAGE((draw({{"lines", 1.0f}, {"lineCount", 200.0f}}).rgb == plain.rgb), "lines too thin to draw must fade out");
}

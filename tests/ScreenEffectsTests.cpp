/** @file ScreenEffectsTests.cpp A scene's list of screen effects, drawn. Opens a window, so it runs with the render tests. */

#include "controllers/WindowManager.h"
#include "support/LoggedTestMain.h"
#include "support/SceneSquare.h"
#include "support/TestFiles.h"
#include "systems/ScreenEffects.h"
#include "util/PathResolver.h"
#include "util/ShaderMistakes.h"
#include "util/SourceText.h"

#include <doctest/doctest.h>
#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <iostream>
#include <map>
#include <utility>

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

TEST_CASE_FIXTURE(EffectsFixture, "While a file changes, the last version that works is drawn, and the mistake has its line")
{
    const std::string file = SceneEffect::FileFor(folder.Path().generic_string(), "Half");
    Write("Half", "", "color * 0.5");
    REQUIRE(Draw({{"Half", true, {}}}));
    CHECK(At(10, 10)[0] == 100);

    // Unsaved text comes before the file.
    std::string text = SourceText::Read(file);
    text.replace(text.find("0.5"), 3, "0.25");
    SourceText::SetDraft(file, text);
    REQUIRE(Draw({{"Half", true, {}}}));
    CHECK_MESSAGE(At(10, 10)[0] == 100, "nobody said that it changed");
    effects.Reload("Half");
    REQUIRE(Draw({{"Half", true, {}}}));
    CHECK(At(10, 10)[0] == 50);

    text.replace(text.find("color * "), 5, "colour");
    SourceText::SetDraft(file, text);
    effects.Reload("Half");
    REQUIRE(Draw({{"Half", true, {}}}));
    CHECK(At(10, 10)[0] == 50);
    REQUIRE(effects.GetErrors().size() == 1);
    const auto mistakes = ShaderMistake::Read(effects.GetErrors().at("Half"));
    REQUIRE_FALSE(mistakes.empty());
    CHECK(mistakes[0].line == 14);
    CHECK(mistakes[0].text == doctest::Contains("colour"));

    SourceText::ClearDraft(file);
    effects.Reload("Half");
    REQUIRE(Draw({{"Half", true, {}}}));
    CHECK(At(10, 10)[0] == 100);
    CHECK(effects.GetErrors().empty());
}

TEST_CASE_FIXTURE(EffectsFixture, "A mistake in an included file shows at its #include")
{
    WriteFile(folder.Path() / "shaders/effects/Part.glsl", "float Half()\n{\n    return haalf;\n}\n");
    Write("Uses", "#include \"Part.glsl\"", "color * Half()");
    CHECK_FALSE(Draw({{"Uses", true, {}}}));
    const auto mistakes = ShaderMistake::Read(effects.GetErrors().at("Uses"));
    REQUIRE_FALSE(mistakes.empty());
    CHECK(mistakes[0].line == 10);
    CHECK(mistakes[0].text == doctest::Contains("in the included file, line 3"));

    Write("Uses", "#include \"Gone.glsl\"", "color");
    effects.Reload("Uses");
    CHECK_FALSE(Draw({{"Uses", true, {}}}));
    CHECK(ShaderMistake::Read(effects.GetErrors().at("Uses"))[0].line == 10);
}

TEST_CASE("The line of a mistake is found in what each graphics driver says")
{
    const auto check = [](const std::string &message, int line, const std::string &text)
    {
        CAPTURE(message);
        const auto mistakes = ShaderMistake::Read(message);
        REQUIRE(mistakes.size() == 1);
        CHECK(mistakes[0].line == line);
        CHECK(mistakes[0].text == doctest::Contains(text.c_str()));
    };
    check("Wave.shader: Shader compilation failed: 0:14(19): error: `colour' undeclared\n", 14, "`colour' undeclared");
    check("Wave.shader: Shader compilation failed: ERROR: 0:14: Use of undeclared identifier 'colour'\n", 14, "Use of");
    check("0(14) : error C1008: undefined variable \"colour\"\n", 14, "undefined variable");
    check("0:3(1): warning: unused\n0:15(1): error: syntax error, unexpected '}'\n", 15, "missing ;");
    check("ERROR: 5:3: 'x' : undeclared identifier\n", 5, "included file, line 3");
    check("Wave.shader line 12: write a setting as ...", 12, "write a setting");
    check("There is no effect 'Gone'", 0, "There is no effect");
    CHECK(ShaderMistake::Read("").empty());
}

TEST_CASE("Effects that are off, and a bloom without strength, draw exactly the picture without effects")
{
    const auto plain = DrawSquare(kMagenta, {}).rgb;
    CHECK((DrawSquare(kMagenta, {{"Lens", false, {}}}).rgb == plain));
    CHECK((DrawSquare(kMagenta, {{"Bloom", true, {{"strength", 0.0f}}}}).rgb == plain));
    CHECK((DrawSquare(kMagenta, {{"Lens", true, {}}}).rgb != plain));
}

TEST_CASE("Bloom works before and after another effect")
{
    const SceneEffect bloom{"Bloom", true, {{"strength", 2.0f}, {"size", 0.2f}}};
    const SceneEffect still{"Color", true, {}};
    const Picture alone = DrawSquare(kMagenta, {bloom});
    for (const auto &list : {std::vector<SceneEffect>{bloom, still}, std::vector<SceneEffect>{still, bloom}})
    {
        const Picture both = DrawSquare(kMagenta, list);
        const Color near = both.At(kSize / 2 + 24, kSize / 2);
        CHECK(near[0] > 60);
        CHECK(std::abs(near[0] - alone.At(kSize / 2 + 24, kSize / 2)[0]) <= 2);
    }
}

namespace
{
    const int kMiddle = kSize / 2;

    Picture DrawGray(const std::string &effect, const std::map<std::string, float> &settings)
    {
        return DrawSquare(kGray, {{effect, true, settings}});
    }

    /// Darkest and brightest red of a row or column through the middle of the square
    std::pair<int, int> Range(const Picture &picture, bool upright)
    {
        std::pair<int, int> range{255, 0};
        for (int i = kMiddle - 12; i < kMiddle + 12; ++i)
        {
            const int red = (upright ? picture.At(kMiddle, i) : picture.At(i, kMiddle))[0];
            range = {std::min(range.first, red), std::max(range.second, red)};
        }
        return range;
    }
}

TEST_CASE("Bloom can get another setting while its file is edited")
{
    ScreenEffects effects;
    const std::string file = SceneEffect::FileFor(PathResolver::GetResourcePath(), SceneEffect::Bloom);
    std::string text = SourceText::Read(file);
    text.replace(text.find("uniform float strength"), 0, "uniform float all = 0.0; // { label = \"All\", min = 0, max = 1 }\n");
    const std::string result = "    FragColor = vec4(";
    text.replace(text.find(result), result.size(), "    FragColor = all > 0.5 ? vec4(0.0, 1.0, 0.0, 1.0) : vec4(");
    GLuint picture = 0;
    glGenTextures(1, &picture);
    glBindTexture(GL_TEXTURE_2D, picture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 64, 64, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    const std::vector<SceneEffect> bloom = {{SceneEffect::Bloom, true, {}}};
    REQUIRE(effects.Draw(picture, 0, 0, 64, 64, bloom, 0.0f));
    SourceText::SetDraft(file, text);
    effects.Reload(SceneEffect::Bloom);
    REQUIRE(effects.Draw(picture, 0, 0, 64, 64, {{SceneEffect::Bloom, true, {{"all", 1.0f}}}}, 0.0f));
    std::uint8_t rgb[3] = {};
    glReadPixels(32, 32, 1, 1, GL_RGB, GL_UNSIGNED_BYTE, rgb);
    CHECK(rgb[1] == 255);
    CHECK(rgb[0] == 0);
    SourceText::ClearDraft(file);
    effects.Shutdown();
    glDeleteTextures(1, &picture);
}

TEST_CASE("An effect whose settings ask for nothing leaves the picture as it was")
{
    const auto plain = DrawSquare(kMagenta, {}).rgb;
    for (const SceneEffect &nothing : {SceneEffect{"Color", true, {}},
                                       SceneEffect{"Lens", true, {{"curve", 0.0f}, {"corners", 0.0f}}},
                                       SceneEffect{"Lines", true, {{"strength", 0.0f}}},
                                       SceneEffect{"Noise", true, {{"strength", 0.0f}}},
                                       SceneEffect{"Wave", true, {{"strength", 0.0f}}}})
    {
        CAPTURE(nothing.name);
        CHECK((DrawSquare(kMagenta, {nothing}).rgb == plain));
    }
}

TEST_CASE("Color: brightness, contrast, saturation, hue, and what black and white become")
{
    const auto middle = [](const std::map<std::string, float> &settings, const float (&color)[3] = kGray)
    {
        return DrawSquare(color, {{"Color", true, settings}}).At(kMiddle, kMiddle);
    };
    constexpr float red[3] = {0.8f, 0.0f, 0.0f};
    CHECK(middle({{"brightness", 2.0f}}) == Color{204, 204, 204});
    CHECK(middle({{"contrast", 0.0f}})[0] == doctest::Approx(128).epsilon(0.01));
    const Color grayed = middle({{"saturation", 0.0f}}, red);
    CHECK(grayed[0] == grayed[1]);
    CHECK(grayed[1] == grayed[2]);
    const Color turned = middle({{"hue", 120.0f}}, red);
    CHECK(turned[0] < 5);
    CHECK(turned[1] > 195);
    CHECK(turned[2] < 5);
    CHECK(middle({{"bright.r", 0.0f}}) == Color{0, 102, 102});
    CHECK(DrawGray("Color", {{"dark.b", 1.0f}}).At(10, 10) == Color{0, 0, 255});
}

TEST_CASE("Lens: bends around the middle, zooms, darkens corners and shifts colors")
{
    CHECK(DrawSquare(kMagenta, {{"Lens", true, {{"curve", 0.5f}}}}).At(kMiddle, kMiddle) == Color{255, 0, 204});
    CHECK(DrawGray("Lens", {{"zoom", 2.0f}, {"corners", 0.0f}}).At(kMiddle + 24, kMiddle)[0] == 102);
    constexpr float white[3] = {1.0f, 1.0f, 1.0f};
    const SceneEffect lighter{"Color", true, {{"dark.r", 1.0f}, {"dark.g", 1.0f}, {"dark.b", 1.0f}}}; // makes all of it white
    const Picture corners = DrawSquare(white, {lighter, {"Lens", true, {{"curve", 0.0f}, {"corners", 1.0f}}}});
    CHECK(corners.At(kMiddle, kMiddle)[0] == 255);
    CHECK(corners.At(3, 3)[0] < 40);
    const Picture round = DrawSquare(white, {lighter, {"Lens", true, {{"curve", 0.5f}, {"corners", 0.0f}}}});
    CHECK_MESSAGE((round.At(3, 3) == Color{0, 0, 0}), "outside the bent picture it is black");
    CHECK(round.At(3, kMiddle)[0] == 255);
}

TEST_CASE("Lines: flat, upright, colored, and gone when too thin to draw")
{
    const std::map<std::string, float> wide{{"strength", 1.0f}, {"count", 32.0f}}; // 8 pixels each
    const auto with = [&](std::map<std::string, float> more)
    {
        more.insert(wide.begin(), wide.end());
        return DrawGray("Lines", more);
    };
    CHECK(Range(with({}), true).first < 15);
    CHECK(Range(with({}), true).second > 90);
    CHECK(Range(with({}), false).second - Range(with({}), false).first == 0);
    CHECK(Range(with({{"angle", 90.0f}}), false).first < 15);
    CHECK(Range(with({{"lineColor.r", 1.0f}}), true).second > 240);
    CHECK((DrawGray("Lines", {{"strength", 1.0f}, {"count", 200.0f}}).rgb == DrawSquare(kGray, {}).rgb));
}

TEST_CASE("Noise is gray unless it is colored, and Pixels makes even blocks with the asked number of shades")
{
    const auto isGray = [](const Picture &picture)
    {
        for (int i = kMiddle - 12; i < kMiddle + 12; ++i)
        {
            const Color at = picture.At(i, i);
            if (at[0] != at[1] || at[1] != at[2])
            {
                return false;
            }
        }
        return true;
    };
    const Picture noise = DrawGray("Noise", {{"strength", 0.5f}});
    CHECK(Range(noise, true).second - Range(noise, true).first > 40);
    CHECK(isGray(noise));
    CHECK_FALSE(isGray(DrawGray("Noise", {{"strength", 0.5f}, {"colored", 1.0f}})));

    const Picture blocks = DrawSquare(kGray, {{"Noise", true, {{"strength", 0.5f}}}, {"Pixels", true, {{"rows", 32.0f}}}});
    CHECK(blocks.At(kMiddle, kMiddle) == blocks.At(kMiddle + 7, kMiddle + 7));
    CHECK_FALSE(blocks.rgb == noise.rgb);
    CHECK(DrawGray("Pixels", {{"shades", 2.0f}, {"dither", 0.0f}}).At(kMiddle, kMiddle) == Color{0, 0, 0});
    const auto mixed = Range(DrawGray("Pixels", {{"rows", 256.0f}, {"shades", 2.0f}, {"dither", 1.0f}}), false);
    CHECK((mixed == std::pair<int, int>{0, 255}));
}

TEST_CASE("Wave: moves the picture, and its jumping rows stay inside it")
{
    const auto plain = DrawSquare(kGray, {}).rgb;
    CHECK((DrawGray("Wave", {{"strength", 0.1f}}).rgb != plain));
    CHECK((DrawGray("Wave", {{"strength", 0.1f}, {"direction", 1.0f}}).rgb != DrawGray("Wave", {{"strength", 0.1f}}).rgb));
    const Picture jumping = DrawGray("Wave", {{"strength", 0.0f}, {"jitter", 1.0f}});
    CHECK((jumping.rgb != plain));
    CHECK_MESSAGE(Range(jumping, true).first == 102, "no row may go black");
}

TEST_CASE("Every preset in the engine's resources can be drawn and changes the picture")
{
    const std::string resources = "../res";
    const auto plain = DrawSquare(kMagenta, {}).rgb;
    const auto presets = EffectPreset::List(resources);
    CHECK(presets.size() >= 7);
    for (const EffectPreset &preset : presets)
    {
        CAPTURE(preset.id);
        CHECK_FALSE(preset.label.empty());
        CHECK_FALSE(preset.hint.empty());
        const auto effects = SceneEffect::ListFromScene(YAML::LoadFile(EffectPreset::FileFor(resources, preset.id)));
        REQUIRE_FALSE(effects.empty());
        for (const SceneEffect &effect : effects)
        {
            CAPTURE(effect.name);
            CHECK(effect.FindProblems(resources).empty());
        }
        CHECK((DrawSquare(kMagenta, effects).rgb != plain));
    }
}

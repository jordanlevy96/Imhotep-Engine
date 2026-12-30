/** @file SpriteTests.cpp Pictures in the scene, by numbers: their settings, frames, places and order. */

#include "support/GlmToString.h"
#include "systems/SpritePlan.h"

#include <doctest/doctest.h>
#include <glm/gtc/matrix_transform.hpp>
#include <yaml-cpp/yaml.h>

#include <string>
#include <vector>

namespace
{
    SpriteSettings Read(const std::string &fields)
    {
        return SpriteSettings::Read(YAML::Load("{ type: Sprite, picture: a.png" + (fields.empty() ? "" : ", " + fields) + " }"));
    }

    std::string ErrorIn(const std::string &yaml)
    {
        try
        {
            SpriteSettings::Read(YAML::Load(yaml));
        }
        catch (const YAML::Exception &error)
        {
            return std::to_string(error.mark.line + 1) + ": " + error.msg;
        }
        return "";
    }

    const SpriteSheet *Sheet(std::size_t number) { return reinterpret_cast<const SpriteSheet *>(number + 1); }

    bool Near(const glm::vec3 &a, const glm::vec3 &b) { return glm::distance(a, b) < 1e-4f; }

    using Order = std::vector<std::size_t>;
}

TEST_CASE("A picture needs only its file, and stands on its feet unless it lies on the ground")
{
    const SpriteSettings plain = Read("");
    CHECK(plain.picture == "a.png");
    CHECK(plain.pivot == glm::vec2(0.5f, 0.0f));
    CHECK(plain.FrameAt(100.0) == 0);
    CHECK(Read("facing: ground").pivot == glm::vec2(0.5f, 0.5f));
    CHECK(Read("facing: ground, pivotY: 0").pivot == glm::vec2(0.5f, 0.0f));
}

TEST_CASE("A mistake in a picture's fields is named with its line")
{
    CHECK(ErrorIn("type: Sprite") == "1: Sprite requires a 'picture' field");
    CHECK(ErrorIn("picture: a.png\ncollumns: 4").find("2: 'Sprite' has no field 'collumns', only ") == 0);
    CHECK(ErrorIn("picture: a.png\nfacing: up") == "2: 'facing' must be camera or ground");
    CHECK(ErrorIn("picture: a.png\ncolumns: 4\nframe: 4") == "3: 'frame' must be a whole number from 0 to 3");
    CHECK_MESSAGE(ErrorIn("picture: a.png\ncolumns: 4\nframe: 2\nframes: 3") == "4: 'frames' must be a whole number from 1 to 2",
                  "playing must not run off the sheet");
    CHECK(ErrorIn("picture: a.png\npixelsPerUnit: 0") == "2: 'pixelsPerUnit' must be a number above 0");
}

TEST_CASE("Frames follow the seconds, around or to the last one")
{
    const SpriteSettings loops = Read("columns: 8, frame: 2, frames: 4, fps: 8");
    CHECK(loops.FrameAt(0.0) == 2);
    CHECK(loops.FrameAt(0.124) == 2);
    CHECK(loops.FrameAt(0.125) == 3);
    CHECK(loops.FrameAt(0.5) == 2);
    CHECK_FALSE(loops.IsOverAt(100.0));
    CHECK_MESSAGE(loops.FrameAt(3600.0 * 24 * 30 + 0.125) == 3, "a month of play must not blur the frames");

    const SpriteSettings once = Read("columns: 8, frame: 2, frames: 4, fps: 8, loop: false");
    CHECK(once.FrameAt(0.45) == 5);
    CHECK_FALSE(once.IsOverAt(0.45));
    CHECK(once.FrameAt(9.0) == 5);
    CHECK(once.IsOverAt(0.5));
}

TEST_CASE("A standing picture turns to the camera with its feet in place, and one on the ground lies there")
{
    glm::mat4 world(1.0f);
    world[0] *= 2.0f; // Twice as wide
    world[3] = glm::vec4(10.0f, 0.0f, 5.0f, 1.0f);
    const glm::vec3 right(1.0f, 0.0f, 0.0f);
    const glm::vec3 up = glm::normalize(glm::vec3(0.0f, 1.0f, -1.0f));

    const SpriteQuad standing = SpriteQuad::Place(Read("pixelsPerUnit: 32"), {64, 96}, world, right, up);
    CHECK(Near(standing.right, right * 4.0f));
    CHECK(Near(standing.up, up * 3.0f));
    CHECK(Near(standing.corner + standing.right * 0.5f, {10.0f, 0.0f, 5.0f}));

    const SpriteQuad lying = SpriteQuad::Place(Read("pixelsPerUnit: 32, facing: ground"), {64, 96}, world, right, up);
    CHECK(Near(lying.right, {4.0f, 0.0f, 0.0f}));
    CHECK(Near(lying.up, {0.0f, 0.0f, -3.0f}));
    CHECK(Near(lying.corner + (lying.right + lying.up) * 0.5f, {10.0f, 0.0f, 5.0f}));

    const SpriteQuad flipped = SpriteQuad::Place(Read("pixelsPerUnit: 32, flip: true, pivotX: 0.25"), {64, 96}, world, right, up);
    CHECK(Near(flipped.right, right * -4.0f));
    CHECK_MESSAGE(Near(flipped.corner + flipped.right * 0.25f, {10.0f, 0.0f, 5.0f}), "it must turn around on the spot");
}

TEST_CASE("A shadow is the picture laid on the ground, away from the sun")
{
    const SpriteSettings figure = Read("shadow: 0.5");
    CHECK(figure.shadow == 0.5f);
    CHECK(Read("columns: 1").shadow == 0.0f);
    const auto standing = [](const SpriteSettings &sprite)
    {
        const glm::mat4 world = glm::translate(glm::mat4(1.0f), glm::vec3(4.0f, 0.0f, 1.0f));
        return SpriteQuad::Place(sprite, {64, 128}, world, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}); // 1 wide, 2 tall
    };
    const auto shadow = [&](const glm::vec3 &sun) { return SpriteQuad::PlaceShadow(standing(figure), figure, glm::normalize(sun)); };

    const auto back = shadow({0.0f, -1.0f, -1.0f});
    REQUIRE(back.has_value());
    CHECK(Near(back->corner, {3.5f, 0.0f, 1.0f}));
    CHECK(Near(back->right, {1.0f, 0.0f, 0.0f}));
    CHECK_MESSAGE(Near(back->up, {0.0f, 0.0f, -2.0f}), "a sun at 45 degrees makes a shadow as long as the picture is tall");

    CHECK_FALSE(shadow({0.0f, 1.0f, 0.0f}).has_value());
    CHECK_FALSE(shadow({0.0f, -1.0f, 0.0f}).has_value());
    CHECK_MESSAGE(glm::length(shadow({0.0f, -0.02f, 1.0f})->up) == doctest::Approx(2.0f * SpriteQuad::MaxShadow), "a low sun");
    CHECK_MESSAGE(shadow({1.0f, -1.0f, 0.0f})->up.z < -0.5f, "a sun right beside a picture must not make its shadow a line");

    // Mirrored, the feet stay and the shadow falls the same way.
    const SpriteSettings mirrored = Read("shadow: 0.5, flip: true, pivotX: 0.25");
    const auto turned = SpriteQuad::PlaceShadow(standing(mirrored), mirrored, glm::normalize(glm::vec3(1.0f, -1.0f, 0.0f)));
    REQUIRE(turned.has_value());
    CHECK(Near(turned->corner + turned->right * 0.25f, {4.0f, 0.0f, 1.0f}));
    CHECK(turned->up.z < -0.5f);
}

TEST_CASE("Near covers far, what stands covers the ground, and a layer beats both")
{
    const auto standing = SpriteRank::Standing;
    const auto ground = SpriteRank::Ground;
    SpritePlan plan;
    plan.Build({
        {Sheet(0), 0, standing, 5.0f},  // 0: near
        {Sheet(0), 0, ground, 1.0f},    // 1: a path right in front
        {Sheet(0), 0, standing, 9.0f},  // 2: far
        {Sheet(0), 1, standing, 20.0f}, // 3: far, on a higher layer
        {Sheet(0), -1, ground, 3.0f},   // 4: a floor under everything
        {Sheet(0), 0, standing, 5.0f},  // 5: as near as the first
        {Sheet(0), 0, SpriteRank::Shadow, 5.0f}, // 6: on the path, and under all that stands
    });
    CHECK(plan.Order() == Order{4, 1, 6, 2, 0, 5, 3});
    CHECK(plan.Batches().size() == 1);
}

TEST_CASE("Different sheets share a call until there are too many")
{
    std::vector<SpriteItem> items;
    for (std::size_t i = 0; i < 20; ++i)
    {
        items.push_back({Sheet(i % (i < 16 ? 8 : 10)), 0, SpriteRank::Standing, 100.0f - i});
    }
    SpritePlan plan;
    plan.Build(items);
    REQUIRE(plan.Batches().size() == 2);
    CHECK(plan.Batches()[0].count == 18);
    CHECK(plan.Batches()[0].sheetCount == 8);
    CHECK(plan.Batches()[1].first == 18);
    CHECK(plan.Batches()[1].count == 2);
    for (const SpritePlan::Batch &batch : plan.Batches())
    {
        for (std::size_t i = batch.first; i < batch.first + batch.count; ++i)
        {
            CHECK(batch.sheets[plan.Slots()[i]] == items[plan.Order()[i]].sheet);
        }
    }
    plan.Build({});
    CHECK(plan.Batches().empty());
}

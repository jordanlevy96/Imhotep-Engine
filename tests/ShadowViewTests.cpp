/** @file ShadowViewTests.cpp What the sun's shadow map covers, for a given camera and scene. */

#include "support/GlmToString.h"
#include "systems/ShadowView.h"

#include <doctest/doctest.h>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <vector>

namespace
{
    constexpr int MAP_SIZE = 1024;
    const glm::vec3 SUN = glm::normalize(glm::vec3(0.5f, -1.0f, -0.3f));

    /// The engine's camera settings (Camera::SetPerspective), looking at the origin.
    glm::mat4 CameraAt(const glm::vec3 &position)
    {
        return glm::perspective(glm::radians(45.0f), 1.5f, 0.1f, 10000.0f) *
               glm::lookAt(position, glm::vec3(0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    }

    glm::vec3 OnMap(const ShadowView &view, const glm::vec3 &world)
    {
        return glm::vec3(view.worldToMap * glm::vec4(world, 1.0f));
    }

    bool Casts(const ShadowView &view, std::size_t object)
    {
        return std::find(view.casters.begin(), view.casters.end(), object) != view.casters.end();
    }

    void CheckInside(const ShadowView &view, const glm::vec3 &world)
    {
        const glm::vec3 at = OnMap(view, world);
        const float edge = static_cast<float>(ShadowView::MARGIN - 1) / MAP_SIZE;
        CAPTURE(world);
        CAPTURE(at);
        CHECK(glm::all(glm::greaterThan(glm::vec2(at), glm::vec2(edge))));
        CHECK(glm::all(glm::lessThan(glm::vec2(at), glm::vec2(1.0f - edge))));
        CHECK(at.z > 0.0f);
        CHECK(at.z < 1.0f);
    }
}

TEST_CASE("Everything in view fits on the map, with room at the edges")
{
    const std::vector<ShadowObject> objects = {{glm::vec3(-4, 0, 0), 1.0f}, {glm::vec3(4, 1, -3), 2.0f}};
    for (const glm::vec3 &sun : {SUN, glm::vec3(0, -1, 0), glm::vec3(0, 1, 0), glm::vec3(1, 0, 0), glm::vec3(0, 0, -1)})
    {
        CAPTURE(sun);
        const auto view = ShadowView::Fit(objects, CameraAt(glm::vec3(0, 5, 20)), sun, MAP_SIZE);
        REQUIRE(view);
        CHECK(view->casters.size() == 2);
        for (const ShadowObject &object : objects)
        {
            for (const glm::vec3 &side : {glm::vec3(1, 0, 0), glm::vec3(0, 1, 0), glm::vec3(0, 0, 1)})
            {
                CheckInside(*view, object.center + side * object.radius);
                CheckInside(*view, object.center - side * object.radius);
            }
        }
    }
}

TEST_CASE("Depth grows along the light")
{
    const auto view = ShadowView::Fit({{glm::vec3(0.0f), 2.0f}}, CameraAt(glm::vec3(0, 5, 20)), SUN, MAP_SIZE);
    REQUIRE(view);
    const glm::vec3 near = OnMap(*view, -SUN);
    const glm::vec3 far = OnMap(*view, SUN);
    CHECK(near.z < far.z);
    CHECK_MESSAGE(glm::distance(glm::vec2(near), glm::vec2(far)) < 1e-4f, "one ray of light must hit one map pixel");
}

TEST_CASE("Only what can shade the view is drawn into the map")
{
    const std::vector<ShadowObject> objects = {
        {glm::vec3(0.0f), 1.0f},
        {-SUN * 300.0f, 1.0f},           // toward the sun, far outside the camera's view
        {SUN * 300.0f, 1.0f},            // below
        {glm::vec3(0, 0, 500), 1.0f},    // behind the camera
        {glm::vec3(0, 0.5f, 0), 1.0f, false},
    };
    const auto view = ShadowView::Fit(objects, CameraAt(glm::vec3(20, 5, 0)), SUN, MAP_SIZE);
    REQUIRE(view);
    CHECK(Casts(*view, 0));
    CHECK_MESSAGE(Casts(*view, 1), "a caster outside the view still throws its shadow into it");
    CHECK_FALSE(Casts(*view, 2));
    CHECK_FALSE(Casts(*view, 3));
    CHECK_MESSAGE(!Casts(*view, 4), "see-through objects receive shadows but don't cast them");
    CHECK(OnMap(*view, objects[1].center).z > 0.0f);
}

TEST_CASE("A huge floor doesn't use up the map when the camera is close to it")
{
    const std::vector<ShadowObject> alone = {{glm::vec3(0, 1, 0), 1.0f}};
    const std::vector<ShadowObject> onFloor = {{glm::vec3(0, 1, 0), 1.0f}, {glm::vec3(0, -2000, 0), 2000.0f}};
    // Straight down, so the view ends at the floor.
    const glm::mat4 camera = glm::perspective(glm::radians(45.0f), 1.0f, 0.1f, 10000.0f) *
                             glm::lookAt(glm::vec3(0, 12, 0), glm::vec3(0.0f), glm::vec3(0, 0, -1));
    const auto whole = ShadowView::Fit(onFloor, CameraAt(glm::vec3(0, 3000, 9000)), SUN, MAP_SIZE);
    const auto close = ShadowView::Fit({{glm::vec3(0, 1, 0), 1.0f}, {glm::vec3(0, -1, 0), 40.0f}}, camera, SUN, MAP_SIZE);
    REQUIRE(whole);
    REQUIRE(close);
    CHECK(whole->pixelSize > 3.0f);
    CHECK(close->pixelSize < 80.0f / MAP_SIZE);
}

TEST_CASE("Small moves shift the map by whole pixels, so shadow edges stay put")
{
    const std::vector<ShadowObject> objects = {{glm::vec3(0.0f), 3.0f}, {glm::vec3(6, 0, 1), 1.0f}};
    std::vector<ShadowObject> moved = objects;
    moved[1].center += glm::vec3(0.0123f, 0.0f, 0.0071f);

    const auto before = ShadowView::Fit(objects, CameraAt(glm::vec3(0, 5, 20)), SUN, MAP_SIZE);
    const auto after = ShadowView::Fit(moved, CameraAt(glm::vec3(0.03f, 5, 20)), SUN, MAP_SIZE);
    REQUIRE(before);
    REQUIRE(after);
    CHECK(before->pixelSize == after->pixelSize);
    const glm::vec2 shift = glm::vec2(OnMap(*after, glm::vec3(1.0f)) - OnMap(*before, glm::vec3(1.0f))) * float(MAP_SIZE);
    CHECK_MESSAGE(glm::distance(shift, glm::round(shift)) < 0.01f, "shift ", shift);
}

TEST_CASE("Shadows on the ground count, also of objects outside the view")
{
    const glm::vec3 spot(0, 0, 0);
    const std::vector<ShadowObject> objects = {{spot - SUN * 60.0f, 1.0f}};
    const glm::mat4 camera = CameraAt(glm::vec3(0, 5, 20));
    CHECK_FALSE(ShadowView::Fit(objects, camera, SUN, MAP_SIZE));

    const auto view = ShadowView::Fit(objects, camera, SUN, MAP_SIZE, 0.0f);
    REQUIRE(view);
    CHECK(Casts(*view, 0));
    const float edge = static_cast<float>(ShadowView::MARGIN - 1) / MAP_SIZE;
    const glm::vec2 at(OnMap(*view, spot));
    CHECK(glm::all(glm::greaterThan(at, glm::vec2(edge))));
    CHECK(glm::all(glm::lessThan(at, glm::vec2(1.0f - edge))));

    CHECK_FALSE_MESSAGE(ShadowView::Fit(objects, camera, -SUN, MAP_SIZE, 0.0f), "light from below reaches no ground");
    CHECK_FALSE_MESSAGE(ShadowView::Fit({{spot + SUN * 60.0f, 1.0f}}, camera, SUN, MAP_SIZE, 0.0f), "below the ground");
}

TEST_CASE("There is no map when nothing is in view")
{
    CHECK_FALSE(ShadowView::Fit({}, CameraAt(glm::vec3(0, 5, 20)), SUN, MAP_SIZE));
    CHECK_FALSE(ShadowView::Fit({{glm::vec3(0, 0, 100), 1.0f}}, CameraAt(glm::vec3(0, 5, 20)), SUN, MAP_SIZE));
}

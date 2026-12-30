/** @file ScreenToGroundTests.cpp The place on the ground under the cursor. */

#include "util/ScreenToGround.h"

#include <doctest/doctest.h>

namespace
{
    const glm::vec2 Window(1000.0f, 600.0f);

    glm::vec2 OnScreen(const Camera &camera, glm::vec3 point)
    {
        const glm::vec3 eye = camera.transform.Pos;
        const glm::vec4 clip =
            camera.Projection * glm::lookAt(eye, eye + camera.front, camera.up) * glm::vec4(point, 1.0f);
        return glm::vec2(clip.x / clip.w + 1.0f, 1.0f - clip.y / clip.w) * Window / 2.0f;
    }

    void CheckFindsPoints(const Camera &camera)
    {
        for (const glm::vec3 point :
             {glm::vec3(0, 0, 0), glm::vec3(3, 0, -2), glm::vec3(-5, 0, 1), glm::vec3(2, 1.5f, 2)})
        {
            const auto found = PointOnGround(camera, OnScreen(camera, point), Window, point.y);
            REQUIRE(found);
            CHECK(found->x == doctest::Approx(point.x).epsilon(0.001));
            CHECK(found->y == doctest::Approx(point.y).epsilon(0.001));
            CHECK(found->z == doctest::Approx(point.z).epsilon(0.001));
        }
    }
} // namespace

TEST_CASE("PointOnGround: finds the place the window shows, with and without perspective")
{
    Camera camera(Window.x, Window.y);
    camera.transform.Pos = glm::vec3(0, 13, 10);
    camera.SetYawPitch(90, -54);
    CheckFindsPoints(camera);
    camera.Projection = glm::ortho(-10.0f, 10.0f, -6.0f, 6.0f, -20.0f, 100.0f);
    CheckFindsPoints(camera);
}

TEST_CASE("PointOnGround: nothing in the sky or without a window")
{
    Camera camera(Window.x, Window.y);
    camera.transform.Pos = glm::vec3(0, 5, 0);
    camera.SetYawPitch(90, 0);
    CHECK_FALSE(PointOnGround(camera, {500, 100}, Window, 0.0f));
    CHECK(PointOnGround(camera, {500, 599}, Window, 0.0f));
    CHECK_FALSE(PointOnGround(camera, {0, 0}, {0, 0}, 0.0f));
}

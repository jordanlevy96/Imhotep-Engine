/** @file SkySunTests.cpp Light that comes from the sun in the sky. */

#include "support/GlmToString.h"
#include "systems/SkySun.h"

#include <doctest/doctest.h>
#include <glm/gtc/matrix_transform.hpp>

#include <cmath>

namespace
{
    /// A camera 45 degrees high and twice as wide, somewhere in the world, looking this way.
    glm::mat4 CameraLooking(const glm::vec3 &front)
    {
        const glm::vec3 eye(30.0f, 12.0f, -7.0f);
        return glm::perspective(glm::radians(45.0f), 2.0f, 0.1f, 10000.0f) *
               glm::lookAt(eye, eye + front, glm::vec3(0.0f, 1.0f, 0.0f));
    }

    SkySun OnScreen(float x, float y)
    {
        SkySun sun;
        sun.screen = glm::vec2(x, y);
        return sun;
    }

    bool Near(const glm::vec3 &a, const glm::vec3 &b) { return glm::distance(a, b) < 1e-3f; }
}

TEST_CASE("A sun in the middle of the screen shines straight at the camera, wherever that looks")
{
    for (const glm::vec3 front : {glm::vec3(0, 0, -1), glm::vec3(1, 0, 0), glm::normalize(glm::vec3(1, -0.5f, 2))})
    {
        CAPTURE(front);
        CHECK(Near(OnScreen(0.5f, 0.5f).LightDirection(CameraLooking(front), 0.0f), -front));
    }
}

TEST_CASE("The light comes from the place on the screen where the sun is")
{
    const glm::mat4 camera = CameraLooking(glm::vec3(0, 0, -1));
    // The top edge of a 45 degree view is 22.5 degrees up.
    CHECK(SunAngles::FromLight(OnScreen(0.5f, 1.0f).LightDirection(camera, 0.0f)).height == doctest::Approx(22.5).epsilon(0.001));
    CHECK(SunAngles::FromLight(OnScreen(0.5f, 0.0f).LightDirection(camera, 0.0f)).height == doctest::Approx(-22.5).epsilon(0.001));

    const SunAngles right = SunAngles::FromLight(OnScreen(1.0f, 0.5f).LightDirection(camera, 0.0f));
    CHECK(right.height == doctest::Approx(0.0).epsilon(0.001));
    CHECK(right.around == doctest::Approx(glm::degrees(std::atan(2.0f * std::tan(glm::radians(22.5f))))).epsilon(0.001));
    CHECK(OnScreen(0.0f, 0.5f).LightDirection(camera, 0.0f).x > 0.5f);
}

TEST_CASE("Raising the light lifts it above the sun and keeps its side")
{
    const glm::mat4 camera = CameraLooking(glm::vec3(0, 0, -1));
    const SkySun sun = OnScreen(0.8f, 0.6f);
    const SunAngles low = SunAngles::FromLight(sun.LightDirection(camera, 0.0f));
    const SunAngles high = SunAngles::FromLight(sun.LightDirection(camera, 15.0f));
    CHECK(high.height == doctest::Approx(low.height + 15.0f));
    CHECK(high.around == doctest::Approx(low.around));

    const SunAngles over = SunAngles::FromLight(sun.LightDirection(camera, 500.0f));
    CHECK_MESSAGE(over.height == doctest::Approx(89.9).epsilon(0.001), "it must stop overhead, not come down behind");
    CHECK(over.around == doctest::Approx(low.around).epsilon(0.01));
}

TEST_CASE("A sun in the world doesn't care where the camera looks")
{
    SkySun sun;
    sun.direction = glm::vec3(0.0f, 3.0f, 4.0f);
    for (const glm::vec3 front : {glm::vec3(0, 0, -1), glm::vec3(1, 0, 0)})
    {
        CHECK(Near(sun.LightDirection(CameraLooking(front), 0.0f), glm::vec3(0.0f, -0.6f, -0.8f)));
    }
}

TEST_CASE("Angles and directions say the same")
{
    CHECK(Near(SunAngles{0.0f, 0.0f}.ToLight(), glm::vec3(0, 0, 1)));
    CHECK(Near(SunAngles{90.0f, 0.0f}.ToLight(), glm::vec3(-1, 0, 0)));
    for (const SunAngles angles : {SunAngles{-120.0f, 35.0f}, SunAngles{12.0f, -80.0f}, SunAngles{70.0f, 90.0f}})
    {
        const SunAngles back = SunAngles::FromLight(angles.ToLight());
        CAPTURE(angles.around);
        CAPTURE(angles.height);
        CHECK_MESSAGE(back.around == doctest::Approx(angles.around).epsilon(0.01), "also overhead");
        CHECK(back.height == doctest::Approx(angles.height).epsilon(0.002));
    }
}

/** @file EditorCameraTests.cpp Turning, sliding and zooming the editor's view, by numbers. */
#include "Camera.h"
#include "editor/EditorCamera.h"
#include "support/GlmToString.h"

#include <doctest/doctest.h>

namespace
{
    struct ViewFixture
    {
        Camera camera{800.0f, 600.0f};
        EditorCamera view{camera};
        const glm::vec3 target{0.0f, 0.0f, 0.0f};

        ViewFixture()
        {
            view.SetHome({glm::vec3(0.0f, 0.0f, 10.0f)});
            view.Reset();
        }

        /// Where a point shows in an 800 x 600 view, in units from its top left corner.
        glm::vec2 OnScreen(const glm::vec3 &point) const
        {
            const glm::vec3 &eye = camera.transform.Pos;
            const glm::vec4 clip = camera.Projection * glm::lookAt(eye, eye + camera.front, camera.up) * glm::vec4(point, 1.0f);
            return glm::vec2(clip.x / clip.w + 1.0f, 1.0f - clip.y / clip.w) * glm::vec2(400.0f, 300.0f);
        }
    };

    bool Near(const glm::vec3 &a, const glm::vec3 &b) { return glm::distance(a, b) < 1e-3f; }
}

TEST_CASE_FIXTURE(ViewFixture, "Turning circles around the target, and the scene follows the mouse")
{
    const glm::vec3 front(0.0f, 0.0f, 1.0f); ///< On the target's side that faces the camera
    view.Turn({100.0f, 0.0f}, target);
    CHECK(glm::length(camera.transform.Pos) == doctest::Approx(10.0f));
    CHECK(glm::distance(OnScreen(target), glm::vec2(400.0f, 300.0f)) < 0.01f);
    CHECK_MESSAGE(OnScreen(front).x > 405.0f, "a drag to the right must turn the near side to the right");
    view.Reset();
    view.Turn({0.0f, 100.0f}, target);
    CHECK_MESSAGE(OnScreen(front).y > 305.0f, "a drag down must turn the near side down");
    CHECK_MESSAGE(camera.transform.Pos.y > 1.0f, "then the camera looks from above");
    view.Turn({0.0f, 100000.0f}, target);
    CHECK_MESSAGE(camera.transform.Pos.y < 10.0f, "it stops before straight down, where left and right would be lost");
    CHECK(camera.transform.Pos.y > 9.9f);
}

TEST_CASE_FIXTURE(ViewFixture, "Sliding keeps the target under the mouse, from any side and distance")
{
    for (const float zoom : {-5.0f, 0.0f, 6.0f})
    {
        view.Reset();
        view.Turn({230.0f, 70.0f}, target);
        view.Zoom(zoom, target);
        view.Slide({120.0f, -45.0f}, target, 600.0f);
        CHECK(OnScreen(target).x == doctest::Approx(520.0f).epsilon(0.001));
        CHECK(OnScreen(target).y == doctest::Approx(255.0f).epsilon(0.001));
    }
}

TEST_CASE_FIXTURE(ViewFixture, "Zooming goes by share of the distance, back again, and through a target")
{
    view.Zoom(1.0f, target);
    CHECK(camera.transform.Pos.z == doctest::Approx(8.5f));
    view.Zoom(-1.0f, target);
    CHECK(Near(camera.transform.Pos, {0.0f, 0.0f, 10.0f}));
    view.Zoom(0.5f, target);
    view.Zoom(0.5f, target);
    CHECK_MESSAGE(camera.transform.Pos.z == doctest::Approx(8.5f), "many small steps of a trackpad must add up");
    for (int i = 0; i < 40; ++i)
    {
        view.Zoom(1.0f, target);
    }
    CHECK_MESSAGE(camera.transform.Pos.z < 0.0f, "zooming must not get stuck in front of a target");
}

TEST_CASE_FIXTURE(ViewFixture, "Looking at a ball shows all of it, and Reset goes back")
{
    CHECK(view.IsHome());
    view.Turn({40.0f, 20.0f}, target);
    CHECK_FALSE(view.IsHome());
    const glm::vec3 center(50.0f, -7.0f, 3.0f);
    for (const float radius : {0.5f, 30.0f})
    {
        view.LookAt(center, radius);
        CHECK(glm::distance(OnScreen(center), glm::vec2(400.0f, 300.0f)) < 0.05f);
        const float height = 300.0f - OnScreen(center + glm::vec3(0.0f, radius, 0.0f)).y;
        CHECK(height > 100.0f);
        CHECK(height < 290.0f);
    }
    view.LookAt(center, 0.0001f);
    CHECK_MESSAGE(glm::distance(camera.transform.Pos, center) > 0.5f, "a tiny object must not end up inside the camera");
    view.Reset();
    CHECK(view.IsHome());
    CHECK(Near(camera.transform.Pos, {0.0f, 0.0f, 10.0f}));
    CHECK(Near(camera.front, {0.0f, 0.0f, -1.0f}));
}

TEST_CASE_FIXTURE(ViewFixture, "Without perspective, things keep their size however far away they are")
{
    const auto heightOf = [&](const glm::vec3 &foot) { return OnScreen(foot).y - OnScreen(foot + glm::vec3(0.0f, 1.0f, 0.0f)).y; };
    camera.SetOrthographic(12.0f);
    CHECK(heightOf(target) == doctest::Approx(50.0f)); // 600 pixels for 12 units
    CHECK(heightOf({3.0f, 0.0f, -500.0f}) == doctest::Approx(50.0f));
    camera.SetViewport(400.0f, 300.0f);
    CHECK_MESSAGE(camera.viewHeight == 12.0f, "another window size must not bring perspective back");
    CHECK(heightOf(target) == doctest::Approx(50.0f)); // Still the same share of the picture.
    camera.SetOrthographic(0.0f);
    CHECK(camera.viewHeight == 12.0f);
    camera.SetPerspective(45.0f);
    CHECK_FALSE(camera.IsOrthographic());
}

TEST_CASE_FIXTURE(ViewFixture, "Taking perspective away and bringing it back keeps the target in place and as large")
{
    view.Turn({130.0f, 60.0f}, target);
    const glm::vec3 right = glm::normalize(glm::cross(camera.front, camera.up));
    const glm::vec2 middle = OnScreen(target);
    const glm::vec2 side = OnScreen(target + right);
    view.SetPerspective(false, target);
    CHECK(camera.IsOrthographic());
    CHECK_FALSE(view.IsHome());
    CHECK(glm::distance(OnScreen(target), middle) < 0.05f);
    CHECK(glm::distance(OnScreen(target + right), side) < 0.05f);

    view.Zoom(2.0f, target);
    CHECK(glm::distance(OnScreen(target), OnScreen(target + right)) > glm::distance(middle, side) * 1.3f);
    view.Zoom(-2.0f, target);
    view.Slide({80.0f, -30.0f}, target, 600.0f);
    CHECK(glm::distance(OnScreen(target), middle + glm::vec2(80.0f, -30.0f)) < 0.1f);
    view.Slide({-80.0f, 30.0f}, target, 600.0f);

    view.SetPerspective(true, target);
    CHECK_FALSE(camera.IsOrthographic());
    CHECK(glm::distance(OnScreen(target), middle) < 0.1f);
    CHECK(glm::distance(OnScreen(target + right), side) < 0.1f);
}

TEST_CASE_FIXTURE(ViewFixture, "Reset goes back to a scene's own camera")
{
    const SceneCamera home{glm::vec3(2.0f, 12.0f, 9.0f), 90.0f, -55.0f, 10.0f};
    view.SetHome(home);
    CHECK_FALSE(view.IsHome());
    view.Reset();
    CHECK(view.IsHome());
    CHECK(camera.viewHeight == 10.0f);
    view.Turn({30.0f, 0.0f}, target);
    CHECK_FALSE(view.IsHome());
    view.Reset();
    const SceneCamera place = view.GetPlace();
    CHECK(place.position == home.position);
    CHECK(place.yaw == doctest::Approx(home.yaw));
    CHECK(place.pitch == doctest::Approx(home.pitch));
    CHECK(place.viewHeight == home.viewHeight);
    view.LookAt({5.0f, 0.0f, 0.0f}, 2.0f);
    CHECK(camera.viewHeight > 4.0f);
    CHECK(camera.viewHeight < 10.0f);
}

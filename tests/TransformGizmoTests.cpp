/** @file TransformGizmoTests.cpp The selected object's handles: where they are, and what dragging them does. */
#include "Camera.h"
#include "editor/TransformGizmo.h"
#include "support/GlmToString.h"
#include "systems/SceneTransform.h"

#include <doctest/doctest.h>
#include <glm/gtc/constants.hpp>

#include <cmath>

namespace
{
    using Kind = GizmoHandle::Kind;

    struct GizmoFixture
    {
        Camera camera{800.0f, 600.0f};
        ObjectPlace place;

        GizmoFixture() { LookFrom({0.0f, 0.0f, 10.0f}); }

        /// Looks at the object from here.
        void LookFrom(const glm::vec3 &eye)
        {
            camera.transform.Pos = eye;
            camera.front = glm::normalize(glm::vec3(place.position) - eye);
        }

        GizmoView View() const { return {camera, {800.0f, 600.0f}}; }
        glm::vec2 OnScreen(const glm::vec3 &point) const { return View().ToScreen(point).value(); }
        /// A place on a handle: so many window units from the object along a direction in the world.
        glm::vec2 Along(const glm::vec3 &direction, float units) const
        {
            const glm::vec3 middle(place.position);
            return OnScreen(middle + glm::normalize(direction) * units * View().UnitAt(middle));
        }
        std::optional<GizmoHandle> At(const glm::vec2 &mouse) const { return TransformGizmo(View(), place).HandleAt(mouse); }
        TransformDrag Grab(Kind kind, int axis, const glm::vec2 &mouse) const { return {View(), place, {kind, axis}, mouse}; }
    };

    bool Near(const glm::dvec3 &a, const glm::dvec3 &b, double most = 1e-9) { return glm::distance(a, b) < most; }

    const glm::vec3 kDirections[] = {{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}};
}

TEST_CASE_FIXTURE(GizmoFixture, "Every handle can be found, as large from near as from far")
{
    place.position = {3.0, -2.0, 1.0};
    for (const float distance : {4.0f, 400.0f})
    {
        LookFrom(glm::vec3(place.position) + glm::normalize(glm::vec3(0.6f, 0.5f, 0.9f)) * distance);
        for (int axis = 0; axis < 3; ++axis)
        {
            CAPTURE(axis);
            CHECK(At(Along(kDirections[axis], 115.0f)) == GizmoHandle{Kind::Move, axis});
            const glm::vec3 between = kDirections[(axis + 1) % 3] + kDirections[(axis + 2) % 3];
            CHECK(At(Along(between, 80.0f)) == GizmoHandle{Kind::Turn, axis});
            // Other handles may cross these places, but not this ring.
            const GizmoHandle ring{Kind::Turn, axis};
            CHECK_FALSE((At(Along(between, 115.0f)) == ring));
            CHECK_FALSE_MESSAGE((At(Along(-between, 80.0f)) == ring), "its far half is not there");
        }
        CHECK(At(Along({1.0f, 0.0f, 0.0f}, 0.0f)) == GizmoHandle{Kind::Body, 0});
    }
}

TEST_CASE_FIXTURE(GizmoFixture, "Seen from the front, the object's middle stays free of rings, and nothing points at the camera")
{
    const glm::vec2 middle = OnScreen({0.0f, 0.0f, 0.0f});
    CHECK_FALSE(At(middle + glm::vec2(0.0f, 14.0f)));
    CHECK(At(middle + glm::vec2(0.0f, 40.0f)) == GizmoHandle{Kind::Turn, 0});
    CHECK(At(middle + glm::vec2(40.0f, 0.0f)) == GizmoHandle{Kind::Turn, 1});
    CHECK(At(middle + glm::vec2(56.5f, 56.5f)) == GizmoHandle{Kind::Turn, 2});
    CHECK(At(middle) == GizmoHandle{Kind::Body, 0});
}

TEST_CASE_FIXTURE(GizmoFixture, "An object behind the camera has no handles")
{
    camera.front = -camera.front;
    CHECK_FALSE(At({400.0f, 300.0f}));
    CHECK(TransformGizmo(View(), place).Draw(std::nullopt).empty());
}

TEST_CASE_FIXTURE(GizmoFixture, "An arrow moves the object along its axis, and the arrow stays under the mouse")
{
    place.position = {1.25, 0.5, -2.0};
    LookFrom({6.0f, 5.0f, 8.0f});
    for (int axis = 0; axis < 3; ++axis)
    {
        CAPTURE(axis);
        const glm::vec3 middle(place.position);
        const glm::vec3 grabbed = middle + kDirections[axis] * 1.5f;
        TransformDrag drag = Grab(Kind::Move, axis, OnScreen(grabbed));
        glm::dvec3 wanted = place.position;
        wanted[axis] += 2.0;
        CHECK(Near(drag.MoveTo(OnScreen(grabbed + kDirections[axis] * 2.0f)).position, wanted));
        // Beside the arrow, only the way along it counts.
        const glm::vec3 beside = glm::cross(kDirections[axis], glm::normalize(middle - camera.transform.Pos)) * 0.7f;
        CHECK(drag.MoveTo(OnScreen(grabbed + kDirections[axis] * 2.0f + beside)).position[axis] ==
              doctest::Approx(wanted[axis]).epsilon(0.02));
        CHECK(Near(drag.MoveTo(OnScreen(grabbed)).position, place.position));
        CHECK(Near(drag.MoveTo(OnScreen(grabbed)).degrees, place.degrees));
    }
}

TEST_CASE_FIXTURE(GizmoFixture, "The object itself moves in the plane that faces the camera most")
{
    struct Case
    {
        glm::vec3 eye;
        int fixed; ///< The axis it keeps its place on
    };
    for (const Case &c : {Case{{1.0f, 2.0f, 10.0f}, 2}, Case{{-9.0f, 2.0f, 1.0f}, 0}, Case{{1.0f, 9.0f, 4.0f}, 1}})
    {
        CAPTURE(c.fixed);
        LookFrom(c.eye);
        glm::dvec3 to(1.5, -2.25, 0.75);
        to[c.fixed] = 0.0;
        TransformDrag drag = Grab(Kind::Body, 0, OnScreen({0.0f, 0.0f, 0.0f}));
        CHECK(Near(drag.MoveTo(OnScreen(glm::vec3(to))).position, to));
    }
}

TEST_CASE_FIXTURE(GizmoFixture, "Dragging past the horizon leaves the object where it last was")
{
    LookFrom({0.0f, 9.0f, 10.0f});
    camera.front = glm::normalize(glm::vec3(0.0f, -0.75f, -0.7f)); // The ground faces it most, and the horizon is above.
    const glm::vec2 start = OnScreen({0.0f, 0.0f, 0.0f});
    TransformDrag drag = Grab(Kind::Body, 0, start);
    glm::dvec3 last(0.0);
    for (float y = start.y; y > -900.0f; y -= 10.0f)
    {
        const glm::dvec3 now = drag.MoveTo({start.x, y}).position;
        CHECK(now.z <= last.z);
        last = now;
    }
    CHECK(last.z < -20.0);
    CHECK(last.z > -300.0);
}

TEST_CASE_FIXTURE(GizmoFixture, "Values stay short, and finer from close by")
{
    place.position = {1.0 / 3.0, 0.1234567, 7.0};
    LookFrom({0.3f, 0.1f, 17.0f});
    TransformDrag drag = Grab(Kind::Body, 0, {400.0f, 300.0f});
    const glm::dvec3 far = drag.MoveTo({433.0f, 300.0f}).position;
    CHECK(far.x == std::round(far.x * 100.0) / 100.0);
    CHECK(far.x != place.position.x);
    CHECK_MESSAGE(far.y == place.position.y, "a value that wasn't dragged keeps all its digits");
    CHECK(far.z == 7.0);

    LookFrom({0.3f, 0.1f, 7.1f});
    TransformDrag close = Grab(Kind::Body, 0, {400.0f, 300.0f});
    const double x = close.MoveTo({433.0f, 300.0f}).position.x;
    CHECK(x == std::round(x * 10000.0) / 10000.0);
    CHECK(std::abs(x - place.position.x) < 0.01);
    CHECK(x != place.position.x);
}

TEST_CASE_FIXTURE(GizmoFixture, "A ring changes only its own rotation value, and turns the object with the mouse")
{
    for (const glm::dvec3 &degrees : {glm::dvec3(0.0), glm::dvec3(20.0, 35.0, -50.0)})
    {
        place.degrees = degrees;
        for (int axis = 0; axis < 3; ++axis)
        {
            CAPTURE(axis);
            // Look at the ring from its axis' side, a little askew. Its axis is where the drag must turn around.
            const glm::vec3 around = TransformGizmo::TurnAxis(axis, degrees);
            LookFrom(around * 10.0f + glm::vec3(1.0f, 2.0f, 1.5f));
            const glm::vec3 side = glm::normalize(glm::cross(around, glm::vec3(0.3f, 0.5f, 0.8f)));
            const auto on = [&](float angle) { return Along(glm::angleAxis(glm::radians(angle), around) * side, 80.0f); };
            TransformDrag drag = Grab(Kind::Turn, axis, on(0.0f));
            ObjectPlace now;
            for (float angle = 5.0f; angle <= 400.0f; angle += 5.0f)
            {
                now = drag.MoveTo(on(angle));
            }
            glm::dvec3 wanted = degrees;
            wanted[axis] += 40.0; // More than once around
            CHECK(Near(now.degrees, wanted));
            CHECK(Near(now.position, place.position));

            // The value and the picture agree: the object has turned by as much around the ring's axis.
            const glm::quat turned = SceneTransform::FromDegrees(now.degrees) *
                                     glm::inverse(SceneTransform::FromDegrees(degrees));
            CHECK(std::abs(glm::dot(turned, glm::angleAxis(glm::radians(40.0f), around))) == doctest::Approx(1.0f));
        }
    }
}

TEST_CASE_FIXTURE(GizmoFixture, "A ring seen from its side turns the object's front along with the mouse")
{
    const glm::vec2 middle = OnScreen({0.0f, 0.0f, 0.0f});
    TransformDrag across = Grab(Kind::Turn, 1, middle + glm::vec2(30.0f, 0.0f));
    CHECK(across.MoveTo(middle + glm::vec2(110.0f, 0.0f)).degrees.y == doctest::Approx(57.0));
    TransformDrag down = Grab(Kind::Turn, 0, middle + glm::vec2(0.0f, -30.0f));
    CHECK(down.MoveTo(middle + glm::vec2(0.0f, 50.0f)).degrees.x == doctest::Approx(57.0));
    CHECK(down.MoveTo(middle + glm::vec2(80.0f, -30.0f)).degrees.x == 0.0);
}

TEST_CASE_FIXTURE(GizmoFixture, "The handle under the mouse lights up")
{
    const TransformGizmo gizmo(View(), place);
    const auto count = [&](const std::optional<GizmoHandle> &lit)
    {
        int bright = 0;
        for (const ScreenLine &line : gizmo.Draw(lit))
        {
            bright += line.color.r > 0.9f && line.color.g > 0.8f && line.color.b < 0.5f;
        }
        return bright;
    };
    CHECK(count(std::nullopt) == 0);
    CHECK(count(GizmoHandle{Kind::Move, 1}) == 2);
    CHECK(count(GizmoHandle{Kind::Turn, 2}) > 40);
}

TEST_CASE_FIXTURE(GizmoFixture, "Without perspective, what is dragged stays under the mouse wherever it is")
{
    place.position = {4.0, 0.0, -6.0};
    camera.transform.Pos = {0.0f, 12.0f, 9.0f};
    camera.SetYawPitch(90.0f, -55.0f);
    camera.SetOrthographic(20.0f);
    CHECK(View().UnitAt(glm::vec3(place.position)) == doctest::Approx(20.0f / 600.0f));
    CHECK(At(Along(kDirections[0], 115.0f)) == GizmoHandle{Kind::Move, 0});
    CHECK(At(Along(kDirections[2], 115.0f)) == GizmoHandle{Kind::Move, 2});
    const glm::vec2 start = OnScreen(glm::vec3(place.position));
    const glm::vec2 end = start + glm::vec2(90.0f, 40.0f);
    const ObjectPlace moved = Grab(Kind::Body, 0, start).MoveTo(end);
    CHECK_MESSAGE(moved.position.y == 0.0, "from above, a drag goes over the ground");
    CHECK(glm::distance(OnScreen(glm::vec3(moved.position)), end) < 1.0f);
}

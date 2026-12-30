/** @file ScreenToGround.h The place on the ground under a point of the window. */
#pragma once

#include "Camera.h"

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <optional>

/**
 * @brief Finds what a point of the window shows of a level ground
 *
 * Works from the camera's matrices, so for any projection.
 *
 * @param cursor From the window's top left, in the same units as @p windowSize
 * @param height The ground's y
 * @return Nothing if the ground isn't there, as in the sky
 */
inline std::optional<glm::vec3> PointOnGround(const Camera &camera, glm::vec2 cursor, glm::vec2 windowSize,
                                              float height)
{
    if (windowSize.x <= 0.0f || windowSize.y <= 0.0f)
    {
        return std::nullopt;
    }
    const glm::vec3 eye = camera.transform.Pos;
    const glm::dmat4 toWorld =
        glm::inverse(glm::dmat4(camera.Projection) * glm::dmat4(glm::lookAt(eye, eye + camera.front, camera.up)));
    const glm::dvec2 onScreen(2.0 * cursor.x / windowSize.x - 1.0, 1.0 - 2.0 * cursor.y / windowSize.y);
    const auto toPoint = [&](double depth)
    {
        const glm::dvec4 point = toWorld * glm::dvec4(onScreen, depth, 1.0);
        return glm::dvec3(point) / point.w;
    };
    // The cursor covers the line from the near end of the view to the far end.
    const glm::dvec3 from = toPoint(-1.0);
    const glm::dvec3 to = toPoint(1.0);
    const double share = (height - from.y) / (to.y - from.y);
    if (!(share >= 0.0 && share <= 1.0))
    {
        return std::nullopt;
    }
    return glm::vec3(from + (to - from) * share);
}

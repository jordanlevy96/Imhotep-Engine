/** @file TransformGizmo.cpp Where an object's handles are on screen, and what dragging them does. */
#include "editor/TransformGizmo.h"

#include "Camera.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>

namespace
{
    // Window units.
    constexpr float kRing = 80.0f;       ///< Radius
    constexpr float kArrowStart = 92.0f; ///< Outside the rings, so that nothing overlaps when seen from the front
    constexpr float kArrowEnd = 138.0f;
    constexpr float kArrowHead = 16.0f;
    constexpr float kMiddle = 28.0f; ///< Kept free of rings, so that the object can be held there
    constexpr float kDot = 10.0f;    ///< Width
    constexpr float kLine = 3.0f;    ///< Width
    constexpr float kReach = 7.0f;   ///< How near the mouse must be

    constexpr int kRingParts = 64;
    constexpr float kEdgeOn = 0.25f; ///< A ring whose axis is this far across the line of sight looks like a line
    constexpr float kFarthest = 20.0f; ///< Times the object's distance; beyond that a small move of the mouse goes too far

    glm::vec3 WorldAxis(int axis)
    {
        glm::vec3 direction(0.0f);
        direction[axis] = 1.0f;
        return direction;
    }

    float DistanceTo(const ScreenLine &line, const glm::vec2 &point)
    {
        const glm::vec2 along = line.to - line.from;
        const float length = glm::dot(along, along);
        const float share = length > 0.0f ? std::clamp(glm::dot(point - line.from, along) / length, 0.0f, 1.0f) : 0.0f;
        return glm::distance(point, line.from + along * share);
    }

    /// Rounds to this many decimals, as the double nearest to what someone would type.
    double Round(double value, int decimals)
    {
        const double scale = std::pow(10.0, decimals);
        return std::round(value * scale) / scale;
    }
}

GizmoView::GizmoView(const Camera &camera, const glm::vec2 &size)
    : m_size(glm::max(size, glm::vec2(1.0f))), m_flat(camera.IsOrthographic()),
      m_eye(camera.transform.Pos), m_front(glm::normalize(camera.front))
{
    m_viewProjection = camera.Projection * glm::lookAt(m_eye, m_eye + m_front, camera.up);
    m_fromScreen = glm::inverse(m_viewProjection);
    m_unitAtDepthOne = 2.0f / (camera.Projection[1][1] * m_size.y);
}

std::optional<glm::vec2> GizmoView::ToScreen(const glm::vec3 &point) const
{
    const glm::vec4 clip = m_viewProjection * glm::vec4(point, 1.0f);
    if (clip.w < 1e-3f)
    {
        return std::nullopt;
    }
    return glm::vec2(clip.x / clip.w + 1.0f, 1.0f - clip.y / clip.w) * m_size / 2.0f;
}

float GizmoView::UnitAt(const glm::vec3 &point) const
{
    return m_flat ? m_unitAtDepthOne : glm::dot(point - m_eye, m_front) * m_unitAtDepthOne;
}

glm::vec3 GizmoView::DirectionTo(const glm::vec3 &point) const
{
    return m_flat ? m_front : glm::normalize(point - m_eye);
}

std::optional<glm::vec3> GizmoView::OnPlane(const glm::vec2 &at, const glm::vec3 &point, const glm::vec3 &normal) const
{
    const glm::vec4 beyond = m_fromScreen * glm::vec4(2.0f * at.x / m_size.x - 1.0f, 1.0f - 2.0f * at.y / m_size.y, 0.5f, 1.0f);
    const glm::vec3 place = glm::vec3(beyond) / beyond.w;
    const glm::vec3 sight = m_flat ? m_front : glm::normalize(place - m_eye);
    const float facing = glm::dot(sight, normal);
    if (m_flat)
    {
        // Any point of the line of sight will do, and nothing is behind the camera.
        return std::abs(facing) < 0.05f ? std::nullopt : std::optional(place + sight * (glm::dot(point - place, normal) / facing));
    }
    if (std::abs(facing) < 1e-5f)
    {
        return std::nullopt;
    }
    const float distance = glm::dot(point - m_eye, normal) / facing;
    if (distance <= 0.0f || distance > kFarthest * glm::distance(point, m_eye))
    {
        return std::nullopt;
    }
    return m_eye + sight * distance;
}

glm::vec3 TransformGizmo::TurnAxis(int axis, const glm::dvec3 &degrees)
{
    // Around X first, then Y, then Z: what comes later carries the earlier axes along.
    glm::vec3 later(0.0f);
    for (int i = axis + 1; i < 3; ++i)
    {
        later[i] = glm::radians(static_cast<float>(degrees[i]));
    }
    return glm::quat(later) * WorldAxis(axis);
}

TransformGizmo::TransformGizmo(const GizmoView &view, const ObjectPlace &place)
{
    const glm::vec3 middle(place.position);
    const auto middleOnScreen = view.ToScreen(middle);
    if (!middleOnScreen)
    {
        return;
    }
    const float unit = view.UnitAt(middle);
    const glm::vec3 sight = view.DirectionTo(middle);
    const auto add = [&](const GizmoHandle &handle, const glm::vec3 &from, const glm::vec3 &to, float fromWidth, float toWidth)
    {
        const auto start = view.ToScreen(middle + from * unit);
        const auto end = view.ToScreen(middle + to * unit);
        if (start && end)
        {
            m_parts.push_back({handle, {*start, *end, fromWidth, toWidth, {}}});
        }
    };

    for (int axis = 0; axis < 3; ++axis)
    {
        const GizmoHandle handle{GizmoHandle::Kind::Turn, axis};
        const glm::vec3 around = TurnAxis(axis, place.degrees);
        const glm::vec3 side = glm::normalize(glm::cross(around, std::abs(around.y) < 0.9f ? WorldAxis(1) : WorldAxis(0)));
        const glm::vec3 other = glm::cross(around, side);
        const auto at = [&](int part)
        {
            const float angle = glm::two_pi<float>() * static_cast<float>(part) / kRingParts;
            return side * std::cos(angle) + other * std::sin(angle);
        };
        for (int part = 0; part < kRingParts; ++part)
        {
            // Only the half in front, or all of a ring that faces the camera.
            const glm::vec3 between = glm::normalize(at(part) + at(part + 1));
            const auto shown = view.ToScreen(middle + between * kRing * unit);
            if (glm::dot(between, sight) < 0.1f && shown && glm::distance(*shown, *middleOnScreen) > kMiddle)
            {
                add(handle, at(part) * kRing, at(part + 1) * kRing, kLine, kLine);
            }
        }
    }
    for (int axis = 0; axis < 3; ++axis)
    {
        const glm::vec3 direction = WorldAxis(axis);
        if (std::abs(glm::dot(direction, sight)) < 0.95f) // Else it points at the camera, and there is no way to pull it.
        {
            const GizmoHandle handle{GizmoHandle::Kind::Move, axis};
            add(handle, direction * kArrowStart, direction * (kArrowEnd - kArrowHead), kLine, kLine);
            add(handle, direction * (kArrowEnd - kArrowHead), direction * kArrowEnd, kArrowHead * 0.8f, 0.0f);
        }
    }
    add({GizmoHandle::Kind::Body, 0}, glm::vec3(0.0f), glm::vec3(0.0f), kDot, kDot);
}

std::optional<GizmoHandle> TransformGizmo::HandleAt(const glm::vec2 &mouse) const
{
    std::optional<GizmoHandle> nearest;
    float least = kReach;
    for (const Part &part : m_parts)
    {
        const float distance = DistanceTo(part.line, mouse);
        if (distance < least)
        {
            least = distance;
            nearest = part.handle;
        }
    }
    return nearest;
}

std::vector<ScreenLine> TransformGizmo::Draw(const std::optional<GizmoHandle> &lit) const
{
    const glm::vec4 colors[] = {{0.93f, 0.26f, 0.29f, 1.0f}, {0.45f, 0.80f, 0.22f, 1.0f}, {0.27f, 0.55f, 0.97f, 1.0f}};
    const glm::vec4 white(1.0f);
    const glm::vec4 bright(1.0f, 0.88f, 0.35f, 1.0f);
    const glm::vec4 edge(0.09f, 0.09f, 0.11f, 1.0f);

    // A dark edge under everything, to stand out from a bright scene. Not see-through: the parts of a ring overlap.
    std::vector<ScreenLine> lines;
    lines.reserve(m_parts.size() * 2);
    for (const Part &part : m_parts)
    {
        ScreenLine line = part.line;
        line.fromWidth += 2.0f;
        line.toWidth += 2.0f;
        line.color = edge;
        lines.push_back(line);
    }
    for (const Part &part : m_parts)
    {
        ScreenLine line = part.line;
        line.color = lit && *lit == part.handle                ? bright
                     : part.handle.kind == GizmoHandle::Kind::Body ? white
                                                               : colors[part.handle.axis];
        lines.push_back(line);
    }
    return lines;
}

TransformDrag::TransformDrag(const GizmoView &view, const ObjectPlace &start, const GizmoHandle &handle, const glm::vec2 &mouse,
                             const std::optional<glm::vec3> &held)
    : m_view(view), m_start(start), m_held(held.value_or(glm::vec3(start.position))), m_place(start), m_handle(handle), m_mouse(mouse)
{
    const glm::vec3 middle(start.position);
    const glm::vec3 sight = view.DirectionTo(middle);
    if (handle.kind == GizmoHandle::Kind::Body)
    {
        const glm::vec3 facing = glm::abs(view.GetFront());
        m_normal = WorldAxis(facing.x > facing.y && facing.x > facing.z ? 0 : facing.y > facing.z ? 1 : 2);
    }
    else if (handle.kind == GizmoHandle::Kind::Move)
    {
        // The plane through the arrow that faces the camera most.
        const glm::vec3 along = WorldAxis(handle.axis);
        const glm::vec3 across = sight - along * glm::dot(sight, along);
        m_normal = glm::length(across) > 1e-3f ? glm::normalize(across) : view.GetFront();
    }
    else
    {
        m_normal = TransformGizmo::TurnAxis(handle.axis, start.degrees);
        m_edgeOn = std::abs(glm::dot(m_normal, sight)) < kEdgeOn;
    }
    m_from = view.OnPlane(mouse, m_held, m_normal);
}

void TransformDrag::Shift(const glm::vec3 &by)
{
    const float unit = m_view.UnitAt(m_held);
    const int decimals = std::clamp(static_cast<int>(std::ceil(-std::log10(std::max(unit, 1e-6f)))), 0, 6);
    for (int axis = 0; axis < 3; ++axis)
    {
        const bool moved = std::abs(by[axis]) * std::pow(10.0, decimals) >= 0.5;
        m_place.position[axis] = moved ? Round(m_start.position[axis] + by[axis], decimals) : m_start.position[axis];
    }
}

float TransformDrag::AngleTo(const glm::vec2 &mouse)
{
    const glm::vec3 middle(m_start.position);
    if (m_edgeOn)
    {
        // Which way the front of the ring goes on screen, and how far for one radian.
        const glm::vec3 front = -m_view.DirectionTo(middle);
        const float radius = kRing * m_view.UnitAt(middle);
        const auto from = m_view.ToScreen(middle);
        const auto to = m_view.ToScreen(middle + glm::normalize(glm::cross(m_normal, front)) * radius);
        const glm::vec2 way = from && to ? *to - *from : glm::vec2(0.0f);
        return glm::length(way) > 1.0f ? glm::dot(mouse - m_mouse, glm::normalize(way)) / kRing : m_angle;
    }
    const auto now = m_view.OnPlane(mouse, middle, m_normal);
    if (!m_from || !now)
    {
        return m_angle;
    }
    const glm::vec3 a = *m_from - middle;
    const glm::vec3 b = *now - middle;
    return std::atan2(glm::dot(m_normal, glm::cross(a, b)), glm::dot(a, b));
}

ObjectPlace TransformDrag::MoveTo(const glm::vec2 &mouse)
{
    if (m_handle.kind == GizmoHandle::Kind::Turn)
    {
        m_angle = AngleTo(mouse);
        const double by = glm::degrees(m_angle);
        const double was = m_start.degrees[m_handle.axis];
        m_place.degrees[m_handle.axis] = std::abs(by) < 0.5 ? was : std::remainder(Round(was + by, 0), 360.0);
    }
    else if (const auto now = m_view.OnPlane(mouse, m_held, m_normal); now && m_from)
    {
        const glm::vec3 by = *now - *m_from;
        Shift(m_handle.kind == GizmoHandle::Kind::Move ? WorldAxis(m_handle.axis) * by[m_handle.axis]
                                                       : by * (glm::vec3(1.0f) - glm::abs(m_normal)));
    }
    return m_place;
}

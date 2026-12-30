/** @file TransformGizmo.h Handles in the editor's scene view that move and turn the selected object. */
#pragma once

#include "editor/ScreenLine.h"

#include <glm/glm.hpp>

#include <optional>
#include <vector>

class Camera;

/// The camera's picture of the scene, measured in window units from its top left corner.
class GizmoView
{
public:
    GizmoView(const Camera &camera, const glm::vec2 &size);

    /// Where a point shows, or none when it is behind the camera.
    std::optional<glm::vec2> ToScreen(const glm::vec3 &point) const;
    /// Size in the world of one window unit, at the depth of a point.
    float UnitAt(const glm::vec3 &point) const;
    /// Where the line of sight through a place on screen meets a plane. None when it doesn't, or only far beyond it.
    std::optional<glm::vec3> OnPlane(const glm::vec2 &at, const glm::vec3 &point, const glm::vec3 &normal) const;
    glm::vec3 DirectionTo(const glm::vec3 &point) const;
    const glm::vec3 &GetFront() const { return m_front; }

private:
    bool m_flat; ///< No perspective
    glm::mat4 m_viewProjection;
    glm::mat4 m_fromScreen;
    glm::vec2 m_size;
    glm::vec3 m_eye;
    glm::vec3 m_front;
    float m_unitAtDepthOne;
};

/// Position and rotation as the scene file has them. Double, so that a value nobody dragged stays as it was typed.
struct ObjectPlace
{
    glm::dvec3 position{0.0};
    glm::dvec3 degrees{0.0}; ///< See SceneTransform::FromDegrees()
};

/// A part of the object's handles.
struct GizmoHandle
{
    enum class Kind
    {
        Body, ///< The object itself, or the dot in its middle: moves in the plane of two axes that faces the camera most
        Move, ///< An arrow: moves along one axis
        Turn  ///< A ring: changes the rotation around one axis
    };
    Kind kind = Kind::Body;
    int axis = 0; ///< 0 to 2 for X, Y and Z

    bool operator==(const GizmoHandle &other) const { return kind == other.kind && axis == other.axis; }
};

/**
 * Three arrows, three rings and a dot around an object, as large on screen from any distance.
 *
 * Each ring changes exactly one of the three rotation values that the scene file has. The values apply in order, so the
 * rings for X and Y tilt along with the values that come after them.
 */
class TransformGizmo
{
public:
    TransformGizmo(const GizmoView &view, const ObjectPlace &place);

    /// The handle under the mouse, or none.
    std::optional<GizmoHandle> HandleAt(const glm::vec2 &mouse) const;
    /// Everything to draw, with one handle lit up.
    std::vector<ScreenLine> Draw(const std::optional<GizmoHandle> &lit) const;

    /// Direction that a ring turns around.
    static glm::vec3 TurnAxis(int axis, const glm::dvec3 &degrees);

private:
    struct Part
    {
        GizmoHandle handle;
        ScreenLine line; ///< Without a color
    };
    std::vector<Part> m_parts;
};

/// One drag of a handle, from the press to the release of the mouse button.
class TransformDrag
{
public:
    /// @param held What the mouse holds when that is a part away from the object itself; it stays under the mouse.
    TransformDrag(const GizmoView &view, const ObjectPlace &start, const GizmoHandle &handle, const glm::vec2 &mouse,
                  const std::optional<glm::vec3> &held = std::nullopt);

    /// Where the object goes with the mouse here. Rounded to what the eye can tell apart at this distance, and to whole
    /// degrees, so that the scene file stays readable.
    ObjectPlace MoveTo(const glm::vec2 &mouse);
    const GizmoHandle &GetHandle() const { return m_handle; }

private:
    void Shift(const glm::vec3 &by);
    /// Angle from where the mouse went down to where it is now.
    float AngleTo(const glm::vec2 &mouse);

    GizmoView m_view;
    ObjectPlace m_start;
    glm::vec3 m_held; ///< The object's place, or that of the held part
    ObjectPlace m_place;
    GizmoHandle m_handle;
    glm::vec2 m_mouse;     ///< Where it went down
    glm::vec3 m_normal;    ///< Of the plane the mouse moves on in the world
    std::optional<glm::vec3> m_from; ///< Where it went down on that plane
    bool m_edgeOn = false; ///< The ring looks like a line, so the mouse moves along it and not around
    float m_angle = 0.0f;  ///< The last one, for where the mouse isn't on the plane
};

/** @file EditorCamera.h Moves the camera the editor's scene view looks through. */
#pragma once

#include "systems/SceneCamera.h"

#include <glm/glm.hpp>

class Camera;

/**
 * The editor's own view of the scene. It is never saved, and the game doesn't see it.
 *
 * Turning, sliding and zooming depend on how far away the thing being looked at is, so each takes a target. The view
 * works with a point straight ahead at the target's depth, so it never jumps.
 */
class EditorCamera
{
public:
    explicit EditorCamera(Camera &camera) : m_camera(camera) {}

    /// Sets the place that Reset() goes to.
    void SetHome(const SceneCamera &place) { m_home = place; }
    void Reset();
    bool IsHome() const;

    /// Where the view is now, in the words of a scene file's `camera`
    SceneCamera GetPlace() const;

    /// Takes perspective away or brings it back. What is as far away as the target keeps its size.
    void SetPerspective(bool on, const glm::vec3 &target);

    /// The point straight ahead that is as far away as the target.
    glm::vec3 Ahead(const glm::vec3 &target) const;

    /// Circles around the point ahead. The scene follows a mouse that moved by @p moved window units.
    void Turn(const glm::vec2 &moved, const glm::vec3 &target);

    /// Moves sideways, up and down, so that the point ahead stays under the mouse in a view this high.
    void Slide(const glm::vec2 &moved, const glm::vec3 &target, float viewHeight);

    /// Positive steps of the mouse wheel go closer, each by the same share of the distance. Without perspective, where
    /// going closer would change nothing, each shows less of the scene by that share.
    void Zoom(float steps, const glm::vec3 &target);

    /// Keeps the direction and goes where a ball around @p center fills much of the view.
    void LookAt(const glm::vec3 &center, float radius);

private:
    /// How far ahead the target is. Something close by or behind counts as a little ahead.
    float DepthOf(const glm::vec3 &target) const;
    void SetDirection(float yaw, float pitch);
    /// World units from the bottom of the view to its top, this far ahead, with perspective
    float HeightAt(float depth) const;

    Camera &m_camera;
    SceneCamera m_home;
    float m_yaw = SceneCamera().yaw;
    float m_pitch = 0.0f;
};

/** @file EditorCamera.cpp Turning, sliding and zooming the editor's scene view. */
#include "editor/EditorCamera.h"

#include "Camera.h"

#include <algorithm>
#include <cmath>

namespace
{
    constexpr float kDegreesPerUnit = 0.3f;  ///< Of a turn, for each window unit the mouse moves
    constexpr float kZoomStep = 0.85f;       ///< Share of the distance that is left after one step
    constexpr float kLeastDepth = 1.0f;      ///< So that zooming goes on through a target instead of stopping before it
    constexpr float kSteepest = 89.0f;       ///< Straight up or down, left and right would have no meaning
}

void EditorCamera::Reset()
{
    m_home.Apply(m_camera);
    SetDirection(m_home.yaw, m_home.pitch);
}

bool EditorCamera::IsHome() const
{
    // Turned the same way: SetDirection() may have written the same angles in another way.
    const auto differ = [](float a, float b) { return std::abs(std::remainder(a - b, 360.0f)) > 1e-3f; };
    return m_camera.transform.Pos == m_home.position && m_camera.viewHeight == m_home.viewHeight &&
           !differ(m_yaw, m_home.yaw) && !differ(m_pitch, std::clamp(m_home.pitch, -kSteepest, kSteepest));
}

SceneCamera EditorCamera::GetPlace() const
{
    return {m_camera.transform.Pos, m_yaw, m_pitch, m_camera.viewHeight, m_camera.fov};
}

float EditorCamera::HeightAt(float depth) const
{
    return 2.0f * depth * std::tan(glm::radians(m_camera.fov) / 2.0f);
}

void EditorCamera::SetPerspective(bool on, const glm::vec3 &target)
{
    if (on == !m_camera.IsOrthographic())
    {
        return;
    }
    if (on)
    {
        const glm::vec3 ahead = Ahead(target);
        const float depth = m_camera.viewHeight / HeightAt(1.0f);
        m_camera.SetPerspective(m_camera.fov);
        m_camera.transform.Pos = ahead - m_camera.front * depth;
    }
    else
    {
        m_camera.SetOrthographic(HeightAt(DepthOf(target)));
    }
}

float EditorCamera::DepthOf(const glm::vec3 &target) const
{
    return std::max(glm::dot(target - m_camera.transform.Pos, m_camera.front), kLeastDepth);
}

glm::vec3 EditorCamera::Ahead(const glm::vec3 &target) const
{
    return m_camera.transform.Pos + m_camera.front * DepthOf(target);
}

void EditorCamera::SetDirection(float yaw, float pitch)
{
    m_yaw = std::remainder(yaw, 360.0f);
    m_pitch = std::clamp(pitch, -kSteepest, kSteepest);
    m_camera.SetYawPitch(m_yaw, m_pitch);
}

void EditorCamera::Turn(const glm::vec2 &moved, const glm::vec3 &target)
{
    const float depth = DepthOf(target);
    const glm::vec3 ahead = Ahead(target);
    SetDirection(m_yaw + moved.x * kDegreesPerUnit, m_pitch - moved.y * kDegreesPerUnit);
    m_camera.transform.Pos = ahead - m_camera.front * depth;
}

void EditorCamera::Slide(const glm::vec2 &moved, const glm::vec3 &target, float viewHeight)
{
    const float shown = m_camera.IsOrthographic() ? m_camera.viewHeight : HeightAt(DepthOf(target));
    const float unit = shown / std::max(viewHeight, 1.0f);
    const glm::vec3 right = glm::normalize(glm::cross(m_camera.front, m_camera.up));
    const glm::vec3 up = glm::cross(right, m_camera.front);
    m_camera.transform.Pos += (up * moved.y - right * moved.x) * unit;
}

void EditorCamera::Zoom(float steps, const glm::vec3 &target)
{
    if (m_camera.IsOrthographic())
    {
        m_camera.SetOrthographic(std::clamp(m_camera.viewHeight * std::pow(kZoomStep, steps), 0.01f, 10000.0f));
        return;
    }
    m_camera.transform.Pos += m_camera.front * DepthOf(target) * (1.0f - std::pow(kZoomStep, steps));
}

void EditorCamera::LookAt(const glm::vec3 &center, float radius)
{
    constexpr float room = 1.6f; ///< Around the ball
    const float distance = std::max(radius * room / std::sin(glm::radians(m_camera.fov) / 2.0f), kLeastDepth);
    m_camera.transform.Pos = center - m_camera.front * distance;
    if (m_camera.IsOrthographic())
    {
        m_camera.SetOrthographic(HeightAt(distance));
    }
}

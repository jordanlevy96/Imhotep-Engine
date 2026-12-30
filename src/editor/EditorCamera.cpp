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

void EditorCamera::SetHome(const glm::vec3 &position)
{
    m_home = position;
    Reset();
}

void EditorCamera::Reset()
{
    m_camera.transform.Pos = m_home;
    SetDirection(kHomeYaw, 0.0f);
}

bool EditorCamera::IsHome() const
{
    return m_camera.transform.Pos == m_home && m_yaw == kHomeYaw && m_pitch == 0.0f;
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
    const float unit = 2.0f * DepthOf(target) * std::tan(glm::radians(m_camera.fov) / 2.0f) / std::max(viewHeight, 1.0f);
    const glm::vec3 right = glm::normalize(glm::cross(m_camera.front, m_camera.up));
    const glm::vec3 up = glm::cross(right, m_camera.front);
    m_camera.transform.Pos += (up * moved.y - right * moved.x) * unit;
}

void EditorCamera::Zoom(float steps, const glm::vec3 &target)
{
    m_camera.transform.Pos += m_camera.front * DepthOf(target) * (1.0f - std::pow(kZoomStep, steps));
}

void EditorCamera::LookAt(const glm::vec3 &center, float radius)
{
    constexpr float room = 1.6f; ///< Around the ball
    const float distance = std::max(radius * room / std::sin(glm::radians(m_camera.fov) / 2.0f), kLeastDepth);
    m_camera.transform.Pos = center - m_camera.front * distance;
}

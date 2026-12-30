/** @file SceneCamera.h Where a scene is seen from. */
#pragma once

#include <glm/glm.hpp>

#include <optional>

class Camera;

namespace YAML
{
    class Node;
}

/**
 * @brief Where a scene is seen from, and with or without perspective
 *
 * Read from the scene file's optional `camera` block, where every field is optional:
 * @code{.yaml}
 * camera:
 *   position: { x: 0, y: 12, z: 9 }
 *   yaw: 90          # degrees, as in Camera::SetYawPitch: 90 looks along -Z
 *   pitch: -55       # degrees, below 0 looks down
 *   viewHeight: 10   # no perspective, and this many world units from the bottom of the picture to its top
 *   fov: 45          # or perspective with this field of view in degrees, the default
 * @endcode
 *
 * The game starts there. Scripts can still move the camera, from ready() on. The editor opens the scene there.
 */
struct SceneCamera
{
    glm::vec3 position{0.0f, 5.0f, 15.0f};
    float yaw = 90.0f;
    float pitch = 0.0f;
    float viewHeight = 0.0f; ///< 0 with perspective
    float fov = 45.0f;       ///< Counts with perspective only

    /**
     * @param scene Root node of the scene file
     * @return Nothing if the scene has no `camera` block, and so leaves the camera to its scripts
     * @throws YAML::Exception, with the line, for an unknown field or a value the engine can't use
     */
    static std::optional<SceneCamera> FromScene(const YAML::Node &scene);

    void Apply(Camera &camera) const;
};

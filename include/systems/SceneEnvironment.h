/**
 * @file SceneEnvironment.h
 * @brief Scene-wide light: a sun, light from the surroundings, exposure and glow
 */

#pragma once

#include "systems/GlowSettings.h"

#include <glm/glm.hpp>

namespace YAML
{
    class Node;
}

/**
 * @brief The light every lit object in a scene receives, on top of the light its Lighting component names
 *
 * Read from the scene file's optional `environment` block, where every field is optional:
 * @code{.yaml}
 * environment:
 *   sun:
 *     direction: { x: -0.5, y: -1, z: -0.6 }  # the way the light travels
 *     color: { r: 1.0, g: 0.95, b: 0.85 }
 *     intensity: 1.0                          # 0, the default, is no sun
 *     shadows: 1.0                            # how much of the sun its shadows take away, 0 to 1
 *   ambient:                                  # light on the sides no lamp reaches
 *     sky: { r: 0.5, g: 0.5, b: 0.55 }        # on surfaces facing up
 *     ground: { r: 0.35, g: 0.35, b: 0.35 }   # on surfaces facing down
 *   exposure: 1.0                             # brightness of all lit objects
 *   glow:                                     # bright parts of the picture bleed light
 *     strength: 1.0                           # 0, the default without this block, is no glow
 *     threshold: 0.9                          # brightness on screen where glowing starts, 0 to 1
 *     size: 0.1                               # how far it reaches, as a share of the picture's height
 * @endcode
 *
 * @note Colors are display values, like Transform.Color. Shaders convert them (res/shaders/include/Lighting.glsl).
 * @see RenderSystem::SetEnvironment
 */
struct SceneEnvironment
{
    glm::vec3 sunDirection = glm::vec3(0.0f, -1.0f, 0.0f); ///< The way the sun's light travels
    glm::vec3 sunColor = glm::vec3(1.0f);
    float sunIntensity = 0.0f;
    float sunShadows = 1.0f; ///< 0: the sun shines through everything, 1: no sun in the shadows
    glm::vec3 ambientSky = glm::vec3(0.5f, 0.5f, 0.55f);
    glm::vec3 ambientGround = glm::vec3(0.35f);
    float exposure = 1.0f;
    GlowSettings glow;

    /**
     * @brief Read the `environment` block of a scene file
     * @param scene Root node of the scene file; without the block, the result is the defaults
     * @throws YAML::Exception, with the line, for an unknown field or a value the engine can't use
     */
    static SceneEnvironment FromScene(const YAML::Node &scene);
};

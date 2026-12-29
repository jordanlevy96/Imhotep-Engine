/**
 * @file ShadowView.h
 * @brief Where the sun's shadow map looks: which part of the scene it covers and who casts into it
 */

#pragma once

#include <glm/glm.hpp>

#include <cstddef>
#include <optional>
#include <vector>

/**
 * @brief An object as the shadow map sees it. A sphere, so an object that turns in place never changes the view.
 */
struct ShadowObject
{
    glm::vec3 center = glm::vec3(0.0f);
    float radius = 0.0f;
    bool casts = true; ///< False for objects that only receive shadows, such as see-through ones
};

/**
 * @brief The sun's view of the part of a scene that a camera sees
 */
struct ShadowView
{
    /// Room at the map's edge, in map pixels, for the soft edge that Lighting.glsl reads around each point
    static constexpr int MARGIN = 4;

    glm::mat4 worldToClip = glm::mat4(1.0f); ///< For drawing the map
    glm::mat4 worldToMap = glm::mat4(1.0f);  ///< For reading it: x, y and depth from 0 to 1
    float pixelSize = 0.0f;                  ///< World size of one map pixel
    std::vector<std::size_t> casters;        ///< Objects to draw into the map, as indices of the list given to Fit()

    /**
     * @brief Fit one map around every object the camera sees, leaving out what is behind, beside or far beyond them
     *
     * Objects outside the camera's view still cast into it. The covered square moves in whole map pixels and changes
     * size in steps, so shadow edges don't crawl while the camera or the objects move.
     *
     * @param objects Every object that casts or receives shadows
     * @param worldToCamera The camera's projection times its view
     * @param sunDirection The way the light travels, unit length
     * @param groundHeight Height of a flat ground that shows shadows, if the scene has one. An object outside the view
     *                     then still counts as seen when its shadow on the ground is in view.
     * @param mapSize Width and height of the map in pixels, more than twice MARGIN
     * @return Nothing when the camera sees no object
     */
    static std::optional<ShadowView> Fit(const std::vector<ShadowObject> &objects, const glm::mat4 &worldToCamera,
                                         const glm::vec3 &sunDirection, int mapSize,
                                         std::optional<float> groundHeight = std::nullopt);
};

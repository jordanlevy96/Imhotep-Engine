/** @file SkySun.h Where the sun in the sky is, for light that comes from it. No OpenGL. */
#pragma once

#include <glm/glm.hpp>

#include <optional>

/**
 * @brief The sun that a scene's sky shows, as the script that draws the sky tells it (Lua: SkySun)
 *
 * It only says where that sun is. A scene's light uses it when the scene asks for it with `sun.followSky`.
 */
struct SkySun
{
    glm::vec2 screen = glm::vec2(0.5f); ///< For a sky that stays put on the screen: (0, 0) bottom left, (1, 1) top right
    std::optional<glm::vec3> direction; ///< For a sky that turns with the world, instead of screen: from the scene to the sun

    /**
     * @brief The way this sun's light travels, unit length
     * @param worldToCamera The camera's projection times its view, to find the point of the sky behind a place on the screen
     * @param raise Degrees to lift the light above the sun, straight up. It stops just short of overhead.
     */
    glm::vec3 LightDirection(const glm::mat4 &worldToCamera, float raise) const;
};

/** @brief A direction in the world as angles, which are easier to set by hand than x, y and z */
struct SunAngles
{
    float around = 0.0f; ///< Degrees: 0 is where a camera that hasn't turned looks (-z), 90 to its right (+x), 180 behind it
    float height = 0.0f; ///< Degrees above the horizon, 90 is overhead

    /// Where light that travels this way comes from
    static SunAngles FromLight(const glm::vec3 &lightDirection);

    /// The way light from here travels. Straight up and down keep a trace of `around`, so it isn't lost there.
    glm::vec3 ToLight() const;
};

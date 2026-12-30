/** @file SkySun.cpp From a sun in the sky to the way its light travels. */

#include "systems/SkySun.h"

#include <algorithm>
#include <cmath>

SunAngles SunAngles::FromLight(const glm::vec3 &lightDirection)
{
    const glm::vec3 toSun = -glm::normalize(lightDirection);
    SunAngles angles;
    angles.around = glm::degrees(std::atan2(toSun.x, -toSun.z));
    angles.height = glm::degrees(std::atan2(toSun.y, std::hypot(toSun.x, toSun.z)));
    return angles;
}

glm::vec3 SunAngles::ToLight() const
{
    const float up = glm::radians(std::clamp(height, -89.9f, 89.9f));
    const float turn = glm::radians(around);
    return -glm::vec3(std::sin(turn) * std::cos(up), std::sin(up), -std::cos(turn) * std::cos(up));
}

glm::vec3 SkySun::LightDirection(const glm::mat4 &worldToCamera, float raise) const
{
    glm::vec3 toSun;
    if (direction)
    {
        toSun = *direction;
    }
    else
    {
        // From the near to the far end of the line of sight through this place on the screen.
        const glm::dmat4 toWorld = glm::inverse(glm::dmat4(worldToCamera));
        const glm::dvec2 place = glm::dvec2(screen) * 2.0 - 1.0;
        const glm::dvec4 from = toWorld * glm::dvec4(place, -1.0, 1.0);
        const glm::dvec4 to = toWorld * glm::dvec4(place, 0.0, 1.0);
        toSun = glm::vec3(glm::dvec3(to) / to.w - glm::dvec3(from) / from.w);
    }
    if (raise == 0.0f)
    {
        return -glm::normalize(toSun);
    }
    SunAngles angles = SunAngles::FromLight(-toSun);
    angles.height += raise;
    return angles.ToLight();
}

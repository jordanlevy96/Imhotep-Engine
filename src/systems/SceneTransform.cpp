/** @file SceneTransform.cpp Reads a scene object's position, rotation, scale and color. */
#include "systems/SceneTransform.h"

#include <glm/gtc/constants.hpp>
#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cmath>

namespace
{
    template <typename Vector> void ReadGroup(const YAML::Node &group, const char *axes, Vector &values)
    {
        for (int i = 0; group && axes[i] != '\0'; ++i)
        {
            if (const auto value = group[std::string(1, axes[i])])
            {
                values[i] = value.template as<float>();
            }
        }
    }
}

glm::quat SceneTransform::FromDegrees(const glm::vec3 &degrees)
{
    return glm::quat(glm::radians(degrees));
}

glm::vec3 SceneTransform::ToDegrees(const glm::quat &rotation)
{
    const glm::mat3 turn = glm::mat3_cast(glm::normalize(rotation));
    const float side = std::clamp(-turn[0][2], -1.0f, 1.0f);
    glm::vec3 angles(0.0f, std::asin(side), 0.0f);
    if (std::abs(side) > 0.999999f)
    {
        // Straight up or down, X and Z turn around the same line, so X does it all.
        angles.x = std::atan2(side * turn[1][0], turn[1][1]);
        return glm::degrees(angles);
    }
    angles.x = std::atan2(turn[1][2], turn[2][2]);
    angles.z = std::atan2(turn[0][1], turn[0][0]);
    const auto halfTurn = [](float angle) { return angle > 0.0f ? angle - glm::pi<float>() : angle + glm::pi<float>(); };
    const glm::vec3 other(halfTurn(angles.x), halfTurn(angles.y) * -1.0f, halfTurn(angles.z));
    const auto cost = [](const glm::vec3 &each) { return std::abs(each.x) + std::abs(each.z); };
    return glm::degrees(cost(other) < cost(angles) ? other : angles);
}

void SceneTransform::Read(const YAML::Node &authored, Transform &transform)
{
    if (!authored)
    {
        return;
    }
    ReadGroup(authored["pos"], "xyz", transform.Pos);
    ReadGroup(authored["scale"], "xyz", transform.Scale);
    ReadGroup(authored["color"], "rgba", transform.Color);
    if (const auto rotation = authored["rotation"])
    {
        glm::vec3 degrees(0.0f);
        ReadGroup(rotation, "xyz", degrees);
        transform.Rotation = FromDegrees(degrees);
    }
}

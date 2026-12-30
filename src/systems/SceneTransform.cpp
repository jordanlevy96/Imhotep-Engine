/** @file SceneTransform.cpp Reads a scene object's position, rotation, scale and color. */
#include "systems/SceneTransform.h"

#include <yaml-cpp/yaml.h>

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

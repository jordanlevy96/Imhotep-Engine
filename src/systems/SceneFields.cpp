/** @file SceneFields.cpp Checks and reads single fields of a scene file. */

#include "systems/SceneFields.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>

void SceneFields::RequireMapOf(const YAML::Node &node, const std::string &name, std::initializer_list<const char *> fields)
{
    if (!node.IsMap())
    {
        throw YAML::Exception(node.Mark(), "'" + name + "' must be a map");
    }
    for (const auto &entry : node)
    {
        const auto key = entry.first.as<std::string>();
        if (std::find(fields.begin(), fields.end(), key) == fields.end())
        {
            std::string known;
            for (const char *field : fields)
            {
                known += (known.empty() ? "" : ", ") + std::string(field);
            }
            throw YAML::Exception(entry.first.Mark(), "'" + name + "' has no field '" + key + "', only " + known);
        }
    }
}

void SceneFields::Read(const YAML::Node &node, const std::string &name, float &value, float min, float max)
{
    if (!node)
    {
        return;
    }
    const float number = node.IsScalar() ? node.as<float>(NAN) : NAN;
    if (!std::isfinite(number) || number < min || number > max)
    {
        const char *range = max == 1.0f ? " from 0 to 1" : min == 0.0f ? ", 0 or more" : min > 0.0f ? " above 0" : "";
        throw YAML::Exception(node.Mark(), "'" + name + "' must be a number" + range);
    }
    value = number;
}

void SceneFields::Read(const YAML::Node &node, const std::string &name, int &value, int min, int max)
{
    if (!node)
    {
        return;
    }
    int number = 0;
    if (!node.IsScalar() || !YAML::convert<int>::decode(node, number) || number < min || number > max)
    {
        throw YAML::Exception(node.Mark(), "'" + name + "' must be a whole number from " + std::to_string(min) + " to " +
                                               std::to_string(max));
    }
    value = number;
}

void SceneFields::Read(const YAML::Node &node, const std::string &name, bool &value)
{
    if (node && !(node.IsScalar() && YAML::convert<bool>::decode(node, value)))
    {
        throw YAML::Exception(node.Mark(), "'" + name + "' must be true or false");
    }
}

void SceneFields::ReadVector(const YAML::Node &node, const std::string &name, glm::vec3 &value)
{
    if (!node)
    {
        return;
    }
    RequireMapOf(node, name, {"x", "y", "z"});
    Read(node["x"], name + ".x", value.x);
    Read(node["y"], name + ".y", value.y);
    Read(node["z"], name + ".z", value.z);
}

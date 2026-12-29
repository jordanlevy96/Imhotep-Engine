/** @file SceneEnvironment.cpp Reads the environment block and the effects of a scene file. No OpenGL, so tools can use it too. */

#include "systems/SceneEnvironment.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <string>

namespace
{
    /// A typing mistake must not silently leave a scene with the default light.
    void RequireMapOf(const YAML::Node &node, const std::string &name, std::initializer_list<const char *> fields)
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

    void Read(const YAML::Node &node, const std::string &name, float &value, float min,
              float max = INFINITY)
    {
        if (!node)
        {
            return;
        }
        const float number = node.IsScalar() ? node.as<float>(NAN) : NAN;
        if (!std::isfinite(number) || number < min || number > max)
        {
            const char *range = max == 1.0f ? " from 0 to 1" : min == 0.0f ? ", 0 or more" : "";
            throw YAML::Exception(node.Mark(), "'" + name + "' must be a number" + range);
        }
        value = number;
    }

    void ReadColor(const YAML::Node &node, const std::string &name, glm::vec3 &color)
    {
        if (!node)
        {
            return;
        }
        RequireMapOf(node, name, {"r", "g", "b"});
        Read(node["r"], name + ".r", color.r, 0.0f);
        Read(node["g"], name + ".g", color.g, 0.0f);
        Read(node["b"], name + ".b", color.b, 0.0f);
    }
}

SceneEnvironment SceneEnvironment::FromScene(const YAML::Node &scene)
{
    SceneEnvironment environment;
    const YAML::Node node = scene["environment"];
    if (!node)
    {
        environment.effects = SceneEffect::ListFromScene(scene);
        return environment;
    }
    RequireMapOf(node, "environment", {"sun", "ambient", "exposure", "glow"});
    Read(node["exposure"], "exposure", environment.exposure, 0.0f);

    if (const YAML::Node sun = node["sun"])
    {
        RequireMapOf(sun, "sun", {"direction", "color", "intensity", "shadows", "followSky", "raise"});
        environment.sunIntensity = 1.0f; // A sun with only a direction should shine.
        Read(sun["intensity"], "sun.intensity", environment.sunIntensity, 0.0f);
        Read(sun["shadows"], "sun.shadows", environment.sunShadows, 0.0f, 1.0f);
        ReadColor(sun["color"], "sun.color", environment.sunColor);
        Read(sun["raise"], "sun.raise", environment.sunRaise, -INFINITY);
        if (const YAML::Node follow = sun["followSky"];
            follow && !(follow.IsScalar() && YAML::convert<bool>::decode(follow, environment.sunFollowsSky)))
        {
            throw YAML::Exception(follow.Mark(), "'sun.followSky' must be true or false");
        }
        if (const YAML::Node direction = sun["direction"])
        {
            const float any = -INFINITY;
            glm::vec3 value(0.0f);
            RequireMapOf(direction, "sun.direction", {"x", "y", "z"});
            Read(direction["x"], "sun.direction.x", value.x, any);
            Read(direction["y"], "sun.direction.y", value.y, any);
            Read(direction["z"], "sun.direction.z", value.z, any);
            if (glm::length(value) < 1e-6f)
            {
                throw YAML::Exception(direction.Mark(), "'sun.direction' must not be zero");
            }
            environment.sunDirection = glm::normalize(value);
        }
    }

    if (const YAML::Node ambient = node["ambient"])
    {
        RequireMapOf(ambient, "ambient", {"sky", "ground"});
        ReadColor(ambient["sky"], "ambient.sky", environment.ambientSky);
        ReadColor(ambient["ground"], "ambient.ground", environment.ambientGround);
    }

    if (const YAML::Node glow = node["glow"])
    {
        RequireMapOf(glow, "glow", {"strength", "threshold", "size"});
        float ignored = 0.0f; // SceneEffect::ListFromScene() has the values. Here they are only checked.
        Read(glow["strength"], "glow.strength", ignored, 0.0f);
        Read(glow["threshold"], "glow.threshold", ignored, 0.0f, 1.0f);
        Read(glow["size"], "glow.size", ignored, 0.0f, 1.0f);
    }
    environment.effects = SceneEffect::ListFromScene(scene);
    return environment;
}

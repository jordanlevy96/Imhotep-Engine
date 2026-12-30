/** @file SceneEnvironment.cpp Reads the environment block and the effects of a scene file. No OpenGL, so tools can use it too. */

#include "systems/SceneEnvironment.h"
#include "systems/SceneFields.h"

#include <yaml-cpp/yaml.h>

#include <string>

namespace
{
    using SceneFields::Read;
    using SceneFields::RequireMapOf;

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
        Read(sun["raise"], "sun.raise", environment.sunRaise);
        Read(sun["followSky"], "sun.followSky", environment.sunFollowsSky);
        if (const YAML::Node direction = sun["direction"])
        {
            glm::vec3 value(0.0f);
            SceneFields::ReadVector(direction, "sun.direction", value);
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

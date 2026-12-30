/** @file SceneCamera.cpp Reads the camera block of a scene file. */

#include "systems/SceneCamera.h"
#include "systems/SceneFields.h"

#include <yaml-cpp/yaml.h>

std::optional<SceneCamera> SceneCamera::FromScene(const YAML::Node &scene)
{
    const YAML::Node node = scene["camera"];
    if (!node)
    {
        return std::nullopt;
    }
    SceneFields::RequireMapOf(node, "camera", {"position", "yaw", "pitch", "viewHeight", "fov"});
    SceneCamera camera;
    SceneFields::ReadVector(node["position"], "camera.position", camera.position);
    SceneFields::Read(node["yaw"], "camera.yaw", camera.yaw);
    SceneFields::Read(node["pitch"], "camera.pitch", camera.pitch);
    SceneFields::Read(node["viewHeight"], "camera.viewHeight", camera.viewHeight, 0.0f);
    SceneFields::Read(node["fov"], "camera.fov", camera.fov);
    if (camera.fov < 1.0f || camera.fov > 170.0f)
    {
        throw YAML::Exception(node["fov"].Mark(), "'camera.fov' must be a number from 1 to 170");
    }
    return camera;
}

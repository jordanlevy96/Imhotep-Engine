/** @file SceneCameraTests.cpp Reading a scene file's camera block. */

#include "support/GlmToString.h"
#include "systems/SceneCamera.h"

#include <doctest/doctest.h>
#include <yaml-cpp/yaml.h>

#include <string>

namespace
{
    std::string ErrorIn(const std::string &yaml)
    {
        try
        {
            SceneCamera::FromScene(YAML::Load(yaml));
        }
        catch (const YAML::Exception &error)
        {
            return std::to_string(error.mark.line + 1) + ": " + error.msg;
        }
        return "";
    }
}

TEST_CASE("A scene without a camera block leaves the camera to its scripts")
{
    CHECK_FALSE(SceneCamera::FromScene(YAML::Load("scene: { objects: [] }")).has_value());
}

TEST_CASE("A camera's fields replace the defaults one by one")
{
    const SceneCamera defaults;
    const auto camera = SceneCamera::FromScene(YAML::Load("camera: { position: { y: 12 }, pitch: -55, viewHeight: 10 }"));
    REQUIRE(camera.has_value());
    CHECK(camera->position == glm::vec3(defaults.position.x, 12.0f, defaults.position.z));
    CHECK(camera->yaw == defaults.yaw);
    CHECK(camera->pitch == -55.0f);
    CHECK(camera->viewHeight == 10.0f);
    CHECK(SceneCamera::FromScene(YAML::Load("camera: {}"))->viewHeight == 0.0f);
}

TEST_CASE("A mistake in the camera block is named with its line")
{
    CHECK(ErrorIn("camera:\n  hight: 3").find("2: 'camera' has no field 'hight', only position") == 0);
    CHECK(ErrorIn("camera:\n  yaw: 90\n  viewHeight: -1") == "3: 'camera.viewHeight' must be a number, 0 or more");
    CHECK(ErrorIn("camera:\n  position: 3") == "2: 'camera.position' must be a map");
    CHECK(ErrorIn("camera:\n  fov: 200") == "2: 'camera.fov' must be a number from 1 to 170");
}

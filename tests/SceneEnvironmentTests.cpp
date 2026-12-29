/** @file SceneEnvironmentTests.cpp Reading a scene file's environment block. */

#include "support/GlmToString.h"
#include "systems/SceneEnvironment.h"

#include <doctest/doctest.h>
#include <yaml-cpp/yaml.h>

#include <string>

TEST_CASE("A scene without an environment block has no sun")
{
    const SceneEnvironment environment = SceneEnvironment::FromScene(YAML::Load("scene: { objects: [] }"));
    CHECK(environment.sunIntensity == 0.0f);
    CHECK(environment.exposure == 1.0f);
    CHECK_MESSAGE(!environment.glow.IsOn(), "scenes from before glow must look the same");
}

TEST_CASE("A glow block turns glow on")
{
    const GlowSettings defaults;
    const GlowSettings named = SceneEnvironment::FromScene(YAML::Load("environment: { glow: {} }")).glow;
    CHECK_MESSAGE(named.strength == 1.0f, "a glow without a strength must show");
    CHECK(named.threshold == defaults.threshold);
    CHECK(named.size == defaults.size);

    const GlowSettings glow = SceneEnvironment::FromScene(
        YAML::Load("environment: { glow: { strength: 2.5, threshold: 0.7, size: 0.2 } }")).glow;
    CHECK(glow.strength == 2.5f);
    CHECK(glow.threshold == 0.7f);
    CHECK(glow.size == 0.2f);
    CHECK(!SceneEnvironment::FromScene(YAML::Load("environment: { glow: { strength: 0 } }")).glow.IsOn());
}

TEST_CASE("Fields replace the defaults one by one")
{
    const SceneEnvironment defaults;
    const SceneEnvironment environment = SceneEnvironment::FromScene(YAML::Load(
        "environment:\n"
        "  sun: { direction: { x: 0, y: -4, z: -3 }, color: { g: 0.5 } }\n"
        "  ambient: { ground: { r: 0.1, g: 0.2, b: 0.3 } }\n"
        "  exposure: 0.75\n"));

    CHECK(glm::distance(environment.sunDirection, glm::vec3(0.0f, -0.8f, -0.6f)) < 1e-6f);
    CHECK(environment.sunColor == glm::vec3(1.0f, 0.5f, 1.0f));
    CHECK_MESSAGE(environment.sunIntensity == 1.0f, "a sun without an intensity must shine");
    CHECK(environment.ambientGround == glm::vec3(0.1f, 0.2f, 0.3f));
    CHECK(environment.ambientSky == defaults.ambientSky);
    CHECK(environment.exposure == 0.75f);
    CHECK_MESSAGE(environment.sunShadows == 1.0f, "a sun casts shadows unless the scene says otherwise");
}

TEST_CASE("Shadows can be lighter or off")
{
    CHECK(SceneEnvironment::FromScene(YAML::Load("environment: { sun: { shadows: 0.25 } }")).sunShadows == 0.25f);
    CHECK(SceneEnvironment::FromScene(YAML::Load("environment: { sun: { shadows: 0 } }")).sunShadows == 0.0f);
}

TEST_CASE("Mistakes are reported with their line")
{
    struct Mistake
    {
        std::string yaml;
        int line;
        std::string message;
    };
    for (const Mistake &mistake : {
             Mistake{"environment:\n  sunn: {}\n", 2, "'environment' has no field 'sunn'"},
             Mistake{"environment:\n  sun:\n    colour: {}\n", 3, "'sun' has no field 'colour'"},
             Mistake{"environment: bright\n", 1, "'environment' must be a map"},
             Mistake{"environment:\n  exposure: high\n", 2, "'exposure' must be a number"},
             Mistake{"environment:\n  sun: { intensity: -1 }\n", 2, "'sun.intensity' must be a number, 0 or more"},
             Mistake{"environment:\n  sun:\n    shadows: 2\n", 3, "'sun.shadows' must be a number from 0 to 1"},
             Mistake{"environment:\n  sun:\n    direction: { x: 0, y: 0 }\n", 3, "'sun.direction' must not be zero"},
             Mistake{"environment:\n  glow:\n    radius: 3\n", 3, "'glow' has no field 'radius', only strength, threshold, size"},
             Mistake{"environment:\n  glow: { threshold: 90 }\n", 2, "'glow.threshold' must be a number from 0 to 1"},
         })
    {
        CAPTURE(mistake.yaml);
        try
        {
            SceneEnvironment::FromScene(YAML::Load(mistake.yaml));
            FAIL_CHECK("mistake accepted");
        }
        catch (const YAML::Exception &error)
        {
            CHECK(error.mark.line + 1 == mistake.line);
            CHECK_MESSAGE(error.msg.find(mistake.message) == 0, error.msg);
        }
    }
}

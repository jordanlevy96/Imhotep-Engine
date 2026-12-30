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
    CHECK_MESSAGE(environment.effects.empty(), "scenes from before effects must look the same");
}

TEST_CASE("A glow block, from before the effects list, is a bloom at the start of it")
{
    const auto named = SceneEnvironment::FromScene(YAML::Load("environment: { glow: {} }")).effects;
    REQUIRE(named.size() == 1);
    CHECK(named[0].name == "Bloom");
    CHECK(named[0].enabled);
    CHECK(named[0].settings.empty());

    const auto effects = SceneEnvironment::FromScene(
        YAML::Load("environment: { glow: { strength: 2.5, size: 0.2 } }\neffects: [{ effect: Lens }]")).effects;
    REQUIRE(effects.size() == 2);
    CHECK(effects[0].settings == std::map<std::string, float>{{"strength", 2.5f}, {"size", 0.2f}});
    CHECK(effects[1].name == "Lens");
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

TEST_CASE("The sun can follow the sky's")
{
    CHECK_FALSE(SceneEnvironment::FromScene(YAML::Load("environment: { sun: {} }")).sunFollowsSky);
    const auto light = SceneEnvironment::FromScene(YAML::Load("environment: { sun: { followSky: true, raise: -5 } }"));
    CHECK(light.sunFollowsSky);
    CHECK(light.sunRaise == -5.0f);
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
             Mistake{"environment:\n  sun:\n    followSky: maybe\n", 3, "'sun.followSky' must be true or false"},
             Mistake{"environment:\n  sun:\n    raise: high\n", 3, "'sun.raise' must be a number"},
             Mistake{"environment:\n  glow:\n    radius: 3\n", 3, "'glow' has no field 'radius', only strength, threshold, size"},
             Mistake{"environment:\n  glow: { threshold: 90 }\n", 2, "'glow.threshold' must be a number from 0 to 1"},
             Mistake{"effects: { effect: Bloom }\n", 1, "'effects' must be a list"},
             Mistake{"effects:\n  - Bloom\n", 2, "every entry of 'effects' needs an 'effect'"},
             Mistake{"effects:\n  - effect: Lens\n    enabled: maybe\n", 3, "'enabled' must be true or false"},
             Mistake{"effects:\n  - effect: Noise\n    strength: loud\n", 3, "'Noise.strength' must be a number"},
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

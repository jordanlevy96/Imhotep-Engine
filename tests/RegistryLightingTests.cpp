/** @file RegistryLightingTests.cpp Named light lookup for Registry::AttachLighting, and the normals lighting uses. */

#include "controllers/Registry.h"
#include "support/GlmToString.h"
#include "support/LoggedTestMain.h"
#include "systems/SceneTransform.h"
#include "util/TransformUtils.h"

#include <filesystem>

namespace
{
    glm::vec3 WorldNormal(const Transform &transform, const glm::vec3 &normal)
    {
        const glm::mat4 world = TransformUtils::calculateMatrix(transform);
        return glm::normalize(TransformUtils::calculateNormalMatrix(world) * normal);
    }

    bool Near(const glm::vec3 &a, const glm::vec3 &b)
    {
        return glm::distance(a, b) < 1e-5f;
    }
}

int main(int argc, char **argv)
{
    return RunLoggedTests(argc, argv,
                          (std::filesystem::temp_directory_path() / "imhotep-registry-lighting.log").string());
}

TEST_CASE("AttachLighting finds a live light by name")
{
    Registry &registry = Registry::GetInstance();

    EntityID sun = registry.RegisterEntity("sun");
    EntityID cube = registry.RegisterEntity("cube");

    REQUIRE_MESSAGE(Registry::AttachLighting(cube, "sun"), "named light must attach");
    REQUIRE_MESSAGE(registry.HasComponent<Lighting>(cube), "lit entity must have a Lighting component");
    CHECK_MESSAGE(registry.GetComponent<Lighting>(cube).LightID == sun, "Lighting must reference the named light");

    EntityID unlit = registry.RegisterEntity("unlit");
    CHECK_MESSAGE(!Registry::AttachLighting(unlit, "light"), "missing light name must not attach");
    CHECK_MESSAGE(!registry.HasComponent<Lighting>(unlit), "missing light must leave the entity unlit");

    registry.DestroyEntity(sun);
    EntityID other = registry.RegisterEntity("other");
    CHECK_MESSAGE(!Registry::AttachLighting(other, "sun"), "destroyed light must not be attached");
}

TEST_CASE("Normals turn with the object")
{
    Transform transform;
    transform.Pos = glm::vec3(3.0f, -2.0f, 7.0f);
    transform.Rotation = glm::angleAxis(glm::radians(90.0f), EulerAngles::Yaw);

    const glm::vec3 turned = WorldNormal(transform, glm::vec3(0.0f, 0.0f, 1.0f));
    CHECK_MESSAGE(Near(turned, glm::vec3(1.0f, 0.0f, 0.0f)), "front face must point right after a quarter turn: ", turned);
}

TEST_CASE("A scene's rotation turns around X, then Y, then Z")
{
    // Around X, forward (+Z) goes to -Y. Around Y, that stays. Around Z, it goes to +X.
    const glm::quat turn = SceneTransform::FromDegrees(glm::vec3(90.0f, 90.0f, 90.0f));
    const glm::vec3 forward = turn * glm::vec3(0.0f, 0.0f, 1.0f);
    CHECK_MESSAGE(Near(forward, glm::vec3(1.0f, 0.0f, 0.0f)), forward);
    const glm::quat steps = glm::angleAxis(glm::radians(-40.0f), EulerAngles::Pitch) *
                            glm::angleAxis(glm::radians(75.0f), EulerAngles::Yaw) *
                            glm::angleAxis(glm::radians(200.0f), EulerAngles::Roll);
    CHECK(std::abs(glm::dot(steps, SceneTransform::FromDegrees(glm::vec3(200.0f, 75.0f, -40.0f)))) ==
          doctest::Approx(1.0f));
}

TEST_CASE("Normals stay perpendicular to a face under uneven scale, mirroring and rotation")
{
    // A face through these two edges, as on a tetrahedron.
    const glm::vec3 edgeA(1.0f, -1.0f, 0.0f);
    const glm::vec3 edgeB(0.0f, -1.0f, 1.0f);
    const glm::vec3 normal = glm::normalize(glm::vec3(1.0f, 1.0f, 1.0f));

    for (const glm::vec3 &scale : {glm::vec3(1.0f), glm::vec3(4.0f, 0.5f, 1.0f), glm::vec3(-1.0f, 2.0f, 1.0f)})
    {
        CAPTURE(scale);
        Transform transform;
        transform.Scale = scale;
        transform.Rotation = glm::angleAxis(glm::radians(35.0f), glm::normalize(glm::vec3(0.25f, 1.0f, 0.0f)));
        const glm::mat3 world(TransformUtils::calculateMatrix(transform));
        const glm::vec3 worldNormal = WorldNormal(transform, normal);
        CHECK(std::abs(glm::dot(worldNormal, glm::normalize(world * edgeA))) < 1e-5f);
        CHECK(std::abs(glm::dot(worldNormal, glm::normalize(world * edgeB))) < 1e-5f);
        CHECK_MESSAGE(glm::dot(worldNormal, world * normal) > 0.0f, "normal must keep pointing out of the object");
    }
}

TEST_CASE("Normals of an object scaled to nothing are finite")
{
    const glm::mat3 matrix = TransformUtils::calculateNormalMatrix(glm::mat4(0.0f));
    CHECK(matrix == glm::mat3(0.0f));
}

TEST_CASE("The largest stretch of a world matrix")
{
    Transform turned;
    turned.Scale = glm::vec3(1.0f, 5.0f, 2.0f);
    turned.Rotation = glm::angleAxis(0.7f, glm::normalize(glm::vec3(1.0f, 2.0f, 3.0f)));
    CHECK(TransformUtils::calculateMaxStretch(TransformUtils::calculateMatrix(turned)) == doctest::Approx(5.0f));

    // A child turned 45 degrees in a parent four times as wide as it is high: no axis of the result shows the full 4.
    Transform parent;
    parent.Scale = glm::vec3(4.0f, 1.0f, 1.0f);
    Transform child;
    child.Rotation = glm::angleAxis(glm::radians(45.0f), glm::vec3(0.0f, 0.0f, 1.0f));
    const glm::mat4 slanted = TransformUtils::calculateMatrix(parent) * TransformUtils::calculateMatrix(child);
    CHECK(glm::length(glm::vec3(slanted[0])) < 3.0f);
    CHECK(TransformUtils::calculateMaxStretch(slanted) >= 3.999f);
    CHECK(TransformUtils::calculateMaxStretch(slanted) < 4.5f);
}

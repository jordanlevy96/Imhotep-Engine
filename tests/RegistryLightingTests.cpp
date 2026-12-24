/** @file RegistryLightingTests.cpp Named light lookup for Registry::AttachLighting. */

#include "controllers/Registry.h"
#include "support/LoggedTestMain.h"

#include <filesystem>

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

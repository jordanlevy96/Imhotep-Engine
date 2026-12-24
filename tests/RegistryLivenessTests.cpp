/** @file RegistryLivenessTests.cpp Entity lifetime, name reuse and shutdown in the Registry. */

#include "support/RegistryFixture.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <stdexcept>
#include <vector>

TEST_CASE_FIXTURE(RegistryFixture, "A destroyed entity is gone and its name can be reused")
{
    EntityID original = registry.RegisterEntity("reusable-name");
    CHECK_MESSAGE(registry.IsEntityAlive(original), "new entity must be live");
    CHECK_MESSAGE(registry.GetEntityByName("reusable-name") == original, "live entity must be discoverable");
    CHECK_MESSAGE(registry.GetEntityCount() == 1, "live count must include new entity");

    registry.DestroyEntity(original);
    CHECK_MESSAGE(!registry.IsEntityAlive(original), "destroyed entity must not be live");
    CHECK_MESSAGE(registry.GetEntityByName("reusable-name") == ENTITY_NULL,
                  "destroyed entity must not be found by name");
    CHECK_MESSAGE(registry.GetEntityCount() == 0, "destroyed entity must not be counted");

    const auto afterDestroy = registry.GetAllEntities();
    CHECK_MESSAGE(std::find(afterDestroy.begin(), afterDestroy.end(), original) == afterDestroy.end(),
                  "destroyed entity must not be enumerated");
    CHECK_MESSAGE(!registry.HasComponent<Transform>(original), "destroyed entity must report no components");
    CHECK_THROWS_AS_MESSAGE((void)registry.GetComponent<Transform>(original), std::out_of_range,
                            "component access on a destroyed entity must fail safely");

    // Repeated destruction must be harmless.
    registry.DestroyEntity(original);
    CHECK_MESSAGE(registry.GetEntityCount() == 0, "repeated destroy must not change live state");

    // Reusing a name must resolve the new live entity, never the stale slot.
    EntityID replacement = registry.RegisterEntity("reusable-name");
    CHECK_MESSAGE(replacement != original, "entity IDs remain monotonic");
    CHECK_MESSAGE(registry.GetEntityByName("reusable-name") == replacement,
                  "name reuse must resolve the live replacement");
    CHECK_MESSAGE(registry.GetAllEntities() == std::vector<EntityID>{replacement},
                  "enumeration must contain only the live replacement");

    Transform transform;
    CHECK_THROWS_AS_MESSAGE(registry.RegisterComponent<Transform>(original, transform), std::out_of_range,
                            "component registration on a destroyed entity must fail safely");

    registry.DestroyEntity(replacement);
}

TEST_CASE_FIXTURE(RegistryFixture, "Shutdown starts the next session from a clean slate")
{
    registry.DestroyEntity(registry.RegisterEntity("reusable-name"));
    EntityID parent = registry.RegisterEntity("parent");
    registry.RegisterEntity("child", parent);
    registry.Shutdown();
    CHECK_MESSAGE(registry.GetEntityCount() == 0, "shutdown destroys every entity");
    CHECK_MESSAGE(registry.entityNames.empty(), "shutdown clears the name table");
    CHECK_MESSAGE(registry.GetComponentSet<Transform>().Size() == 0, "shutdown removes every component");
    EntityID fresh = registry.RegisterEntity("fresh");
    CHECK_MESSAGE(fresh == 0, "entity IDs start from 0 after shutdown");
    CHECK_MESSAGE(registry.GetEntityByName("reusable-name") == ENTITY_NULL, "old names are gone after shutdown");
    CHECK_MESSAGE(registry.GetAllEntities() == std::vector<EntityID>{fresh}, "only the new entity is enumerated");
}

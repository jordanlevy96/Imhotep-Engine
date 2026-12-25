/**
 * @file RegistryIterationTests.cpp
 * @brief Registry::ForEach and deferred destroy: systems loop over packed
 *        component arrays while callbacks create and destroy entities.
 */

#include "controllers/Registry.h"
#include "controllers/ScriptManager.h"
#include "support/GlmToString.h"
#include "support/LoggedTestMain.h"
#include "support/RegistryFixture.h"
#include "systems/HierarchySystem.h"
#include "systems/ScriptSystem.h"
#include "systems/TweenSystem.h"
#include "util/SceneTraversal.h"

#include <algorithm>
#include <functional>
#include <vector>

namespace
{
    Tween MakeTween(std::function<void(unsigned int, glm::vec3)> func, float duration, bool active)
    {
        Tween tween(std::move(func), glm::vec3(0.0f), glm::vec3(1.0f), duration, TRANS_LINEAR);
        tween.isActive = active;
        return tween;
    }

    void Noop(unsigned int, glm::vec3) {}

    /// Tween callback small enough for std::function to keep inside the Tween itself.
    struct GrowTweens
    {
        bool *ranInsideArray;

        void operator()(unsigned int, glm::vec3) const
        {
            Registry &registry = Registry::GetInstance();
            const auto &tweens = registry.GetComponentSet<Tween>().Dense();
            const std::less<const void *> before;
            *ranInsideArray = !before(this, tweens.data()) && before(this, tweens.data() + tweens.size());
            for (int n = 0; n < 64; ++n)
            {
                Tween extra = MakeTween(Noop, 1.0f, false);
                registry.RegisterComponent(registry.RegisterEntity(), extra);
            }
        }
    };
}

int main(int argc, char **argv)
{
    const int result = RunLoggedTests(argc, argv, "registry_iteration_tests.log");
    ScriptManager::GetInstance().Shutdown();
    return result;
}

TEST_CASE_FIXTURE(RegistryFixture, "ForEach visits live entities in order")
{
    EntityID a = registry.RegisterEntity("order-a");
    EntityID b = registry.RegisterEntity("order-b");
    EntityID c = registry.RegisterEntity("order-c");
    for (EntityID id : {a, b, c})
    {
        Tween t = MakeTween(Noop, 1.0f, false);
        registry.RegisterComponent(id, t);
    }

    std::vector<EntityID> seen;
    registry.ForEach<Tween>([&](EntityID id, Tween &) { seen.push_back(id); });
    CHECK_MESSAGE(seen == std::vector<EntityID>({a, b, c}), "ForEach must visit every Tween in dense order");

    for (EntityID id : {a, b, c})
    {
        registry.DestroyEntity(id);
    }
    CHECK_MESSAGE(registry.GetComponentSet<Tween>().Size() == 0, "destroy outside a loop removes components at once");
}

TEST_CASE_FIXTURE(RegistryFixture, "Destroying inside a loop is deferred")
{
    EntityID a = registry.RegisterEntity("defer-a");
    EntityID b = registry.RegisterEntity("defer-b");
    EntityID c = registry.RegisterEntity("defer-c");
    for (EntityID id : {a, b, c})
    {
        Tween t = MakeTween(Noop, 1.0f, false);
        registry.RegisterComponent(id, t);
    }

    std::vector<EntityID> seen;
    registry.ForEach<Tween>([&](EntityID id, Tween &)
    {
        seen.push_back(id);
        if (id == a)
        {
            registry.DestroyEntity(b);
            CHECK_MESSAGE(!registry.IsEntityAlive(b), "destroyed entity is dead immediately");
            CHECK_MESSAGE(!registry.HasComponent<Tween>(b), "destroyed entity reports no components immediately");
            CHECK_MESSAGE(registry.GetEntityByName("defer-b") == ENTITY_NULL, "destroyed entity is not found by name");
            CHECK_MESSAGE(registry.GetComponentSet<Tween>().Size() == 3, "storage is unchanged until the loop ends");
            CHECK_MESSAGE(registry.GetPendingDestroyCount() == 1, "removal is queued");
        }
    });

    CHECK_MESSAGE(seen == std::vector<EntityID>({a, c}),
                  "entity destroyed mid-loop is skipped; others keep their order");
    CHECK_MESSAGE(registry.GetPendingDestroyCount() == 0, "queue is flushed when the loop ends");
    CHECK_MESSAGE(registry.GetComponentSet<Tween>().Size() == 2, "deferred removal ran after the loop");
    CHECK_MESSAGE(!registry.GetComponentSet<Transform>().HasComponent(b),
                  "all components of the destroyed entity are gone");

    registry.DestroyEntity(a);
    registry.DestroyEntity(c);
}

TEST_CASE_FIXTURE(RegistryFixture, "A component added inside a loop waits for the next pass")
{
    EntityID a = registry.RegisterEntity("grow-a");
    Tween t = MakeTween(Noop, 1.0f, false);
    registry.RegisterComponent(a, t);

    EntityID added = ENTITY_NULL;
    size_t visits = 0;
    registry.ForEach<Tween>([&](EntityID, Tween &)
    {
        ++visits;
        if (added == ENTITY_NULL)
        {
            added = registry.RegisterEntity("grow-b");
            Tween extra = MakeTween(Noop, 1.0f, false);
            registry.RegisterComponent(added, extra);
        }
    });
    CHECK_MESSAGE(visits == 1, "components added during a loop are not visited in that loop");

    visits = 0;
    registry.ForEach<Tween>([&](EntityID, Tween &) { ++visits; });
    CHECK_MESSAGE(visits == 2, "components added during a loop are visited on the next one");

    registry.DestroyEntity(a);
    registry.DestroyEntity(added);
}

TEST_CASE_FIXTURE(RegistryFixture, "Nested loops flush once")
{
    EntityID a = registry.RegisterEntity("nest-a");
    EntityID b = registry.RegisterEntity("nest-b");

    registry.ForEach<Transform>([&](EntityID outer, Transform &)
    {
        if (outer != a)
        {
            return;
        }
        registry.ForEach<WorldTransform>([&](EntityID inner, WorldTransform &)
        {
            if (inner == b)
            {
                registry.DestroyEntity(b);
            }
        });
        CHECK_MESSAGE(registry.GetPendingDestroyCount() == 1, "inner loop must not flush while the outer loop runs");
    });
    CHECK_MESSAGE(registry.GetPendingDestroyCount() == 0, "outer loop flushes");
    CHECK_MESSAGE(!registry.GetComponentSet<Transform>().HasComponent(b), "removal ran after the outer loop");

    registry.DestroyEntity(a);
}

TEST_CASE_FIXTURE(RegistryFixture, "Destroying a parent inside a loop skips its children")
{
    EntityID root = registry.RegisterEntity("tree-root");
    EntityID parent = registry.RegisterEntity("tree-parent");
    EntityID child = registry.RegisterEntity("tree-child");
    AddChild(root, parent);
    AddChild(parent, child);

    std::vector<EntityID> seen;
    registry.ForEach<HierarchyComponent>([&](EntityID id, HierarchyComponent &)
    {
        seen.push_back(id);
        if (id == root)
        {
            registry.DestroyEntity(parent);
        }
    });
    CHECK_MESSAGE(seen == std::vector<EntityID>({root}), "destroyed parent and its children are skipped");
    CHECK_MESSAGE(!registry.IsEntityAlive(child), "children are destroyed with their parent");
    CHECK_MESSAGE(registry.GetComponent<HierarchyComponent>(root).Children.empty(), "destroyed parent is unlinked");

    HierarchySystem::Update(); // must not touch the removed subtree
    registry.DestroyEntity(root);
}

TEST_CASE_FIXTURE(RegistryFixture, "Child world matrices include the parent")
{
    EntityID root = registry.RegisterEntity("world-root");
    EntityID child = registry.RegisterEntity("world-child");
    AddChild(root, child);
    registry.GetComponent<Transform>(root).Pos = glm::vec3(1.0f, 2.0f, 3.0f);
    registry.GetComponent<Transform>(child).Pos = glm::vec3(10.0f, 0.0f, 0.0f);

    HierarchySystem::Update();

    const glm::vec3 childWorld = glm::vec3(registry.GetComponent<WorldTransform>(child).matrix[3]);
    CHECK_MESSAGE(childWorld == glm::vec3(11.0f, 2.0f, 3.0f), "child world position composes with its parent");

    registry.DestroyEntity(root);
}

TEST_CASE_FIXTURE(RegistryFixture, "Tween callbacks can change the Registry")
{
    // A finishing tween whose callback destroys its own entity.
    EntityID selfDestruct = registry.RegisterEntity("tween-self-destruct");
    Tween t1 = MakeTween([this](unsigned int id, glm::vec3) { registry.DestroyEntity(id); }, 0.5f, true);
    registry.RegisterComponent(selfDestruct, t1);

    // A finishing tween whose callback adds many tweens, growing the array.
    EntityID spawner = registry.RegisterEntity("tween-spawner");
    std::vector<EntityID> spawned;
    Tween t2 = MakeTween([this, &spawned](unsigned int, glm::vec3)
    {
        for (int n = 0; n < 64; ++n)
        {
            EntityID id = registry.RegisterEntity();
            Tween extra = MakeTween(Noop, 1.0f, false);
            registry.RegisterComponent(id, extra);
            spawned.push_back(id);
        }
    }, 0.5f, true);
    registry.RegisterComponent(spawner, t2);

    TweenSystem::Update(1.0f);

    CHECK_MESSAGE(!registry.IsEntityAlive(selfDestruct), "callback destroy takes effect");
    CHECK_MESSAGE(!registry.GetComponentSet<Tween>().HasComponent(selfDestruct),
                  "self-destroyed tween is removed after the pass");
    CHECK_MESSAGE(!registry.GetComponent<Tween>(spawner).isActive,
                  "finished tween is deactivated after the array grew");
    CHECK_MESSAGE(spawned.size() == 64, "callback ran once");

    registry.DestroyEntity(spawner);
    for (EntityID id : spawned)
    {
        registry.DestroyEntity(id);
    }
}

TEST_CASE_FIXTURE(RegistryFixture, "A tween callback does not run from the array it can move")
{
    // Adding tweens moves the array, so a callback running from inside it loses its captures.
    // macOS crashed; Linux read freed memory and passed.
    bool ranInsideArray = true;
    Tween tween = MakeTween(GrowTweens{&ranInsideArray}, 2.0f, true);
    SUBCASE("halfway") {}
    SUBCASE("halfway, sine") { tween.Type = TRANS_SINE; }
    SUBCASE("finishing") { tween.elapsed = 1.5f; }
    registry.RegisterComponent(registry.RegisterEntity("tween-grower"), tween);

    TweenSystem::Update(1.0f);

    CHECK(!ranInsideArray);
    CHECK(registry.GetComponentSet<Tween>().Size() == 65);
}

TEST_CASE_FIXTURE(RegistryFixture, "A tween callback keeps its own state between updates")
{
    std::vector<int> counts;
    Tween tween = MakeTween([&counts, count = 0](unsigned int, glm::vec3) mutable { counts.push_back(++count); },
                            10.0f, true);
    registry.RegisterComponent(registry.RegisterEntity("tween-counter"), tween);
    TweenSystem::Update(1.0f);
    TweenSystem::Update(1.0f);
    CHECK(counts == std::vector<int>({1, 2}));

    // A copied tween starts from its own copy of that state.
    registry.RegisterComponent(registry.RegisterEntity("tween-counter-copy"), tween);
    TweenSystem::Update(1.0f);
    CHECK(counts == std::vector<int>({1, 2, 3, 1}));
}

TEST_CASE_FIXTURE(RegistryFixture, "A tween callback can replace its own tween")
{
    std::vector<int> calls;
    Tween next = MakeTween([&calls](unsigned int, glm::vec3) { calls.push_back(2); }, 10.0f, true);
    Tween first = MakeTween([this, &calls, next](unsigned int id, glm::vec3) mutable
    {
        registry.RegisterComponent(id, next);
        calls.push_back(1);
    }, 10.0f, true);
    registry.RegisterComponent(registry.RegisterEntity("tween-replacer"), first);

    TweenSystem::Update(1.0f);
    TweenSystem::Update(1.0f);

    CHECK(calls == std::vector<int>({1, 2}));
}

TEST_CASE_FIXTURE(RegistryFixture, "A script can destroy a later script entity")
{
    sol::state &lua = ScriptManager::GetInstance().GetLuaState();
    lua.open_libraries(sol::lib::base);
    lua.set_function("DestroyEntity", [](EntityID id) { Registry::GetInstance().DestroyEntity(id); });
    lua.script(R"(
        Killer = { target = -1, ticks = 0 }
        function Killer:ready() end
        function Killer:process(delta)
            self.ticks = self.ticks + 1
            DestroyEntity(self.target)
        end
        Victim = { ticks = 0 }
        function Victim:ready() end
        function Victim:process(delta) self.ticks = self.ticks + 1 end
    )");

    EntityID killer = registry.RegisterEntity("script-killer");
    EntityID victim = registry.RegisterEntity("script-victim");
    lua["Killer"]["target"] = victim;
    ScriptComponent killerScript("Killer", lua["Killer"].get<sol::table>());
    registry.RegisterComponent(killer, killerScript);
    ScriptComponent victimScript("Victim", lua["Victim"].get<sol::table>());
    registry.RegisterComponent(victim, victimScript);

    ScriptSystem::Update(1.0f / 60.0f);

    CHECK_MESSAGE(lua["Killer"]["ticks"].get<int>() == 1, "killer script ran");
    CHECK_MESSAGE(lua["Victim"]["ticks"].get<int>() == 0, "script destroyed earlier in the pass does not run");
    CHECK_MESSAGE(!registry.IsEntityAlive(victim), "victim is destroyed");
    CHECK_MESSAGE(!registry.GetComponentSet<ScriptComponent>().HasComponent(victim),
                  "victim's script is removed after the pass");

    ScriptSystem::Update(1.0f / 60.0f);
    CHECK_MESSAGE(lua["Killer"]["ticks"].get<int>() == 2, "remaining scripts keep running");

    registry.DestroyEntity(killer);
}

TEST_CASE_FIXTURE(RegistryFixture, "A script that fails every tick leaves other scripts working")
{
    sol::state &lua = ScriptManager::GetInstance().GetLuaState();
    lua.script(R"(
        Failing = {}
        function Failing:process(delta) local missing = nil; return missing.field end
        Healthy = { ticks = 0 }
        function Healthy:process(delta) self.ticks = self.ticks + 1 end
        NoProcess = {}
    )");
    for (const char *name : {"Failing", "Healthy", "NoProcess"})
    {
        ScriptComponent script(name, lua[name].get<sol::table>());
        registry.RegisterComponent(registry.RegisterEntity(name), script);
    }

    const int stackBefore = lua_gettop(lua.lua_state());
    constexpr int ticks = 1000; // Unprotected calls overflowed about every 200 errors.
    for (int i = 0; i < ticks; ++i)
    {
        ScriptSystem::Update(1.0f / 60.0f);
    }
    CHECK(lua["Healthy"]["ticks"].get<int>() == ticks);
    CHECK(lua_gettop(lua.lua_state()) == stackBefore);
}

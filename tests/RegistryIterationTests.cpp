/**
 * @file RegistryIterationTests.cpp
 * @brief Registry::ForEach and deferred destroy: systems loop over packed
 *        component arrays while callbacks create and destroy entities.
 */

#include "controllers/Registry.h"
#include "controllers/ScriptManager.h"
#include "systems/HierarchySystem.h"
#include "systems/ScriptSystem.h"
#include "systems/TweenSystem.h"
#include "util/Logger.h"
#include "util/SceneTraversal.h"

#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
    void Require(bool condition, const std::string &message)
    {
        if (!condition)
        {
            throw std::runtime_error(message);
        }
    }

    Tween MakeTween(std::function<void(unsigned int, glm::vec3)> func, float duration, bool active)
    {
        Tween tween(std::move(func), glm::vec3(0.0f), glm::vec3(1.0f), duration, TRANS_LINEAR);
        tween.isActive = active;
        return tween;
    }

    void Noop(unsigned int, glm::vec3) {}

    void TestForEachVisitsLiveEntitiesInOrder(Registry &registry)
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
        Require(seen == std::vector<EntityID>({a, b, c}), "ForEach must visit every Tween in dense order");

        for (EntityID id : {a, b, c})
        {
            registry.DestroyEntity(id);
        }
        Require(registry.GetComponentSet<Tween>().Size() == 0, "destroy outside a loop removes components at once");
    }

    void TestDestroyInsideLoopIsDeferred(Registry &registry)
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
                Require(!registry.IsEntityAlive(b), "destroyed entity is dead immediately");
                Require(!registry.HasComponent<Tween>(b), "destroyed entity reports no components immediately");
                Require(registry.GetEntityByName("defer-b") == ENTITY_NULL, "destroyed entity is not found by name");
                Require(registry.GetComponentSet<Tween>().Size() == 3, "storage is unchanged until the loop ends");
                Require(registry.GetPendingDestroyCount() == 1, "removal is queued");
            }
        });

        Require(seen == std::vector<EntityID>({a, c}), "entity destroyed mid-loop is skipped; others keep their order");
        Require(registry.GetPendingDestroyCount() == 0, "queue is flushed when the loop ends");
        Require(registry.GetComponentSet<Tween>().Size() == 2, "deferred removal ran after the loop");
        Require(!registry.GetComponentSet<Transform>().HasComponent(b), "all components of the destroyed entity are gone");

        registry.DestroyEntity(a);
        registry.DestroyEntity(c);
    }

    void TestAddInsideLoopWaitsForNextPass(Registry &registry)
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
        Require(visits == 1, "components added during a loop are not visited in that loop");

        visits = 0;
        registry.ForEach<Tween>([&](EntityID, Tween &) { ++visits; });
        Require(visits == 2, "components added during a loop are visited on the next one");

        registry.DestroyEntity(a);
        registry.DestroyEntity(added);
    }

    void TestNestedLoopsFlushOnce(Registry &registry)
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
            Require(registry.GetPendingDestroyCount() == 1, "inner loop must not flush while the outer loop runs");
        });
        Require(registry.GetPendingDestroyCount() == 0, "outer loop flushes");
        Require(!registry.GetComponentSet<Transform>().HasComponent(b), "removal ran after the outer loop");

        registry.DestroyEntity(a);
    }

    void TestDestroyParentInsideLoop(Registry &registry)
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
        Require(seen == std::vector<EntityID>({root}), "destroyed parent and its children are skipped");
        Require(!registry.IsEntityAlive(child), "children are destroyed with their parent");
        Require(registry.GetComponent<HierarchyComponent>(root).Children.empty(), "destroyed parent is unlinked");

        HierarchySystem::Update(); // must not touch the removed subtree
        registry.DestroyEntity(root);
    }

    void TestHierarchyWorldMatrices(Registry &registry)
    {
        EntityID root = registry.RegisterEntity("world-root");
        EntityID child = registry.RegisterEntity("world-child");
        AddChild(root, child);
        registry.GetComponent<Transform>(root).Pos = glm::vec3(1.0f, 2.0f, 3.0f);
        registry.GetComponent<Transform>(child).Pos = glm::vec3(10.0f, 0.0f, 0.0f);

        HierarchySystem::Update();

        const glm::vec3 childWorld = glm::vec3(registry.GetComponent<WorldTransform>(child).matrix[3]);
        Require(childWorld == glm::vec3(11.0f, 2.0f, 3.0f), "child world position composes with its parent");

        registry.DestroyEntity(root);
    }

    void TestTweenCallbacksThatChangeTheRegistry(Registry &registry)
    {
        // A finishing tween whose callback destroys its own entity.
        EntityID selfDestruct = registry.RegisterEntity("tween-self-destruct");
        Tween t1 = MakeTween([&registry](unsigned int id, glm::vec3) { registry.DestroyEntity(id); }, 0.5f, true);
        registry.RegisterComponent(selfDestruct, t1);

        // A finishing tween whose callback adds many tweens, growing the array.
        EntityID spawner = registry.RegisterEntity("tween-spawner");
        std::vector<EntityID> spawned;
        Tween t2 = MakeTween([&registry, &spawned](unsigned int, glm::vec3)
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

        Require(!registry.IsEntityAlive(selfDestruct), "callback destroy takes effect");
        Require(!registry.GetComponentSet<Tween>().HasComponent(selfDestruct), "self-destroyed tween is removed after the pass");
        Require(!registry.GetComponent<Tween>(spawner).isActive, "finished tween is deactivated after the array grew");
        Require(spawned.size() == 64, "callback ran once");

        registry.DestroyEntity(spawner);
        for (EntityID id : spawned)
        {
            registry.DestroyEntity(id);
        }
    }

    void TestScriptDestroysLaterScriptEntity(Registry &registry)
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

        Require(lua["Killer"]["ticks"].get<int>() == 1, "killer script ran");
        Require(lua["Victim"]["ticks"].get<int>() == 0, "script destroyed earlier in the pass does not run");
        Require(!registry.IsEntityAlive(victim), "victim is destroyed");
        Require(!registry.GetComponentSet<ScriptComponent>().HasComponent(victim), "victim's script is removed after the pass");

        ScriptSystem::Update(1.0f / 60.0f);
        Require(lua["Killer"]["ticks"].get<int>() == 2, "remaining scripts keep running");

        registry.DestroyEntity(killer);
    }
}

int main()
{
    imhotep::Logger::GetInstance().Initialize("registry_iteration_tests.log");
    Registry &registry = Registry::GetInstance();

    try
    {
        TestForEachVisitsLiveEntitiesInOrder(registry);
        TestDestroyInsideLoopIsDeferred(registry);
        TestAddInsideLoopWaitsForNextPass(registry);
        TestNestedLoopsFlushOnce(registry);
        TestDestroyParentInsideLoop(registry);
        TestHierarchyWorldMatrices(registry);
        TestTweenCallbacksThatChangeTheRegistry(registry);
        TestScriptDestroysLaterScriptEntity(registry);
    }
    catch (const std::exception &e)
    {
        std::cerr << "[FAIL] " << e.what() << std::endl;
        return 1;
    }

    registry.Shutdown();
    ScriptManager::GetInstance().Shutdown();
    std::cout << "[PASS] Registry iteration and deferred destroy" << std::endl;
    return 0;
}

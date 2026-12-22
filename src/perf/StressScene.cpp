/**
 * @file StressScene.cpp
 * @brief Procedural stress scene for headless system timing
 */

#include "perf/StressScene.h"

#include "util/SceneTraversal.h"

#include <random>
#include <string>

namespace imhotep::perf
{
    namespace
    {
        // Mirrors a typical game script: a per-entity Lua object whose process()
        // reads its own state and moves its entity through a C++ binding.
        const char *kStressMoverScript = R"lua(
StressMover = {}
StressMover.__index = StressMover

function StressMover.new(id, speed)
    return setmetatable({ id = id, speed = speed, t = 0.0 }, StressMover)
end

function StressMover:ready()
end

function StressMover:process(delta)
    self.t = self.t + delta
    local dx = math.cos(self.t) * self.speed * delta
    local dy = math.sin(self.t) * self.speed * delta
    StressMove(self.id, dx, dy, 0.0)
end
)lua";
    }

    bool PrepareStressLua(sol::state &lua, Registry &registry)
    {
        lua.open_libraries(sol::lib::base, sol::lib::math);
        lua.set_function("StressMove", [&registry](EntityID id, float dx, float dy, float dz)
                         { registry.GetComponent<Transform>(id).Pos += glm::vec3(dx, dy, dz); });
        sol::protected_function_result result = lua.safe_script(kStressMoverScript, sol::script_pass_on_error);
        return result.valid();
    }

    StressSceneStats BuildStressScene(Registry &registry, sol::state &lua, const StressSceneConfig &config)
    {
        StressSceneStats stats;
        std::mt19937 rng(config.seed);
        std::uniform_real_distribution<float> position(-100.0f, 100.0f);
        std::uniform_real_distribution<float> speed(0.5f, 2.0f);
        std::uniform_int_distribution<int> percent(0, 99);

        sol::table moverClass = lua["StressMover"];
        sol::function newMover = moverClass["new"];

        const size_t groupSize = config.childrenPerRoot + 1;
        EntityID root = ENTITY_NULL;

        for (size_t i = 0; i < config.entities; ++i)
        {
            const bool isRoot = (i % groupSize) == 0;
            const EntityID id = registry.RegisterEntity("stress_" + std::to_string(i));
            if (isRoot)
            {
                root = id;
                ++stats.roots;
            }
            else
            {
                AddChild(root, id);
                ++stats.children;
            }

            Transform &transform = registry.GetComponent<Transform>(id);
            transform.Pos = isRoot ? glm::vec3(position(rng), position(rng), 0.0f)
                                   : glm::vec3(position(rng) * 0.01f, position(rng) * 0.01f, 0.0f);

            if (percent(rng) < config.tweenedPercent)
            {
                Tween tween([](unsigned int entity, glm::vec3 value)
                            { Registry::GetInstance().GetComponent<Transform>(entity).Scale = value; },
                            glm::vec3(1.0f), glm::vec3(2.0f), config.tweenSeconds, TransitionType::TRANS_SINE);
                tween.isActive = true;
                registry.RegisterComponent(id, tween);
                ++stats.tweened;
            }

            if (percent(rng) < config.scriptedPercent)
            {
                sol::table mover = newMover(id, speed(rng));
                Registry::AttachScript(id, "StressMover", mover);
                ++stats.scripted;
            }
        }

        stats.entities = config.entities;
        return stats;
    }
}

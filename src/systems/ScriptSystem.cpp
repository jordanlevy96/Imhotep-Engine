#include "systems/ScriptSystem.h"
#include "util/Logger.h"

static ScriptManager &sm = ScriptManager::GetInstance();
static Registry &registry = Registry::GetInstance();

void ScriptSystem::Update(float delta)
{
    // Scripts may create or destroy entities. ForEach skips entities destroyed
    // earlier in this pass and defers their removal until the pass ends.
    registry.ForEach<ScriptComponent>([delta](EntityID id, ScriptComponent &sc)
    {
        if (sc.Type == ScriptType::Lua)
        {
            try
            {
                sol::function updateFunc = sc.LuaClass["process"];
                if (updateFunc.valid())
                {
                    updateFunc(sc.LuaClass, delta);
                }
            }
            catch (const sol::error &e)
            {
                // The script may have attached scripts (growing the array), so re-fetch by ID.
                LOG_ERROR("Lua script error in {}: {}",
                          registry.GetComponentSet<ScriptComponent>().GetComponent(id).Name, e.what());
            }
        }
#ifdef USE_PYTHON_SCRIPTING
        else if (sc.Type == ScriptType::Python)
        {
            // TODO: more robust handling; what if the entity has an instance of a class?
            py::object updateFunc = sc.PythonClass.attr(sc.Name.c_str()).attr("update");
            updateFunc(sc.PythonClass, delta);
        }
#endif
    });
}

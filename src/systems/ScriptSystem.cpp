#include "systems/ScriptSystem.h"
#include "util/Logger.h"

static ScriptManager &sm = ScriptManager::GetInstance();
static Registry &registry = Registry::GetInstance();

// Scripts are called through lua_pcall. An unprotected sol call unwinds through Lua's panic handler
// instead, which loses a call level per error; about every 200 errors the next scripts to run, healthy
// or not, fail with "C stack overflow". sol::protected_function is safe too but adds about half again
// to the cost of a trivial script.
namespace
{
    /// Message handler: the error with a traceback.
    int AddTraceback(lua_State *lua)
    {
        luaL_traceback(lua, lua, luaL_tolstring(lua, 1, nullptr), 1);
        return 1;
    }

    /// Lua arguments: script table, delta. Calls script:process(delta) if the script has one.
    int CallProcess(lua_State *lua)
    {
        if (lua_getfield(lua, 1, "process") != LUA_TNIL)
        {
            lua_insert(lua, 1);
            lua_call(lua, 2, 0);
        }
        return 0;
    }
}

void ScriptSystem::Update(float delta)
{
    // Scripts may create or destroy entities. ForEach skips entities destroyed
    // earlier in this pass and defers their removal until the pass ends.
    registry.ForEach<ScriptComponent>([delta](EntityID id, ScriptComponent &sc)
    {
        if (sc.Type == ScriptType::Lua)
        {
            lua_State *lua = sc.LuaClass.lua_state();
            lua_pushcfunction(lua, AddTraceback);
            lua_pushcfunction(lua, CallProcess);
            sc.LuaClass.push(lua);
            lua_pushnumber(lua, delta);
            if (lua_pcall(lua, 2, 0, -4) != LUA_OK)
            {
                // The script may have attached scripts (growing the array), so re-fetch by ID.
                LOG_ERROR("Lua script error in {}: {}",
                          registry.GetComponentSet<ScriptComponent>().GetComponent(id).Name,
                          std::string(lua_tostring(lua, -1)));
                lua_pop(lua, 1);
            }
            lua_pop(lua, 1); // AddTraceback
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

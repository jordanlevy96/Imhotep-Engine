/**
 * @file ScriptManagerShutdownTests.cpp
 * @brief Regression test: ScriptManager::Shutdown() must close the Lua VM.
 *
 * Lua-owned userdata (e.g. RenderComponent -> Mesh) release OpenGL objects in
 * their destructors. If the VM is only closed by the ScriptManager static
 * destructor at process exit, those destructors run after the GL context and
 * libGL are gone, and the process segfaults on shutdown. This test checks
 * that Lua-held objects are destroyed inside Shutdown(), without needing a
 * display.
 */

#include "controllers/ScriptManager.h"
#include "util/Logger.h"

#include <iostream>

namespace
{
    int g_liveProbes = 0;

    struct ShutdownProbe
    {
        ShutdownProbe() { ++g_liveProbes; }
        ~ShutdownProbe() { --g_liveProbes; }
    };
}

int main()
{
    imhotep::Logger::GetInstance().Initialize("script_manager_shutdown_tests.log");

    ScriptManager &scriptManager = ScriptManager::GetInstance();
    sol::state &lua = scriptManager.GetLuaState();
    lua.open_libraries(sol::lib::base);
    lua.new_usertype<ShutdownProbe>("ShutdownProbe", sol::constructors<ShutdownProbe()>());

    // Hold the probe somewhere a plain garbage-collection pass cannot free it,
    // like scene/game tables that hold RenderComponents.
    lua.script("Holder = { probe = ShutdownProbe.new() }");
    if (g_liveProbes != 1)
    {
        std::cerr << "[FAIL] expected one live probe before shutdown, got " << g_liveProbes << std::endl;
        return 1;
    }

    scriptManager.Shutdown();

    if (g_liveProbes != 0)
    {
        std::cerr << "[FAIL] Lua-held object outlived ScriptManager::Shutdown()" << std::endl;
        return 1;
    }

    std::cout << "[PASS] ScriptManager::Shutdown() closes the Lua VM" << std::endl;
    return 0;
}

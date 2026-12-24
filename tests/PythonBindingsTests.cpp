/**
 * @file PythonBindingsTests.cpp
 * @brief Regression test: a Transform fetched from Python stays valid
 *
 * - The `engine` extension used to get its own copies of the Registry and Game
 *   singletons, so Python saw an empty Registry and a blank resource path.
 * - engine.Registry.GetTransform used to return a reference into the
 *   Registry's packed Transform array. Adding entities moves that array, so a
 *   Transform held in Python then pointed at freed memory. It now returns a
 *   handle that looks the Transform up by entity ID on every access.
 */

#include "controllers/Game.h"
#include "support/GlmToString.h"
#include "support/LoggedTestMain.h"
#include "support/RegistryFixture.h"

#include <pybind11/embed.h>

#include <string>

namespace py = pybind11;

int main(int argc, char **argv)
{
    return RunLoggedTests(argc, argv, "python_bindings_tests.log");
}

// A failed Python assert throws, and doctest reports the Python message.
TEST_CASE_FIXTURE(RegistryFixture, "Python shares the engine's singletons and gets safe Transform handles")
{
    py::scoped_interpreter interpreter;
    py::module_::import("sys").attr("path").attr("insert")(0, IMHOTEP_ENGINE_MODULE_DIR);
    py::module_ engine = py::module_::import("engine");

    // The extension must share core's singletons, not keep copies of its own.
    Game::GetInstance().conf.ResourcePath = "/python-bindings-test/res/";
    CHECK_MESSAGE(engine.attr("getResourcePath")().cast<std::string>() == Game::GetInstance().conf.ResourcePath,
                  "engine.getResourcePath() reads a different Game instance");

    const EntityID id = registry.RegisterEntity("probe");
    registry.GetComponent<Transform>(id).Pos = glm::vec3(1.0f, 2.0f, 3.0f);

    py::dict scope;
    scope["engine"] = engine;
    scope["probe_id"] = id;
    py::exec(R"(
assert engine.Registry.GetInstance().IsEntityAlive(probe_id), "Python sees the engine's Registry"
t = engine.Registry.GetInstance().GetTransform(probe_id)
)", scope);

    // Grow the Transform array well past its first allocation.
    for (int n = 0; n < 2000; ++n)
    {
        registry.RegisterEntity("filler_" + std::to_string(n));
    }

    py::exec(R"(
p = t.Pos
assert (p.x, p.y, p.z) == (1.0, 2.0, 3.0), (p.x, p.y, p.z)
t.Pos = engine.vec3(4.0, 5.0, 6.0)
)", scope);
    const glm::vec3 written = registry.GetComponent<Transform>(id).Pos;
    CHECK_MESSAGE(written == glm::vec3(4.0f, 5.0f, 6.0f), "write through the Python handle did not reach the Registry");

    registry.DestroyEntity(id);
    py::exec(R"(
try:
    t.Pos
    raise AssertionError("access after destroy should raise")
except IndexError:
    pass
try:
    engine.Registry.GetInstance().GetTransform(probe_id)
    raise AssertionError("fetching a destroyed entity should raise")
except IndexError:
    pass
)", scope);
}

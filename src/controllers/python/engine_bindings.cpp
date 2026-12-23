#include <pybind11/pybind11.h>
#include <glm/glm.hpp>

#include "controllers/Registry.h"
#include "controllers/Game.h"
#include "components/Transform.h"
#include "util/PathResolver.h"

namespace py = pybind11;

PYBIND11_MODULE(engine, m)
{
    m.doc() = "Minimal C++ engine bindings for data export and analysis";

    // ========================================================================
    // GLM Types - for interfacing with numpy
    // ========================================================================

    py::class_<glm::vec2>(m, "vec2")
        .def(py::init<>())
        .def(py::init<float, float>())
        .def_readwrite("x", &glm::vec2::x)
        .def_readwrite("y", &glm::vec2::y)
        .def("__repr__", [](const glm::vec2 &v) {
            return "vec2(" + std::to_string(v.x) + ", " + std::to_string(v.y) + ")";
        });

    py::class_<glm::vec3>(m, "vec3")
        .def(py::init<>())
        .def(py::init<float, float, float>())
        .def_readwrite("x", &glm::vec3::x)
        .def_readwrite("y", &glm::vec3::y)
        .def_readwrite("z", &glm::vec3::z)
        .def("__repr__", [](const glm::vec3 &v) {
            return "vec3(" + std::to_string(v.x) + ", " + std::to_string(v.y) + ", " +
                   std::to_string(v.z) + ")";
        });

    py::class_<glm::vec4>(m, "vec4")
        .def(py::init<>())
        .def(py::init<float, float, float, float>())
        .def_readwrite("x", &glm::vec4::x)
        .def_readwrite("y", &glm::vec4::y)
        .def_readwrite("z", &glm::vec4::z)
        .def_readwrite("w", &glm::vec4::w)
        .def("__repr__", [](const glm::vec4 &v) {
            return "vec4(" + std::to_string(v.x) + ", " + std::to_string(v.y) + ", " +
                   std::to_string(v.z) + ", " + std::to_string(v.w) + ")";
        });

    // ========================================================================
    // Entity & Component Types - for querying game state
    // ========================================================================

    py::class_<Transform>(m, "Transform")
        .def(py::init<>())
        .def_readwrite("Pos", &Transform::Pos)
        .def_readwrite("Color", &Transform::Color)
        .def_readwrite("Scale", &Transform::Scale)
        .def_readwrite("Rotation", &Transform::Rotation);

    // ========================================================================
    // Registry - for accessing entities and components
    // ========================================================================

    // Registry is a process-lifetime singleton: Python never owns or deletes it.
    //
    // GetTransform returns a handle that stores the entity ID and looks the
    // Transform up on every access. A plain Transform& would point into the
    // Registry's packed component array, which moves whenever an entity is
    // added and drops the slot when one is destroyed, so a reference held in
    // Python could outlive the Transform it pointed to. Fields are copied in
    // and out: write `t.Pos = engine.vec3(...)`, not `t.Pos.x = ...`.
    // Access after the entity is destroyed raises IndexError.
    struct TransformHandle
    {
        EntityID id;
        Transform &Get() const { return Registry::GetInstance().GetComponent<Transform>(id); }
    };

    py::class_<TransformHandle>(m, "TransformHandle")
        .def_readonly("entity", &TransformHandle::id)
        .def_property("Pos",
            [](const TransformHandle &h) { return h.Get().Pos; },
            [](const TransformHandle &h, const decltype(Transform::Pos) &v) { h.Get().Pos = v; })
        .def_property("Color",
            [](const TransformHandle &h) { return h.Get().Color; },
            [](const TransformHandle &h, const decltype(Transform::Color) &v) { h.Get().Color = v; })
        .def_property("Scale",
            [](const TransformHandle &h) { return h.Get().Scale; },
            [](const TransformHandle &h, const decltype(Transform::Scale) &v) { h.Get().Scale = v; })
        .def_property("Rotation",
            [](const TransformHandle &h) { return h.Get().Rotation; },
            [](const TransformHandle &h, const decltype(Transform::Rotation) &v) { h.Get().Rotation = v; })
        .def("Get", [](const TransformHandle &h) { return h.Get(); },
             "Copy of the current Transform");

    py::class_<Registry, std::unique_ptr<Registry, py::nodelete>>(m, "Registry")
        .def_static("GetInstance", &Registry::GetInstance, py::return_value_policy::reference)
        .def("GetEntityByName", &Registry::GetEntityByName)
        .def("IsEntityAlive", &Registry::IsEntityAlive)
        .def("GetTransform", [](Registry &self, EntityID id) {
            (void)self.GetComponent<Transform>(id); // raise now for a dead or unknown entity
            return TransformHandle{id};
        });

    // ========================================================================
    // Path and Environment Utilities
    // ========================================================================

    m.def("getResourcePath", []() -> std::string {
        return Game::GetInstance().conf.ResourcePath;
    }, "Get the engine's resource path");

    m.def("isInstalledBundle", []() -> bool {
        return PathResolver::IsInstalledBundle();
    }, "Check if running from installed app bundle");

    m.def("getExecutableDir", []() -> std::string {
        return PathResolver::GetExecutableDir();
    }, "Get the directory containing the executable");
}

/**
 * @file scene_session_bindings.cpp
 * @brief Python bindings for revision-checked authored SceneSession operations.
 */
#include "editor/SceneSession.h"

#include <pybind11/pybind11.h>
#include <pybind11/stl.h>
#include <stdexcept>

namespace py = pybind11;

namespace
{
    /// Raises RuntimeError with the session's error when an operation fails.
    void Require(const SceneSession &session, bool succeeded)
    {
        if (!succeeded)
        {
            throw std::runtime_error(session.GetError());
        }
    }

    std::string RequireName(SceneSession &session, const AuthoredObjectHandle &handle, uint64_t revision)
    {
        const auto name = session.ResolveForEdit(handle, revision);
        Require(session, name.has_value());
        return *name;
    }

    /// Converts a {str: str|int|float|bool|None} dict to a YAML map; None becomes null (field removal).
    YAML::Node ToFields(const py::dict &fields)
    {
        YAML::Node node(YAML::NodeType::Map);
        for (const auto &item : fields)
        {
            if (!py::isinstance<py::str>(item.first))
            {
                throw std::invalid_argument("field names must be strings");
            }
            const auto key = item.first.cast<std::string>();
            const py::handle value = item.second;
            if (value.is_none())
            {
                node[key] = YAML::Node();
            }
            else if (py::isinstance<py::bool_>(value))
            {
                node[key] = value.cast<bool>();
            }
            else if (py::isinstance<py::int_>(value))
            {
                node[key] = value.cast<long long>();
            }
            else if (py::isinstance<py::float_>(value))
            {
                node[key] = value.cast<double>();
            }
            else if (py::isinstance<py::str>(value))
            {
                node[key] = value.cast<std::string>();
            }
            else
            {
                throw std::invalid_argument("field '" + key + "' must be a string, number, boolean or null");
            }
        }
        return node;
    }
}

PYBIND11_MODULE(imhotep_scene_session, module)
{
    module.doc() = "Thin Python bindings for Imhotep's authored SceneSession";

    // A plain path to res/ still works wherever resource_root is asked for.
    py::class_<ResourceFolders>(module, "ResourceFolders",
                                "Where files are looked up: in a game's own folder, then in the engine's res/.")
        .def(py::init<const std::string &>(), py::arg("engine"))
        .def(py::init<const std::string &, const std::string &>(), py::arg("game"), py::arg("engine"));
    py::implicitly_convertible<py::str, ResourceFolders>();
    py::class_<AuthoredObjectHandle>(module, "AuthoredObjectHandle",
                                     "Opaque handle scoped to one SceneSession document.");
    py::class_<SceneSession>(module, "SceneSession",
                             "In-memory authored scene session with revision-checked edits.")
        .def(py::init<>(), "Create an empty scene session.")
        .def("open", [](SceneSession &session, const std::string &path)
        {
            if (!session.Open(path))
            {
                throw std::runtime_error(session.GetError());
            }
        }, py::arg("path"), "Open a saved scene. Raises RuntimeError if loading fails.")
        .def("create", [](SceneSession &session, const std::string &name)
        {
            Require(session, session.Create(name));
        }, py::arg("name"), "Start a new unsaved scene. Raises RuntimeError on an invalid name.")
        .def_property_readonly("path", [](const SceneSession &session) { return session.GetPath(); },
                               "Scene file path, or empty for a scene that was never saved.")
        .def_property_readonly("dirty", &SceneSession::IsDirty, "True when there are unsaved edits.")
        .def("add_object", [](SceneSession &session, uint64_t revision, const std::string &name)
        {
            Require(session, session.CheckRevision(revision) && session.AddObject(name));
        }, py::arg("expected_revision"), py::arg("name"),
           "Add an empty object at the origin; raises RuntimeError on a stale revision or invalid name.")
        .def("remove_object", [](SceneSession &session, const AuthoredObjectHandle &handle, uint64_t revision)
        {
            Require(session, session.RemoveObject(RequireName(session, handle, revision)));
        }, py::arg("handle"), py::arg("expected_revision"),
           "Delete an object; raises RuntimeError on a stale handle/revision or when another object depends on it.")
        .def("rename_object", [](SceneSession &session, const AuthoredObjectHandle &handle, uint64_t revision,
                                 const std::string &newName)
        {
            Require(session, session.RenameObject(RequireName(session, handle, revision), newName));
        }, py::arg("handle"), py::arg("expected_revision"), py::arg("new_name"),
           "Rename an object, also where Lighting components name it as their light; it gets a new handle.")
        .def("set_component", [](SceneSession &session, const AuthoredObjectHandle &handle, uint64_t revision,
                                 const ResourceFolders &resources, const std::string &type, const py::dict &fields)
        {
            const auto componentFields = ToFields(fields);
            Require(session, session.SetComponent(RequireName(session, handle, revision), resources, type,
                                                  componentFields));
        }, py::arg("handle"), py::arg("expected_revision"), py::arg("resource_root"), py::arg("component_type"),
           py::arg("fields"),
           "Add a component or merge fields into it (None removes a field); raises RuntimeError when invalid.")
        .def("remove_component", [](SceneSession &session, const AuthoredObjectHandle &handle, uint64_t revision,
                                    const std::string &type)
        {
            Require(session, session.RemoveComponent(RequireName(session, handle, revision), type));
        }, py::arg("handle"), py::arg("expected_revision"), py::arg("component_type"),
           "Remove the object's component of this type; raises RuntimeError when absent or ambiguous.")
        .def_property_readonly("effects", [](const SceneSession &session)
        {
            py::list effects;
            for (const SceneEffect &effect : session.GetEffects())
            {
                effects.append(py::make_tuple(effect.name, effect.enabled));
            }
            return effects;
        }, "Screen effects in drawing order, as (name, enabled) pairs.")
        .def("add_effect", [](SceneSession &session, uint64_t revision, const ResourceFolders &resources,
                              const std::string &name)
        {
            Require(session, session.CheckRevision(revision) && session.AddEffect(resources, name));
        }, py::arg("expected_revision"), py::arg("resource_root"), py::arg("name"),
           "Add a screen effect to the end of the list; raises RuntimeError when it has no usable shader.")
        .def("use_effect_preset", [](SceneSession &session, uint64_t revision, const ResourceFolders &resources,
                                     const std::string &preset, bool replace)
        {
            Require(session, session.CheckRevision(revision) && session.UseEffectPreset(resources, preset, replace));
        }, py::arg("expected_revision"), py::arg("resource_root"), py::arg("preset"), py::arg("replace"),
           "Copy a preset's effects to the end of the list, or in place of what is there.")
        .def("remove_effect", [](SceneSession &session, uint64_t revision, size_t index)
        {
            Require(session, session.CheckRevision(revision) && session.RemoveEffect(index));
        }, py::arg("expected_revision"), py::arg("index"), "Remove the screen effect at this place.")
        .def("move_effect", [](SceneSession &session, uint64_t revision, size_t index, size_t to)
        {
            Require(session, session.CheckRevision(revision) && session.MoveEffect(index, to));
        }, py::arg("expected_revision"), py::arg("index"), py::arg("to"),
           "Move a screen effect so that it ends up at place `to`.")
        .def("set_effect", [](SceneSession &session, uint64_t revision, const ResourceFolders &resources, size_t index,
                              const py::dict &fields)
        {
            const auto effectFields = ToFields(fields);
            Require(session, session.CheckRevision(revision) && session.SetEffect(resources, index, effectFields));
        }, py::arg("expected_revision"), py::arg("resource_root"), py::arg("index"), py::arg("fields"),
           "Change `enabled` or settings of a screen effect (None goes back to the shader's own value).")
        .def("save", [](SceneSession &session, uint64_t revision, const std::string &path)
        {
            Require(session, session.CheckRevision(revision) && session.Save(path));
        }, py::arg("expected_revision"), py::arg("path") = std::string(),
           "Write the scene (empty path: its current file). Undo history is kept. Raises RuntimeError on failure.")
        .def_property_readonly("revision", &SceneSession::GetRevision,
                               "Current document revision for optimistic edit checks.")
        .def_property_readonly("error", [](const SceneSession &session) { return session.GetError(); },
                               "Most recent operation error, or an empty string.")
        .def("object_handles", &SceneSession::GetObjectHandles,
             "Return current object names paired with document-scoped opaque handles.")
        .def("set_position", [](SceneSession &session, const AuthoredObjectHandle &handle,
                                uint64_t revision, double x, double y, double z)
        {
            if (!session.SetPosition(handle, revision, x, y, z))
            {
                throw std::runtime_error(session.GetError());
            }
        }, py::arg("handle"), py::arg("expected_revision"), py::arg("x"), py::arg("y"), py::arg("z"),
           "Set an object's position when handle and expected revision are current; raises RuntimeError on failure.")
        .def("set_rotation", [](SceneSession &session, const AuthoredObjectHandle &handle,
                                uint64_t revision, double x, double y, double z)
        {
            Require(session, session.SetRotation(RequireName(session, handle, revision), x, y, z));
        }, py::arg("handle"), py::arg("expected_revision"), py::arg("x"), py::arg("y"), py::arg("z"),
           "Turn an object, in degrees around X, then Y, then Z; raises RuntimeError on failure.")
        .def("undo_position", [](SceneSession &session, const AuthoredObjectHandle &handle, uint64_t revision)
        {
            if (!session.UndoPosition(handle, revision))
            {
                throw std::runtime_error(session.GetError());
            }
        }, py::arg("handle"), py::arg("expected_revision"),
           "Undo the latest position edit when handle and revision match; raises RuntimeError on failure.")
        .def("undo", [](SceneSession &session, uint64_t revision)
        {
            if (!session.Undo(revision))
            {
                throw std::runtime_error(session.GetError());
            }
        }, py::arg("expected_revision"),
           "Undo the newest edit of any kind when the revision is current; raises RuntimeError on failure.")
        .def("redo", [](SceneSession &session, uint64_t revision)
        {
            if (!session.Redo(revision))
            {
                throw std::runtime_error(session.GetError());
            }
        }, py::arg("expected_revision"),
           "Redo the newest undone edit when the revision is current; raises RuntimeError on failure.")
        .def_property_readonly("undo_depth", &SceneSession::GetUndoDepth,
                               "Number of edits that can be undone.")
        .def_property_readonly("redo_depth", &SceneSession::GetRedoDepth,
                               "Number of undone edits that can be redone.")
        .def("scene_yaml", [](const SceneSession &session)
        {
            YAML::Emitter output;
            output << session.Snapshot();
            if (!output.good())
            {
                throw std::runtime_error(output.GetLastError());
            }
            return std::string(output.c_str());
        }, "Return the current authored YAML as a string; raises RuntimeError if serialization fails.");
}

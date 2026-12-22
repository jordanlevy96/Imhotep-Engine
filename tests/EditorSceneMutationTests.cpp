#include "editor/SceneSession.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

namespace fs = std::filesystem;

static void Require(bool condition, const char *message)
{
    if (!condition)
    {
        throw std::runtime_error(message);
    }
}

static std::string Read(const fs::path &path)
{
    std::ifstream file(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

int main()
{
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root = fs::temp_directory_path() / ("imhotep-mutation-test-" + std::to_string(stamp));
    fs::create_directories(root);
    int result = 0;
    try
    {
        const auto scenePath = root / "authored.yaml";
        const std::string source =
            "metadata: {keep: yes}\n"
            "scene:\n"
            "  objects:\n"
            "    - name: light\n"
            "      extra: retain\n"
            "      transform:\n"
            "        pos: {x: 1, y: 2, z: 3, authoredExtension: preserve}\n"
            "      components: [{type: FutureComponent, value: untouched}]\n"
            "    - name: other\n"
            "      transform: {pos: {x: 8, y: 9, z: 10}}\n";
        {
            std::ofstream file(scenePath, std::ios::binary);
            file << source;
        }
        const auto malformedPath = root / "malformed.yaml";
        {
            std::ofstream file(malformedPath);
            file << "scene: [broken\n";
        }

        SceneSession session;
        Require(session.GetRevision() == 0, "new session revision must start at zero");
        Require(session.Open(scenePath.string()), "scene failed to open");
        Require(session.GetRevision() == 1, "successful open must advance revision once");
        const auto original = session.Snapshot();
        const auto originalDump = YAML::Dump(original);
        const auto diskBefore = Read(scenePath);
        const auto originalSnapshot = session.GetAuthoredSnapshot();
        Require(!originalSnapshot.documentIdentity.empty() && originalSnapshot.revision == 1 &&
                originalSnapshot.path == scenePath.string() && !originalSnapshot.dirty,
                "loaded scene snapshot metadata incorrect");
        const auto snapshotCheck = session.GetAuthoredSnapshot();
        Require(snapshotCheck.documentIdentity == originalSnapshot.documentIdentity &&
                snapshotCheck.revision == originalSnapshot.revision &&
                YAML::Dump(snapshotCheck.scene) == originalDump && !snapshotCheck.dirty,
                "inspection changed authored scene state");
        auto detachedScene = originalSnapshot.scene;
        detachedScene["scene"]["objects"][0]["name"] = "snapshot-only change";
        Require(YAML::Dump(session.Snapshot()) == originalDump, "snapshot mutation changed the session document");
        const auto light = session.GetObjectHandle("light");
        const auto other = session.GetObjectHandle("other");
        Require(light.has_value() && other.has_value(), "loaded object handles were not available");
        Require(!session.GetObjectHandle("missing"), "unknown object handle resolved");

        SceneSession otherSession;
        Require(otherSession.Open(scenePath.string()), "second session failed to open scene");
        const auto otherSessionRevision = otherSession.GetRevision();
        const auto otherSessionBefore = YAML::Dump(otherSession.Snapshot());
        const auto beforeRejected = YAML::Dump(session.Snapshot());
        Require(!session.SetPosition(*light, session.GetRevision() - 1, 4, 5, 6), "stale revision edit accepted");
        Require(!session.SetPosition(*light, session.GetRevision(), std::numeric_limits<double>::infinity(), 0, 0), "infinite coordinate accepted");
        Require(!session.SetPosition(*light, session.GetRevision(), std::numeric_limits<double>::quiet_NaN(), 0, 0), "NaN coordinate accepted");
        Require(!session.SetPosition(*light, session.GetRevision(), std::numeric_limits<double>::max(), 0, 0), "float-overflow coordinate accepted");
        Require(!otherSession.SetPosition(*light, otherSessionRevision, 4, 5, 6), "handle from another session accepted");
        Require(otherSession.GetRevision() == otherSessionRevision && YAML::Dump(otherSession.Snapshot()) == otherSessionBefore,
                "foreign handle changed its receiving session");
        Require(session.GetRevision() == 1 && YAML::Dump(session.Snapshot()) == beforeRejected && !session.IsDirty(),
                "rejected edit changed revision or document");

        Require(session.SetPosition(*light, 1, -11.25, 22.5, 3.75), "valid revision-checked edit failed");
        Require(session.GetRevision() == 2, "successful edit must advance revision exactly once");
        Require(session.IsDirty(), "position edit did not dirty authored scene");
        const auto editedSnapshot = session.GetAuthoredSnapshot();
        Require(editedSnapshot.documentIdentity == originalSnapshot.documentIdentity &&
                editedSnapshot.revision == 2 && editedSnapshot.path == scenePath.string() && editedSnapshot.dirty,
                "unsaved edit snapshot metadata incorrect");
        const auto edited = session.Snapshot();
        Require(edited["scene"]["objects"][0]["transform"]["pos"]["x"].as<double>() == -11.25,
                "position edit wrote incorrect X");
        Require(edited["scene"]["objects"][0]["transform"]["pos"]["authoredExtension"].as<std::string>() == "preserve",
                "position edit discarded custom transform data");
        Require(edited["scene"]["objects"][0]["extra"].as<std::string>() == "retain" &&
                edited["scene"]["objects"][0]["components"][0]["type"].as<std::string>() == "FutureComponent",
                "position edit changed unrelated authored YAML");
        const auto afterEdit = YAML::Dump(session.Snapshot());
        Require(!session.SetPosition(*light, 1, 7, 8, 9), "stale revision accepted after successful edit");
        Require(!session.UndoPosition(*other, 2), "undo accepted a different object handle");
        Require(!session.UndoPosition(*light, 1), "stale undo accepted");
        Require(session.GetRevision() == 2 && YAML::Dump(session.Snapshot()) == afterEdit,
                "stale operations changed the document or revision");

        Require(session.UndoPosition(*light, 2), "position undo failed");
        Require(session.GetRevision() == 3, "undo must advance revision exactly once");
        const auto undoneSnapshot = session.GetAuthoredSnapshot();
        Require(undoneSnapshot.documentIdentity == originalSnapshot.documentIdentity &&
                undoneSnapshot.revision == 3 && !undoneSnapshot.dirty,
                "undo snapshot metadata incorrect");
        Require(YAML::Dump(session.Snapshot()) == originalDump, "undo failed to restore the exact authored document");
        Require(!session.IsDirty(), "undo to the clean loaded document should clear dirty state");
        Require(!session.UndoPosition(*light, 3), "second undo accepted without an edit");
        Require(session.GetRevision() == 3 && YAML::Dump(session.Snapshot()) == originalDump,
                "unavailable undo changed document or revision");

        Require(!session.Open(malformedPath.string(), true), "malformed reload succeeded");
        Require(session.GetRevision() == 3 && YAML::Dump(session.Snapshot()) == originalDump,
                "failed reload changed document or revision");
        Require(session.SetPosition(*light, 3, 12, 13, 14), "handle expired after failed reload");
        Require(session.Open(scenePath.string(), true), "valid reload failed");
        Require(session.GetRevision() == 5, "reload must advance revision once");
        Require(session.GetAuthoredSnapshot().documentIdentity != originalSnapshot.documentIdentity,
                "successful reload retained old document identity");
        Require(!session.SetPosition(*light, 5, 20, 21, 22), "handle survived a successful reload");
        const auto fresh = session.GetObjectHandle("light");
        Require(fresh.has_value(), "fresh handle missing after reload");
        Require(session.SetPosition(*fresh, 5, 30, 31, 32), "fresh post-reload handle rejected");
        Require(session.GetRevision() == 6, "post-reload edit revision incorrect");
        Require(session.SetStrictMode(true), "existing authored edit failed");
        Require(session.GetRevision() == 7, "shared session edit did not advance revision");
        Require(!session.UndoPosition(*fresh, 7), "position undo survived a later unrelated edit");
        Require(session.GetRevision() == 7, "rejected undo after another edit changed revision");
        Require(session.Create("Replacement", true), "creating a new document failed");
        Require(!session.SetPosition(*fresh, session.GetRevision(), 0, 0, 0), "handle survived document creation");
        Require(Read(scenePath) == diskBefore, "in-memory edit or undo wrote to disk");

        // Multi-step undo/redo across every kind of authored edit.
        SceneSession history;
        Require(history.Open(scenePath.string()), "history scene failed to open");
        const std::string loadedDump = YAML::Dump(history.Snapshot());
        Require(!history.CanUndo() && !history.CanRedo(), "fresh document has history");
        Require(!history.Undo(), "undo succeeded with empty history");
        Require(!history.Redo(), "redo succeeded with empty history");
        Require(history.GetRevision() == 1, "rejected history step changed revision");
        Require(history.AddObject("crate"), "add object failed");
        const std::string addedDump = YAML::Dump(history.Snapshot());
        Require(history.SetStrictMode(true), "strict edit failed");
        const std::string strictDump = YAML::Dump(history.Snapshot());
        // One field typed one character at a time undoes as one step.
        Require(history.SetPositionText("crate", 0, "1"), "first keystroke rejected");
        Require(history.SetPositionText("crate", 0, "12"), "second keystroke rejected");
        Require(history.GetUndoDepth() == 3, "typing into one field made more than one history entry");
        Require(history.SetPositionText("crate", 1, "4"), "other axis rejected");
        Require(history.GetUndoDepth() == 4, "a different field merged into the previous entry");
        // Leaving the field and coming back starts a new step.
        history.EndEditGroup();
        Require(history.SetPositionText("crate", 1, "45"), "returning keystroke rejected");
        Require(history.GetUndoDepth() == 5, "an edit after focus changed merged into the old step");
        Require(history.Undo(), "undoing the returning edit failed");
        Require(history.GetRevision() == 8, "history edits advanced revision incorrectly");

        Require(history.Undo() && history.Undo(), "undoing field edits failed");
        Require(YAML::Dump(history.Snapshot()) == strictDump, "undo did not restore the pre-typing document");
        Require(history.Undo(), "undoing strict mode failed");
        Require(YAML::Dump(history.Snapshot()) == addedDump, "undo did not restore strict mode");
        Require(history.Undo(), "undoing add object failed");
        Require(YAML::Dump(history.Snapshot()) == loadedDump && !history.IsDirty(),
                "undo to the loaded document left changes or dirty state");
        Require(!history.GetObjectHandle("crate"), "undone object still has a handle");
        Require(history.GetRevision() == 12 && history.GetRedoDepth() == 5, "undo revision or redo depth incorrect");

        Require(history.Redo() && history.Redo(), "redo failed");
        Require(YAML::Dump(history.Snapshot()) == strictDump && history.IsDirty(), "redo did not reapply edits");
        Require(history.GetObjectHandle("crate").has_value(), "redone object has no handle");
        Require(history.AddObject("barrel"), "edit after undo failed");
        Require(!history.CanRedo(), "a new edit did not clear redo history");

        // Saving moves the clean state; undoing past it marks the scene dirty again.
        const auto savedPath = root / "history-saved.yaml";
        Require(history.Save(savedPath.string()) && !history.IsDirty(), "history save failed");
        Require(history.CanUndo(), "save cleared undo history");
        Require(history.Undo() && history.IsDirty(), "undo past a save did not mark the scene dirty");
        Require(history.Redo() && !history.IsDirty(), "redo back to the saved state stayed dirty");

        // Revision-checked forms reject stale callers without changing anything.
        const uint64_t current = history.GetRevision();
        Require(!history.Undo(current - 1), "stale revision undo accepted");
        Require(history.GetRevision() == current, "rejected stale undo changed revision");
        Require(history.Undo(current) && !history.Redo(current), "revision-checked undo or stale redo misbehaved");
        Require(history.Redo(current + 1), "revision-checked redo failed");

        // A rejected preview leaves the document and history untouched.
        const std::string beforeRejectedStep = YAML::Dump(history.Snapshot());
        const uint64_t beforeRejectedRevision = history.GetRevision();
        Require(!history.Undo([](const YAML::Node &, std::string &error)
                {
                    error = "preview rejected";
                    return false;
                }), "undo ignored a rejected preview");
        Require(YAML::Dump(history.Snapshot()) == beforeRejectedStep && history.GetRevision() == beforeRejectedRevision &&
                history.GetError() == "preview rejected", "rejected preview changed the document");

        // Invalid field drafts block history steps, as they block other edits.
        Require(!history.SetPositionText("crate", 2, "abc"), "invalid draft accepted");
        Require(!history.Undo(), "undo ran over an invalid transform draft");
        history.DiscardInvalidTransformDrafts("crate");
        Require(history.Undo(), "undo failed after discarding the draft");

        // Live position edits by name (from MCP): revision-checked, one undo step each, blocked by drafts.
        const auto crateX = [&history]()
        {
            for (const auto &object : history.Snapshot()["scene"]["objects"])
            {
                if (object["name"].as<std::string>() == "crate")
                {
                    return object["transform"]["pos"]["x"].as<double>();
                }
            }
            throw std::runtime_error("crate missing");
        };
        Require(history.SetPositionText("crate", 0, "7"), "field edit before live edit rejected");
        const uint64_t liveStart = history.GetRevision();
        const size_t liveDepth = history.GetUndoDepth();
        Require(!history.SetPosition("crate", liveStart - 1, 1, 2, 3), "stale live edit accepted");
        Require(!history.SetPosition("missing", liveStart, 1, 2, 3), "live edit of a missing object accepted");
        Require(history.GetRevision() == liveStart, "rejected live edit changed revision");
        Require(history.SetPosition("crate", liveStart, 1, 2, 3) && crateX() == 1, "live edit failed");
        Require(history.GetRevision() == liveStart + 1, "live edit did not advance revision once");
        Require(history.GetUndoDepth() == liveDepth + 1, "live edit merged into the typing step");
        Require(history.Undo() && crateX() == 7, "undo did not restore the position before the live edit");
        Require(history.Redo() && crateX() == 1, "redo did not reapply the live edit");
        Require(!history.SetPositionText("crate", 2, "abc"), "invalid draft accepted");
        Require(!history.SetPosition("crate", history.GetRevision(), 4, 5, 6), "live edit ran over an invalid draft");
        history.DiscardInvalidTransformDrafts("crate");

        // History is bounded, and opening a document clears it.
        for (size_t i = 0; i < SceneSession::MaxHistory + 5; ++i)
        {
            Require(history.SetStrictMode(i % 2 == 0), "bulk edit failed");
        }
        Require(history.GetUndoDepth() == SceneSession::MaxHistory, "history exceeded its bound");
        Require(history.Open(scenePath.string(), true), "reopen failed");
        Require(!history.CanUndo() && !history.CanRedo(), "opening a document kept old history");
        Require(Read(scenePath) == diskBefore, "history steps wrote to the original scene");

        // Authoring: components and object deletion go through the session and undo as one step each.
        const auto resources = root / "res";
        fs::create_directories(resources / "shaders");
        fs::create_directories(resources / "models");
        fs::create_directories(resources / "scripts");
        for (const auto &file : {resources / "shaders/Basic.shader", resources / "models/cube.obj",
                                 resources / "scripts/crate.lua"})
        {
            std::ofstream(file) << "-- fixture\n";
        }
        const std::string res = resources.string();
        SceneSession authoring;
        Require(authoring.Create("Authored"), "authoring scene create failed");
        Require(authoring.AddObject("lamp") && authoring.AddObject("crate"), "authoring objects not added");
        YAML::Node render;
        render["shader"] = "./Basic.shader";
        render["model"] = "cube.obj";
        Require(authoring.SetComponent("crate", res, "RenderComponent", render), "render component rejected");
        const auto crate = [&]() { return authoring.Snapshot()["scene"]["objects"][1]; };
        Require(crate()["components"][0]["shader"].as<std::string>() == "Basic.shader", "shader path not normalized");
        YAML::Node missingModel;
        missingModel["model"] = "missing.obj";
        const uint64_t beforeAuthoringReject = authoring.GetRevision();
        Require(!authoring.SetComponent("crate", res, "RenderComponent", missingModel), "missing model accepted");
        Require(authoring.GetRevision() == beforeAuthoringReject, "rejected component edit advanced revision");
        Require(!authoring.SetComponent("crate", res, "Unknown", render), "unknown component type accepted");
        YAML::Node lighting;
        lighting["shader"] = "Basic.shader";
        lighting["model"] = "cube.obj";
        lighting["light"] = "lamp";
        Require(!authoring.SetComponent("crate", res, "Lighting", lighting), "Lighting added beside RenderComponent");
        Require(authoring.RemoveComponent("crate", "RenderComponent"), "render component removal failed");
        Require(!crate()["components"], "empty components sequence left behind");
        Require(!authoring.RemoveComponent("crate", "RenderComponent"), "removing an absent component succeeded");
        Require(authoring.SetComponent("crate", res, "Lighting", lighting), "Lighting rejected");
        lighting["light"] = "crate";
        Require(!authoring.SetComponent("crate", res, "Lighting", lighting), "object accepted as its own light");
        Require(!authoring.RemoveObject("lamp"), "deleted an object another object lights from");
        YAML::Node script;
        script["script"] = "scripts/crate.lua";
        script["speed"] = 2.5;
        Require(authoring.SetComponent("crate", res, "LuaScript", script), "Lua script rejected");
        YAML::Node clearSpeed;
        clearSpeed["speed"] = YAML::Node();
        Require(authoring.SetComponent("crate", res, "LuaScript", clearSpeed), "field removal rejected");
        Require(!crate()["components"][1]["speed"] && crate()["components"][1]["script"],
                "null field did not remove only that field");
        Require(!authoring.SetComponent("lamp", res, "LuaScript", script), "script name mismatch accepted");
        Require(authoring.RemoveComponent("crate", "Lighting"), "Lighting removal failed");
        const std::string beforeDelete = YAML::Dump(authoring.Snapshot());
        Require(authoring.RemoveObject("lamp") && !authoring.GetObjectHandle("lamp"), "object delete failed");
        Require(authoring.Undo() && YAML::Dump(authoring.Snapshot()) == beforeDelete &&
                authoring.GetObjectHandle("lamp"), "undo did not restore the deleted object");

        // Revision- and handle-checked access for external clients.
        const auto lamp = authoring.GetObjectHandle("lamp");
        Require(!authoring.ResolveForEdit(*lamp, authoring.GetRevision() - 1), "stale revision resolved");
        Require(authoring.ResolveForEdit(*lamp, authoring.GetRevision()) == std::optional<std::string>("lamp"),
                "current handle did not resolve");
        Require(authoring.RemoveObject("lamp") && !authoring.ResolveForEdit(*lamp, authoring.GetRevision()),
                "deleted object's handle still resolves");
        const auto authoredPath = root / "authored-new.yaml";
        Require(authoring.CheckRevision(authoring.GetRevision()) && authoring.Save(authoredPath.string()),
                "authored scene save failed");
        SceneDocument reloaded;
        Require(reloaded.Load(authoredPath.string()), "saved authored scene does not load");
    }
    catch (const std::exception &error)
    {
        std::cerr << "Editor scene mutation test failure: " << error.what() << '\n';
        result = 1;
    }
    std::error_code ignored;
    fs::remove_all(root, ignored);
    return result;
}

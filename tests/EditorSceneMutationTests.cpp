/** @file EditorSceneMutationTests.cpp Scene edits, history and component authoring through SceneSession. */
#include "editor/SceneSession.h"
#include "support/TestFiles.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <limits>
#include <optional>
#include <string>

namespace fs = std::filesystem;

namespace
{
    /// Two objects, with fields the engine does not know and must keep.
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

    struct SceneFixture
    {
        TemporaryDirectory directory{"imhotep-mutation-test"};
        const fs::path &root = directory.Path();
        const fs::path scenePath = root / "authored.yaml";

        SceneFixture() { WriteFile(scenePath, source); }
    };

    /// A freshly opened scene for undo and redo.
    struct HistoryFixture : SceneFixture
    {
        SceneSession history;

        HistoryFixture() { REQUIRE_MESSAGE(history.Open(scenePath.string()), "history scene failed to open"); }
    };

    /// A new scene with a lamp and a crate, and a resource folder with one shader, model and script.
    struct AuthoringFixture : SceneFixture
    {
        const fs::path resources = root / "res";
        const std::string res = resources.string();
        SceneSession authoring;

        AuthoringFixture()
        {
            fs::create_directories(resources / "shaders");
            fs::create_directories(resources / "models");
            fs::create_directories(resources / "scripts");
            for (const auto &file : {resources / "shaders/Basic.shader", resources / "models/cube.obj",
                                     resources / "scripts/crate.lua"})
            {
                WriteFile(file, "-- fixture\n");
            }
            REQUIRE_MESSAGE(authoring.Create("Authored"), "authoring scene create failed");
            REQUIRE_MESSAGE(authoring.AddObject("lamp"), "authoring objects not added");
            REQUIRE_MESSAGE(authoring.AddObject("crate"), "authoring objects not added");
        }
    };
}

TEST_CASE_FIXTURE(SceneFixture, "Position edits check the revision and handle, and undo one step")
{
    SceneSession session;
    CHECK_MESSAGE(session.GetRevision() == 0, "new session revision must start at zero");
    REQUIRE_MESSAGE(session.Open(scenePath.string()), "scene failed to open");
    CHECK_MESSAGE(session.GetRevision() == 1, "successful open must advance revision once");
    const auto original = session.Snapshot();
    const auto originalDump = YAML::Dump(original);
    const auto originalSnapshot = session.GetAuthoredSnapshot();
    CHECK_MESSAGE(!originalSnapshot.documentIdentity.empty(), "loaded scene snapshot metadata incorrect");
    CHECK_MESSAGE(originalSnapshot.revision == 1, "loaded scene snapshot metadata incorrect");
    CHECK_MESSAGE(originalSnapshot.path == scenePath.string(), "loaded scene snapshot metadata incorrect");
    CHECK_MESSAGE(!originalSnapshot.dirty, "loaded scene snapshot metadata incorrect");
    const auto snapshotCheck = session.GetAuthoredSnapshot();
    CHECK_MESSAGE(snapshotCheck.documentIdentity == originalSnapshot.documentIdentity,
                  "inspection changed authored scene state");
    CHECK_MESSAGE(snapshotCheck.revision == originalSnapshot.revision, "inspection changed authored scene state");
    CHECK_MESSAGE(YAML::Dump(snapshotCheck.scene) == originalDump, "inspection changed authored scene state");
    CHECK_MESSAGE(!snapshotCheck.dirty, "inspection changed authored scene state");
    auto detachedScene = originalSnapshot.scene;
    detachedScene["scene"]["objects"][0]["name"] = "snapshot-only change";
    CHECK_MESSAGE(YAML::Dump(session.Snapshot()) == originalDump, "snapshot mutation changed the session document");
    const auto light = session.GetObjectHandle("light");
    const auto other = session.GetObjectHandle("other");
    REQUIRE_MESSAGE(light.has_value(), "loaded object handles were not available");
    REQUIRE_MESSAGE(other.has_value(), "loaded object handles were not available");
    CHECK_MESSAGE(!session.GetObjectHandle("missing"), "unknown object handle resolved");

    SceneSession otherSession;
    REQUIRE_MESSAGE(otherSession.Open(scenePath.string()), "second session failed to open scene");
    const auto otherSessionRevision = otherSession.GetRevision();
    const auto otherSessionBefore = YAML::Dump(otherSession.Snapshot());
    const auto beforeRejected = YAML::Dump(session.Snapshot());
    CHECK_MESSAGE(!session.SetPosition(*light, session.GetRevision() - 1, 4, 5, 6), "stale revision edit accepted");
    CHECK_MESSAGE(!session.SetPosition(*light, session.GetRevision(), std::numeric_limits<double>::infinity(), 0, 0),
                  "infinite coordinate accepted");
    CHECK_MESSAGE(!session.SetPosition(*light, session.GetRevision(), std::numeric_limits<double>::quiet_NaN(), 0, 0),
                  "NaN coordinate accepted");
    CHECK_MESSAGE(!session.SetPosition(*light, session.GetRevision(), std::numeric_limits<double>::max(), 0, 0),
                  "float-overflow coordinate accepted");
    CHECK_MESSAGE(!otherSession.SetPosition(*light, otherSessionRevision, 4, 5, 6),
                  "handle from another session accepted");
    CHECK_MESSAGE(otherSession.GetRevision() == otherSessionRevision, "foreign handle changed its receiving session");
    CHECK_MESSAGE(YAML::Dump(otherSession.Snapshot()) == otherSessionBefore,
                  "foreign handle changed its receiving session");
    CHECK_MESSAGE(session.GetRevision() == 1, "rejected edit changed revision or document");
    CHECK_MESSAGE(YAML::Dump(session.Snapshot()) == beforeRejected, "rejected edit changed revision or document");
    CHECK_MESSAGE(!session.IsDirty(), "rejected edit changed revision or document");

    REQUIRE_MESSAGE(session.SetPosition(*light, 1, -11.25, 22.5, 3.75), "valid revision-checked edit failed");
    CHECK_MESSAGE(session.GetRevision() == 2, "successful edit must advance revision exactly once");
    CHECK_MESSAGE(session.IsDirty(), "position edit did not dirty authored scene");
    const auto editedSnapshot = session.GetAuthoredSnapshot();
    CHECK_MESSAGE(editedSnapshot.documentIdentity == originalSnapshot.documentIdentity,
                  "unsaved edit snapshot metadata incorrect");
    CHECK_MESSAGE(editedSnapshot.revision == 2, "unsaved edit snapshot metadata incorrect");
    CHECK_MESSAGE(editedSnapshot.path == scenePath.string(), "unsaved edit snapshot metadata incorrect");
    CHECK_MESSAGE(editedSnapshot.dirty, "unsaved edit snapshot metadata incorrect");
    const auto edited = session.Snapshot();
    CHECK_MESSAGE(edited["scene"]["objects"][0]["transform"]["pos"]["x"].as<double>() == -11.25,
                  "position edit wrote incorrect X");
    CHECK_MESSAGE(edited["scene"]["objects"][0]["transform"]["pos"]["authoredExtension"].as<std::string>() == "preserve",
                  "position edit discarded custom transform data");
    CHECK_MESSAGE(edited["scene"]["objects"][0]["extra"].as<std::string>() == "retain",
                  "position edit changed unrelated authored YAML");
    CHECK_MESSAGE(edited["scene"]["objects"][0]["components"][0]["type"].as<std::string>() == "FutureComponent",
                  "position edit changed unrelated authored YAML");
    const auto afterEdit = YAML::Dump(session.Snapshot());
    CHECK_MESSAGE(!session.SetPosition(*light, 1, 7, 8, 9), "stale revision accepted after successful edit");
    CHECK_MESSAGE(!session.UndoPosition(*other, 2), "undo accepted a different object handle");
    CHECK_MESSAGE(!session.UndoPosition(*light, 1), "stale undo accepted");
    CHECK_MESSAGE(session.GetRevision() == 2, "stale operations changed the document or revision");
    CHECK_MESSAGE(YAML::Dump(session.Snapshot()) == afterEdit, "stale operations changed the document or revision");

    REQUIRE_MESSAGE(session.UndoPosition(*light, 2), "position undo failed");
    CHECK_MESSAGE(session.GetRevision() == 3, "undo must advance revision exactly once");
    const auto undoneSnapshot = session.GetAuthoredSnapshot();
    CHECK_MESSAGE(undoneSnapshot.documentIdentity == originalSnapshot.documentIdentity,
                  "undo snapshot metadata incorrect");
    CHECK_MESSAGE(undoneSnapshot.revision == 3, "undo snapshot metadata incorrect");
    CHECK_MESSAGE(!undoneSnapshot.dirty, "undo snapshot metadata incorrect");
    CHECK_MESSAGE(YAML::Dump(session.Snapshot()) == originalDump, "undo failed to restore the exact authored document");
    CHECK_MESSAGE(!session.IsDirty(), "undo to the clean loaded document should clear dirty state");
    CHECK_MESSAGE(!session.UndoPosition(*light, 3), "second undo accepted without an edit");
    CHECK_MESSAGE(session.GetRevision() == 3, "unavailable undo changed document or revision");
    CHECK_MESSAGE(YAML::Dump(session.Snapshot()) == originalDump, "unavailable undo changed document or revision");

    const auto malformedPath = root / "malformed.yaml";
    WriteFile(malformedPath, "scene: [broken\n");
    CHECK_MESSAGE(!session.Open(malformedPath.string(), true), "malformed reload succeeded");
    CHECK_MESSAGE(session.GetRevision() == 3, "failed reload changed document or revision");
    CHECK_MESSAGE(YAML::Dump(session.Snapshot()) == originalDump, "failed reload changed document or revision");
    REQUIRE_MESSAGE(session.SetPosition(*light, 3, 12, 13, 14), "handle expired after failed reload");
    REQUIRE_MESSAGE(session.Open(scenePath.string(), true), "valid reload failed");
    CHECK_MESSAGE(session.GetRevision() == 5, "reload must advance revision once");
    CHECK_MESSAGE(session.GetAuthoredSnapshot().documentIdentity != originalSnapshot.documentIdentity,
                  "successful reload retained old document identity");
    CHECK_MESSAGE(!session.SetPosition(*light, 5, 20, 21, 22), "handle survived a successful reload");
    const auto fresh = session.GetObjectHandle("light");
    REQUIRE_MESSAGE(fresh.has_value(), "fresh handle missing after reload");
    REQUIRE_MESSAGE(session.SetPosition(*fresh, 5, 30, 31, 32), "fresh post-reload handle rejected");
    CHECK_MESSAGE(session.GetRevision() == 6, "post-reload edit revision incorrect");
    REQUIRE_MESSAGE(session.SetStrictMode(true), "existing authored edit failed");
    CHECK_MESSAGE(session.GetRevision() == 7, "shared session edit did not advance revision");
    CHECK_MESSAGE(!session.UndoPosition(*fresh, 7), "position undo survived a later unrelated edit");
    CHECK_MESSAGE(session.GetRevision() == 7, "rejected undo after another edit changed revision");
    REQUIRE_MESSAGE(session.Create("Replacement", true), "creating a new document failed");
    CHECK_MESSAGE(!session.SetPosition(*fresh, session.GetRevision(), 0, 0, 0), "handle survived document creation");
    CHECK_MESSAGE(ReadFile(scenePath) == source, "in-memory edit or undo wrote to disk");
}

TEST_CASE_FIXTURE(HistoryFixture, "Undo and redo step through every kind of edit")
{
    const std::string loadedDump = YAML::Dump(history.Snapshot());
    CHECK_MESSAGE(!history.CanUndo(), "fresh document has history");
    CHECK_MESSAGE(!history.CanRedo(), "fresh document has history");
    CHECK_MESSAGE(!history.Undo(), "undo succeeded with empty history");
    CHECK_MESSAGE(!history.Redo(), "redo succeeded with empty history");
    CHECK_MESSAGE(history.GetRevision() == 1, "rejected history step changed revision");
    REQUIRE_MESSAGE(history.AddObject("crate"), "add object failed");
    const std::string addedDump = YAML::Dump(history.Snapshot());
    REQUIRE_MESSAGE(history.SetStrictMode(true), "strict edit failed");
    const std::string strictDump = YAML::Dump(history.Snapshot());
    // One field typed one character at a time undoes as one step.
    REQUIRE_MESSAGE(history.SetPositionText("crate", 0, "1"), "first keystroke rejected");
    REQUIRE_MESSAGE(history.SetPositionText("crate", 0, "12"), "second keystroke rejected");
    CHECK_MESSAGE(history.GetUndoDepth() == 3, "typing into one field made more than one history entry");
    REQUIRE_MESSAGE(history.SetPositionText("crate", 1, "4"), "other axis rejected");
    CHECK_MESSAGE(history.GetUndoDepth() == 4, "a different field merged into the previous entry");
    // Leaving the field and coming back starts a new step.
    history.EndEditGroup();
    REQUIRE_MESSAGE(history.SetPositionText("crate", 1, "45"), "returning keystroke rejected");
    CHECK_MESSAGE(history.GetUndoDepth() == 5, "an edit after focus changed merged into the old step");
    REQUIRE_MESSAGE(history.Undo(), "undoing the returning edit failed");
    CHECK_MESSAGE(history.GetRevision() == 8, "history edits advanced revision incorrectly");

    REQUIRE_MESSAGE(history.Undo(), "undoing field edits failed");
    REQUIRE_MESSAGE(history.Undo(), "undoing field edits failed");
    CHECK_MESSAGE(YAML::Dump(history.Snapshot()) == strictDump, "undo did not restore the pre-typing document");
    REQUIRE_MESSAGE(history.Undo(), "undoing strict mode failed");
    CHECK_MESSAGE(YAML::Dump(history.Snapshot()) == addedDump, "undo did not restore strict mode");
    REQUIRE_MESSAGE(history.Undo(), "undoing add object failed");
    CHECK_MESSAGE(YAML::Dump(history.Snapshot()) == loadedDump,
                  "undo to the loaded document left changes or dirty state");
    CHECK_MESSAGE(!history.IsDirty(), "undo to the loaded document left changes or dirty state");
    CHECK_MESSAGE(!history.GetObjectHandle("crate"), "undone object still has a handle");
    CHECK_MESSAGE(history.GetRevision() == 12, "undo revision or redo depth incorrect");
    CHECK_MESSAGE(history.GetRedoDepth() == 5, "undo revision or redo depth incorrect");

    REQUIRE_MESSAGE(history.Redo(), "redo failed");
    REQUIRE_MESSAGE(history.Redo(), "redo failed");
    CHECK_MESSAGE(YAML::Dump(history.Snapshot()) == strictDump, "redo did not reapply edits");
    CHECK_MESSAGE(history.IsDirty(), "redo did not reapply edits");
    CHECK_MESSAGE(history.GetObjectHandle("crate").has_value(), "redone object has no handle");
    REQUIRE_MESSAGE(history.AddObject("barrel"), "edit after undo failed");
    CHECK_MESSAGE(!history.CanRedo(), "a new edit did not clear redo history");
    CHECK_MESSAGE(ReadFile(scenePath) == source, "history steps wrote to the original scene");
}

// Saving moves the clean state; undoing past it marks the scene dirty again.
TEST_CASE_FIXTURE(HistoryFixture, "Saving moves the clean state in history")
{
    REQUIRE(history.AddObject("crate"));
    REQUIRE(history.AddObject("barrel"));
    const auto savedPath = root / "history-saved.yaml";
    REQUIRE_MESSAGE(history.Save(savedPath.string()), "history save failed");
    CHECK_MESSAGE(!history.IsDirty(), "history save failed");
    CHECK_MESSAGE(history.CanUndo(), "save cleared undo history");
    REQUIRE_MESSAGE(history.Undo(), "undo past a save did not mark the scene dirty");
    CHECK_MESSAGE(history.IsDirty(), "undo past a save did not mark the scene dirty");
    REQUIRE_MESSAGE(history.Redo(), "redo back to the saved state stayed dirty");
    CHECK_MESSAGE(!history.IsDirty(), "redo back to the saved state stayed dirty");
}

// Revision-checked forms reject stale callers without changing anything.
TEST_CASE_FIXTURE(HistoryFixture, "Stale revisions and rejected previews leave history alone")
{
    REQUIRE(history.AddObject("crate"));
    REQUIRE(history.AddObject("barrel"));
    const uint64_t current = history.GetRevision();
    CHECK_MESSAGE(!history.Undo(current - 1), "stale revision undo accepted");
    CHECK_MESSAGE(history.GetRevision() == current, "rejected stale undo changed revision");
    REQUIRE_MESSAGE(history.Undo(current), "revision-checked undo or stale redo misbehaved");
    CHECK_MESSAGE(!history.Redo(current), "revision-checked undo or stale redo misbehaved");
    REQUIRE_MESSAGE(history.Redo(current + 1), "revision-checked redo failed");

    // A rejected preview leaves the document and history untouched.
    const std::string beforeRejectedStep = YAML::Dump(history.Snapshot());
    const uint64_t beforeRejectedRevision = history.GetRevision();
    CHECK_MESSAGE(!history.Undo([](const YAML::Node &, std::string &error)
    {
        error = "preview rejected";
        return false;
    }), "undo ignored a rejected preview");
    CHECK_MESSAGE(YAML::Dump(history.Snapshot()) == beforeRejectedStep, "rejected preview changed the document");
    CHECK_MESSAGE(history.GetRevision() == beforeRejectedRevision, "rejected preview changed the document");
    CHECK_MESSAGE(history.GetError() == "preview rejected", "rejected preview changed the document");
}

// Invalid field drafts block history steps, as they block other edits.
TEST_CASE_FIXTURE(HistoryFixture, "Invalid transform text blocks undo")
{
    REQUIRE(history.AddObject("crate"));
    REQUIRE(history.AddObject("barrel"));
    CHECK_MESSAGE(!history.SetPositionText("crate", 2, "abc"), "invalid draft accepted");
    CHECK_MESSAGE(!history.Undo(), "undo ran over an invalid transform draft");
    history.DiscardInvalidTransformDrafts("crate");
    REQUIRE_MESSAGE(history.Undo(), "undo failed after discarding the draft");
}

TEST_CASE_FIXTURE(HistoryFixture, "Rotation is typed like the other transform values")
{
    const auto rotation = [this] { return history.Snapshot()["scene"]["objects"][1]["transform"]["rotation"]; };
    const std::string before = YAML::Dump(history.Snapshot());
    CHECK_FALSE(rotation());
    CHECK_FALSE(history.SetRotationText("other", 1, "4x"));
    CHECK_MESSAGE(!history.SetPositionText("other", 1, "5x"), "invalid position accepted");
    REQUIRE(history.SetPositionText("other", 1, "9"));
    CHECK_MESSAGE(!history.Save(), "the wrong angle still waits");
    REQUIRE(history.SetRotationText("other", 1, "4"));
    REQUIRE(history.SetRotationText("other", 1, "45"));
    CHECK(rotation()["x"].as<double>() == 0.0);
    CHECK(rotation()["y"].as<double>() == 45.0);
    CHECK(history.GetUndoDepth() == 2);
    REQUIRE(history.SetRotation("other", 10, -20, 370));
    CHECK(rotation()["z"].as<double>() == 370.0);
    CHECK_FALSE(history.SetRotation("other", std::numeric_limits<double>::infinity(), 0, 0));
    CHECK_FALSE(history.SetRotation("missing", 0, 0, 0));
    for (int step = 0; step < 3; ++step)
    {
        REQUIRE(history.Undo());
    }
    CHECK(YAML::Dump(history.Snapshot()) == before);

    WriteFile(scenePath, "scene:\n  objects:\n    - name: other\n      transform: {rotation: {y: left}}\n");
    CHECK_MESSAGE(!history.Open(scenePath.string(), true), "a rotation that is no number was accepted");
    CHECK(YAML::Dump(history.Snapshot()) == before);
}

// Live position edits by name (from MCP): revision-checked, one undo step each, blocked by drafts.
TEST_CASE_FIXTURE(HistoryFixture, "Live position edits by name")
{
    REQUIRE(history.AddObject("crate"));
    REQUIRE(history.AddObject("barrel"));
    const auto crateX = [this]()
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
    REQUIRE_MESSAGE(history.SetPositionText("crate", 0, "7"), "field edit before live edit rejected");
    const uint64_t liveStart = history.GetRevision();
    const size_t liveDepth = history.GetUndoDepth();
    CHECK_MESSAGE(!history.SetPosition("crate", liveStart - 1, 1, 2, 3), "stale live edit accepted");
    CHECK_MESSAGE(!history.SetPosition("missing", liveStart, 1, 2, 3), "live edit of a missing object accepted");
    CHECK_MESSAGE(history.GetRevision() == liveStart, "rejected live edit changed revision");
    REQUIRE_MESSAGE(history.SetPosition("crate", liveStart, 1, 2, 3), "live edit failed");
    CHECK_MESSAGE(crateX() == 1, "live edit failed");
    CHECK_MESSAGE(history.GetRevision() == liveStart + 1, "live edit did not advance revision once");
    CHECK_MESSAGE(history.GetUndoDepth() == liveDepth + 1, "live edit merged into the typing step");
    REQUIRE_MESSAGE(history.Undo(), "undo did not restore the position before the live edit");
    CHECK_MESSAGE(crateX() == 7, "undo did not restore the position before the live edit");
    REQUIRE_MESSAGE(history.Redo(), "redo did not reapply the live edit");
    CHECK_MESSAGE(crateX() == 1, "redo did not reapply the live edit");
    CHECK_MESSAGE(!history.SetPositionText("crate", 2, "abc"), "invalid draft accepted");
    CHECK_MESSAGE(!history.SetPosition("crate", history.GetRevision(), 4, 5, 6), "live edit ran over an invalid draft");
    history.DiscardInvalidTransformDrafts("crate");
}

TEST_CASE_FIXTURE(HistoryFixture, "History is bounded, and opening a scene clears it")
{
    for (size_t i = 0; i < SceneSession::MaxHistory + 5; ++i)
    {
        REQUIRE_MESSAGE(history.SetStrictMode(i % 2 == 0), "bulk edit failed");
    }
    CHECK_MESSAGE(history.GetUndoDepth() == SceneSession::MaxHistory, "history exceeded its bound");
    REQUIRE_MESSAGE(history.Open(scenePath.string(), true), "reopen failed");
    CHECK_MESSAGE(!history.CanUndo(), "opening a document kept old history");
    CHECK_MESSAGE(!history.CanRedo(), "opening a document kept old history");
    CHECK_MESSAGE(ReadFile(scenePath) == source, "history steps wrote to the original scene");
}

TEST_CASE_FIXTURE(AuthoringFixture, "Components are validated, set and removed")
{
    YAML::Node render;
    render["shader"] = "./Basic.shader";
    render["model"] = "cube.obj";
    REQUIRE_MESSAGE(authoring.SetComponent("crate", res, "RenderComponent", render), "render component rejected");
    const auto crate = [&]() { return authoring.Snapshot()["scene"]["objects"][1]; };
    CHECK_MESSAGE(crate()["components"][0]["shader"].as<std::string>() == "Basic.shader", "shader path not normalized");
    YAML::Node missingModel;
    missingModel["model"] = "missing.obj";
    const uint64_t beforeAuthoringReject = authoring.GetRevision();
    CHECK_MESSAGE(!authoring.SetComponent("crate", res, "RenderComponent", missingModel), "missing model accepted");
    CHECK_MESSAGE(authoring.GetRevision() == beforeAuthoringReject, "rejected component edit advanced revision");
    CHECK_MESSAGE(!authoring.SetComponent("crate", res, "Unknown", render), "unknown component type accepted");
    YAML::Node lighting;
    lighting["shader"] = "Basic.shader";
    lighting["model"] = "cube.obj";
    lighting["light"] = "lamp";
    CHECK_MESSAGE(!authoring.SetComponent("crate", res, "Lighting", lighting), "Lighting added beside RenderComponent");
    REQUIRE_MESSAGE(authoring.RemoveComponent("crate", "RenderComponent"), "render component removal failed");
    CHECK_MESSAGE(!crate()["components"], "empty components sequence left behind");
    CHECK_MESSAGE(!authoring.RemoveComponent("crate", "RenderComponent"), "removing an absent component succeeded");
    REQUIRE_MESSAGE(authoring.SetComponent("crate", res, "Lighting", lighting), "Lighting rejected");
    lighting["light"] = "crate";
    CHECK_MESSAGE(!authoring.SetComponent("crate", res, "Lighting", lighting), "object accepted as its own light");
    CHECK_MESSAGE(!authoring.RemoveObject("lamp"), "deleted an object another object lights from");
    YAML::Node script;
    script["script"] = "scripts/crate.lua";
    script["speed"] = 2.5;
    REQUIRE_MESSAGE(authoring.SetComponent("crate", res, "LuaScript", script), "Lua script rejected");
    YAML::Node clearSpeed;
    clearSpeed["speed"] = YAML::Node();
    REQUIRE_MESSAGE(authoring.SetComponent("crate", res, "LuaScript", clearSpeed), "field removal rejected");
    CHECK_MESSAGE(!crate()["components"][1]["speed"], "null field did not remove only that field");
    CHECK_MESSAGE(crate()["components"][1]["script"], "null field did not remove only that field");
    CHECK_MESSAGE(!authoring.SetComponent("lamp", res, "LuaScript", script), "script name mismatch accepted");
    REQUIRE_MESSAGE(authoring.RemoveComponent("crate", "Lighting"), "Lighting removal failed");
}

TEST_CASE_FIXTURE(AuthoringFixture, "Deleting an object undoes as one step")
{
    const std::string beforeDelete = YAML::Dump(authoring.Snapshot());
    REQUIRE_MESSAGE(authoring.RemoveObject("lamp"), "object delete failed");
    CHECK_MESSAGE(!authoring.GetObjectHandle("lamp"), "object delete failed");
    REQUIRE_MESSAGE(authoring.Undo(), "undo did not restore the deleted object");
    CHECK_MESSAGE(YAML::Dump(authoring.Snapshot()) == beforeDelete, "undo did not restore the deleted object");
    CHECK_MESSAGE(authoring.GetObjectHandle("lamp"), "undo did not restore the deleted object");
}

TEST_CASE_FIXTURE(AuthoringFixture, "Renaming an object takes the objects it lights along, and undoes as one step")
{
    YAML::Node lighting;
    lighting["shader"] = "Basic.shader";
    lighting["model"] = "cube.obj";
    lighting["light"] = "lamp";
    REQUIRE(authoring.SetComponent("crate", res, "Lighting", lighting));
    const std::string before = YAML::Dump(authoring.Snapshot());
    const uint64_t revision = authoring.GetRevision();
    const size_t depth = authoring.GetUndoDepth();
    for (const std::string wrong : {"crate", "", "two words", "9lives", "a/b"})
    {
        CAPTURE(wrong);
        CHECK_FALSE(authoring.RenameObject("lamp", wrong));
        CHECK_FALSE(authoring.GetError().empty());
    }
    CHECK_FALSE(authoring.RenameObject("missing", "other"));
    CHECK_MESSAGE(authoring.RenameObject("lamp", "lamp"), "keeping the name is no mistake");
    CHECK(authoring.GetRevision() == revision);
    CHECK(authoring.GetUndoDepth() == depth);

    REQUIRE(authoring.RenameObject("lamp", "street_lamp"));
    CHECK(authoring.GetUndoDepth() == depth + 1);
    const auto objects = authoring.Snapshot()["scene"]["objects"];
    CHECK_MESSAGE(objects[0]["name"].as<std::string>() == "street_lamp", "the object must keep its place in the list");
    CHECK(objects[1]["components"][0]["light"].as<std::string>() == "street_lamp");
    CHECK_FALSE(authoring.GetObjectHandle("lamp"));
    CHECK(authoring.GetObjectHandle("street_lamp"));
    REQUIRE(authoring.Undo());
    CHECK(YAML::Dump(authoring.Snapshot()) == before);
    REQUIRE(authoring.Redo());
    CHECK(authoring.GetObjectHandle("street_lamp"));
}

TEST_CASE_FIXTURE(AuthoringFixture, "An object keeps the name of the script it runs")
{
    YAML::Node script;
    script["script"] = "scripts/crate.lua";
    REQUIRE(authoring.SetComponent("crate", res, "LuaScript", script));
    CHECK_FALSE(authoring.RenameObject("crate", "box"));
    CHECK(authoring.GetError() == doctest::Contains("crate.lua"));

    // A scene whose names don't match, which the game refuses to load, can be put right.
    WriteFile(scenePath, "scene:\n  objects:\n    - name: box\n      components: [{type: LuaScript, script: scripts/crate.lua}]\n");
    REQUIRE(authoring.Open(scenePath.string(), true));
    CHECK(authoring.RenameObject("box", "crate"));
}

// For external clients, such as the MCP server.
TEST_CASE_FIXTURE(AuthoringFixture, "Handles resolve only at the current revision")
{
    const auto lamp = authoring.GetObjectHandle("lamp");
    CHECK_MESSAGE(!authoring.ResolveForEdit(*lamp, authoring.GetRevision() - 1), "stale revision resolved");
    CHECK_MESSAGE(authoring.ResolveForEdit(*lamp, authoring.GetRevision()) == std::optional<std::string>("lamp"),
                  "current handle did not resolve");
    REQUIRE_MESSAGE(authoring.RemoveObject("lamp"), "deleted object's handle still resolves");
    CHECK_MESSAGE(!authoring.ResolveForEdit(*lamp, authoring.GetRevision()), "deleted object's handle still resolves");
    const auto authoredPath = root / "authored-new.yaml";
    CHECK_MESSAGE(authoring.CheckRevision(authoring.GetRevision()), "authored scene save failed");
    REQUIRE_MESSAGE(authoring.Save(authoredPath.string()), "authored scene save failed");
    SceneDocument reloaded;
    REQUIRE_MESSAGE(reloaded.Load(authoredPath.string()), "saved authored scene does not load");
}

TEST_CASE_FIXTURE(AuthoringFixture, "Screen effects can be added, tuned, reordered and removed, each with undo")
{
    fs::create_directories(resources / "shaders/effects");
    WriteFile(resources / "shaders/effects/Dim.shader", "uniform float amount = 0.5; // { min = 0, max = 1 }\n"
                                                        "uniform vec3 tint = vec3(1.0); // { }\n");
    WriteFile(resources / "shaders/effects/Lines.shader", "");
    const auto names = [&]()
    {
        std::string list;
        for (const auto &effect : authoring.GetEffects())
        {
            list += effect.name + (effect.enabled ? " " : "(off) ");
        }
        return list;
    };
    const auto set = [&](size_t index, const std::string &fields)
    {
        return authoring.SetEffect(res, index, YAML::Load(fields));
    };
    const std::string before = YAML::Dump(authoring.Snapshot());
    const size_t depth = authoring.GetUndoDepth();

    REQUIRE(authoring.AddEffect(res, "Dim"));
    REQUIRE(authoring.AddEffect(res, "Lines"));
    REQUIRE(authoring.AddEffect(res, "Dim"));
    CHECK(names() == "Dim Lines Dim ");
    REQUIRE(authoring.MoveEffect(0, 1));
    CHECK(names() == "Lines Dim Dim ");
    REQUIRE(set(2, "{enabled: false}"));
    CHECK(names() == "Lines Dim Dim(off) ");
    REQUIRE(authoring.MoveEffect(2, 0));
    CHECK(names() == "Dim(off) Lines Dim ");
    CHECK(authoring.GetUndoDepth() == depth + 6);

    // One drag of a slider is one step, and a step that changes nothing is none.
    for (const char *amount : {"{amount: 0.6}", "{amount: 0.7}", "{amount: 0.8}", "{amount: 0.8}"})
    {
        REQUIRE(set(2, amount));
    }
    CHECK(authoring.GetUndoDepth() == depth + 7);
    REQUIRE(set(2, "{tint.g: 0.25}"));
    CHECK(authoring.GetEffects()[2].settings == std::map<std::string, float>{{"amount", 0.8f}, {"tint.g", 0.25f}});
    REQUIRE(set(2, "{amount: ~}"));
    CHECK(authoring.GetEffects()[2].settings.count("amount") == 0);

    REQUIRE(authoring.RemoveEffect(1));
    CHECK(names() == "Dim(off) Dim ");
    while (authoring.GetUndoDepth() > depth)
    {
        REQUIRE(authoring.Undo());
    }
    CHECK_MESSAGE(YAML::Dump(authoring.Snapshot()) == before, "a scene without effects must not keep an empty list");
}

TEST_CASE_FIXTURE(AuthoringFixture, "Moving or removing one of many effects keeps every other one")
{
    fs::create_directories(resources / "shaders/effects");
    std::vector<std::string> start;
    for (const std::string name : {"A", "B", "C", "D", "E", "F"})
    {
        WriteFile(resources / "shaders/effects" / (name + ".shader"), "");
        REQUIRE(authoring.AddEffect(res, name));
        start.push_back(name);
        const auto names = [&]()
        {
            std::vector<std::string> list;
            for (const auto &effect : authoring.GetEffects())
            {
                list.push_back(effect.name);
            }
            return list;
        };
        for (size_t from = 0; from < start.size(); ++from)
        {
            CAPTURE(start.size());
            CAPTURE(from);
            auto expected = start;
            expected.erase(expected.begin() + from);
            REQUIRE(authoring.RemoveEffect(from));
            CHECK(names() == expected);
            REQUIRE(authoring.Undo());
            for (size_t to = 0; to < start.size(); ++to)
            {
                if (to == from)
                {
                    continue;
                }
                CAPTURE(to);
                auto moved = expected;
                moved.insert(moved.begin() + to, start[from]);
                REQUIRE(authoring.MoveEffect(from, to));
                CHECK(names() == moved);
                REQUIRE(authoring.Undo());
            }
        }
        CHECK(names() == start);
    }
}

TEST_CASE_FIXTURE(AuthoringFixture, "Wrong changes to effects are refused with a reason and leave the scene alone")
{
    fs::create_directories(resources / "shaders/effects");
    WriteFile(resources / "shaders/effects/Dim.shader", "uniform float amount = 0.5; // { min = 0, max = 1 }\n");
    REQUIRE(authoring.AddEffect(res, "Dim"));
    const std::string before = YAML::Dump(authoring.Snapshot());
    for (const std::string name : {"Missing", "", "../Basic"})
    {
        CAPTURE(name);
        CHECK_FALSE(authoring.AddEffect(res, name));
        CHECK(authoring.GetError() == doctest::Contains("There is no effect"));
    }
    CHECK_FALSE(authoring.SetEffect(res, 0, YAML::Load("{amuont: 1}")));
    CHECK(authoring.GetError() == "'Dim' has no setting 'amuont', only amount.");
    CHECK_FALSE(authoring.SetEffect(res, 0, YAML::Load("{amount: much}")));
    CHECK(authoring.GetError() == "'Dim.amount' must be a number.");
    CHECK_FALSE(authoring.SetEffect(res, 0, YAML::Load("{enabled: maybe}")));
    CHECK_FALSE(authoring.SetEffect(res, 0, YAML::Load("{effect: Other}")));
    CHECK_FALSE(authoring.SetEffect(res, 1, YAML::Load("{amount: 1}")));
    CHECK_FALSE(authoring.RemoveEffect(1));
    CHECK_FALSE(authoring.MoveEffect(0, 1));
    CHECK(YAML::Dump(authoring.Snapshot()) == before);
}

TEST_CASE_FIXTURE(AuthoringFixture, "A preset's effects go after the scene's own or replace them, in one undo step")
{
    fs::create_directories(resources / "shaders/effects/presets");
    WriteFile(resources / "shaders/effects/Dim.shader", "uniform float amount = 0.5; // { min = 0, max = 1 }\n");
    const auto write = [&](const std::string &id, const std::string &text)
    {
        WriteFile(resources / "shaders/effects/presets" / (id + ".yaml"), text);
    };
    write("Dark", "name: Very dark\nhint: Dim, twice\neffects:\n  - effect: Dim\n    amount: 0.06\n  - effect: Dim\n");
    write("Typo", "effects:\n  - effect: Dim\n    amuont: 1\n");
    write("Zbroken", "effects: [\n");
    const auto presets = EffectPreset::List(res);
    REQUIRE(presets.size() == 3);
    CHECK(presets[0].label == "Very dark");
    CHECK(presets[0].hint == "Dim, twice");
    CHECK(presets[1].label == "Typo");
    CHECK_FALSE(presets[2].hint.empty());

    REQUIRE(authoring.AddEffect(res, "Dim"));
    const std::string before = YAML::Dump(authoring.Snapshot());
    REQUIRE(authoring.UseEffectPreset(res, "Dark", false));
    CHECK(authoring.GetEffects().size() == 3);
    CHECK(YAML::Dump(authoring.Snapshot()) == doctest::Contains("amount: 0.06\n"));
    REQUIRE(authoring.Undo());
    CHECK(YAML::Dump(authoring.Snapshot()) == before);
    REQUIRE(authoring.UseEffectPreset(res, "Dark", true));
    CHECK(authoring.GetEffects().size() == 2);
    REQUIRE(authoring.Undo());
    CHECK(YAML::Dump(authoring.Snapshot()) == before);

    for (const std::string wrong : {"Missing", "", "../Dim", "Zbroken"})
    {
        CAPTURE(wrong);
        CHECK_FALSE(authoring.UseEffectPreset(res, wrong, true));
        CHECK_FALSE(authoring.GetError().empty());
    }
    CHECK_FALSE(authoring.UseEffectPreset(res, "Typo", true));
    CHECK(authoring.GetError() == "Preset Typo: 'Dim' has no setting 'amuont', only amount.");
    CHECK(YAML::Dump(authoring.Snapshot()) == before);
}

TEST_CASE_FIXTURE(AuthoringFixture, "The first change to a scene with environment.glow turns it into a bloom in the list")
{
    fs::create_directories(resources / "shaders/effects");
    WriteFile(resources / "shaders/effects/Bloom.shader", "uniform float strength = 1.0; // { min = 0, max = 4 }\n");
    WriteFile(scenePath, "environment: {exposure: 0.5, glow: {strength: 2, size: 0.2}}\nscene: {objects: []}\n");
    REQUIRE(authoring.Save((root / "other.yaml").string()));
    REQUIRE(authoring.Open(scenePath.string()));
    CHECK(authoring.GetEffects().size() == 1);
    REQUIRE(authoring.SetEffect(res, 0, YAML::Load("{strength: 3}")));

    const YAML::Node scene = authoring.Snapshot();
    CHECK_FALSE(scene["environment"]["glow"]);
    CHECK(scene["environment"]["exposure"].as<float>() == 0.5f);
    REQUIRE(scene["effects"].size() == 1);
    CHECK(scene["effects"][0]["effect"].as<std::string>() == "Bloom");
    CHECK(scene["effects"][0]["strength"].as<float>() == 3.0f);
    CHECK(scene["effects"][0]["size"].as<float>() == 0.2f);
    REQUIRE(authoring.Undo());
    CHECK(authoring.Snapshot()["environment"]["glow"]["strength"].as<float>() == 2.0f);
}

TEST_CASE_FIXTURE(AuthoringFixture, "The scene's light can be set and reset, each drag in one undo step")
{
    const auto set = [&](const std::string &path, const std::optional<std::string> &value)
    {
        return authoring.SetEnvironment(path, {{path, value}});
    };
    const auto light = [&]() { return authoring.Snapshot()["environment"]; };
    REQUIRE_FALSE(light());
    const std::string before = YAML::Dump(authoring.Snapshot());
    const size_t depth = authoring.GetUndoDepth();

    for (const char *exposure : {"0.8", "0.7", "0.6", "0.6"})
    {
        REQUIRE(set("exposure", exposure));
    }
    CHECK(authoring.GetUndoDepth() == depth + 1);
    REQUIRE(authoring.SetEnvironment("sun.height", {{"sun.direction.x", "0"}, {"sun.direction.y", "-1"}, {"sun.direction.z", "1"}}));
    REQUIRE(authoring.SetEnvironment("sun.height", {{"sun.direction.x", "0"}, {"sun.direction.y", "-2"}, {"sun.direction.z", "1"}}));
    REQUIRE(set("sun.color.g", "0.5"));
    CHECK(authoring.GetUndoDepth() == depth + 3);
    CHECK(light()["sun"]["direction"]["y"].as<double>() == -2.0);
    CHECK(light()["sun"]["color"]["g"].as<double>() == 0.5);

    // Taking out the last field of a map takes the map, so a scene that had no sun has none again.
    REQUIRE(set("sun.color.g", std::nullopt));
    CHECK_FALSE(light()["sun"]["color"]);
    REQUIRE(set("sun.direction", std::nullopt));
    CHECK_FALSE(light()["sun"]);
    REQUIRE(set("sun.shadows", std::nullopt));
    REQUIRE(set("exposure", std::nullopt));
    CHECK(YAML::Dump(authoring.Snapshot()) == before);

    while (authoring.GetUndoDepth() > depth)
    {
        REQUIRE(authoring.Undo());
    }
    CHECK(YAML::Dump(authoring.Snapshot()) == before);
}

TEST_CASE_FIXTURE(AuthoringFixture, "Wrong changes to the light are refused with a reason and leave the scene alone")
{
    REQUIRE(authoring.SetEnvironment("exposure", {{"exposure", "0.5"}}));
    const std::string before = YAML::Dump(authoring.Snapshot());
    CHECK_FALSE(authoring.SetEnvironment("exposure", {{"exposure", "-1"}}));
    CHECK(authoring.GetError() == "'exposure' must be a number, 0 or more.");
    CHECK_FALSE(authoring.SetEnvironment("moon", {{"moon.color.r", "1"}}));
    CHECK(authoring.GetError() == doctest::Contains("'environment' has no field 'moon'"));
    CHECK_FALSE(authoring.SetEnvironment("sun.direction", {{"sun.direction.x", "0"}}));
    CHECK(authoring.GetError() == "'sun.direction' must not be zero.");
    CHECK(YAML::Dump(authoring.Snapshot()) == before);
}

TEST_CASE_FIXTURE(AuthoringFixture, "The game's view is written into the scene, changed and taken out, each in one undo step")
{
    const std::string before = YAML::Dump(authoring.Snapshot());
    const size_t depth = authoring.GetUndoDepth();
    CHECK_FALSE(authoring.GetCamera());

    REQUIRE(authoring.SetCamera(SceneCamera{glm::vec3(0.123456f, 12.0f, 9.0f), 90.0f, -55.0f, 10.0f}));
    CHECK(authoring.GetUndoDepth() == depth + 1);
    const auto block = authoring.Snapshot()["camera"];
    CHECK(block["position"]["x"].as<std::string>() == "0.12");
    CHECK(block["viewHeight"].as<double>() == 10.0);
    CHECK_MESSAGE(!block["fov"], "a view without perspective has no field of view");
    REQUIRE(authoring.GetCamera());
    CHECK(authoring.GetCamera()->pitch == -55.0f);

    REQUIRE(authoring.SetCamera(SceneCamera{}));
    CHECK_FALSE(authoring.Snapshot()["camera"]["viewHeight"]);
    CHECK(authoring.Snapshot()["camera"]["fov"].as<double>() == 45.0);

    REQUIRE(authoring.SetCamera(std::nullopt));
    CHECK(YAML::Dump(authoring.Snapshot()) == before);
    REQUIRE(authoring.Undo());
    CHECK(authoring.GetCamera());
}

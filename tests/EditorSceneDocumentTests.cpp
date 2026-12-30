/** @file EditorSceneDocumentTests.cpp Authored scene persistence tests. */
#include "editor/SceneDocument.h"
#include "editor/SceneSession.h"
#include "support/TestFiles.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <limits>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace
{
    /// The VaporQube scene shipped with the engine, and a temporary folder to save into.
    struct SceneFilesFixture
    {
        TemporaryDirectory directory{"imhotep-scene-test"};
        const fs::path &root = directory.Path();
        const std::string resources = (fs::path(IMHOTEP_SOURCE_DIR) / "res").string();
        const fs::path source = fs::path(resources) / "games/vaporqube/scenes/Scene.yaml";
        const fs::path output = root / "saved.yaml";
        const fs::path authoredCopy = root / "authored.yaml";
    };

    /// The first VaporQube objects, built through editor commands, saved and reopened.
    struct AuthoredSceneFixture : SceneFilesFixture
    {
        SceneSession created;

        AuthoredSceneFixture()
        {
            REQUIRE_MESSAGE(created.Create("AuthoredVaporQube"), "new scene failed");
            CHECK_MESSAGE(created.IsDirty(), "new scene was not unsaved");
            CHECK_MESSAGE(created.GetPath().empty(), "new scene was not unsaved");
            CHECK_MESSAGE(!created.Save(), "new scene saved without a destination");
            REQUIRE_MESSAGE(created.AddObject("light"), "named light creation failed");
            REQUIRE_MESSAGE(created.SetPositionText("light", 1, "38"), "unsaved scene position editing failed");
            REQUIRE_MESSAGE(created.AssignRenderComponent("light", resources, "Basic.shader", "cube.obj"),
                            "light resource assignment failed");
            REQUIRE_MESSAGE(created.AddObject("GameGrid"), "grid creation failed");
            REQUIRE_MESSAGE(created.AssignLuaScript("GameGrid", resources, "games/vaporqube/scripts/GameGrid.lua", "OutlinedCube.shader", "cube.obj"),
                            "grid Lua assignment failed");
            REQUIRE_MESSAGE(created.Save(authoredCopy.string()), "authored scene save failed");
            REQUIRE_MESSAGE(created.Open(authoredCopy.string()), "authored scene reopen failed");
        }
    };

    /// Every authored field of the VaporQube scene, recreated through editor commands.
    struct RecreatedSceneFixture : SceneFilesFixture
    {
        const YAML::Node reference = YAML::LoadFile(source.string());
        SceneSession recreated;

        RecreatedSceneFixture()
        {
            REQUIRE_MESSAGE(recreated.Create(reference["name"].as<std::string>()), "Tetris New failed");
            std::vector<std::string> shared;
            for (const auto &script : reference["scripts"]) shared.push_back(script.as<std::string>());
            REQUIRE_MESSAGE(recreated.SetModules(resources, shared), "Tetris modules failed");
            REQUIRE_MESSAGE(recreated.SetCapability("ui", true), "Tetris capabilities failed");
            REQUIRE_MESSAGE(recreated.SetCapability("input", true), "Tetris capabilities failed");
            for (const auto &object : reference["scene"]["objects"])
            {
                const auto name = object["name"].as<std::string>();
                REQUIRE_MESSAGE(recreated.AddObject(name), "Tetris object failed");
                const auto transform = object["transform"];
                const char *axes[] = {"x", "y", "z"};
                for (size_t axis = 0; transform && axis < 3; ++axis)
                {
                    if (transform["pos"])
                        REQUIRE_MESSAGE(recreated.SetPositionText(name, axis, transform["pos"][axes[axis]].as<std::string>()),
                                        "Tetris position failed");
                    if (transform["scale"])
                        REQUIRE_MESSAGE(recreated.SetScaleText(name, axis, transform["scale"][axes[axis]].as<std::string>()),
                                        "Tetris scale failed");
                }
                for (const auto &component : object["components"])
                {
                    if (component["type"].as<std::string>() == "RenderComponent")
                        REQUIRE_MESSAGE(recreated.AssignRenderComponent(name, resources, component["shader"].as<std::string>(), component["model"].as<std::string>()),
                                        "Tetris mesh failed");
                    else
                        REQUIRE_MESSAGE(recreated.AssignLuaScript(name, resources, component["script"].as<std::string>(), component["shader"].as<std::string>(""), component["model"].as<std::string>("")),
                                        "Tetris script failed");
                    if (name == "FlyingProps")
                        for (const auto &field : component)
                            if (field.first.as<std::string>() != "type" && field.first.as<std::string>() != "script")
                                REQUIRE_MESSAGE(recreated.SetScriptField(name, resources, field.first.as<std::string>(), field.second.as<std::string>()),
                                                "FlyingProps field failed");
                }
            }
            REQUIRE_MESSAGE(recreated.Save(authoredCopy.string()), "Tetris save/reopen failed");
            REQUIRE_MESSAGE(recreated.Open(authoredCopy.string()), "Tetris save/reopen failed");
        }
    };
}

TEST_CASE_FIXTURE(SceneFilesFixture, "Saving a document changes only the edited position")
{
    SceneDocument document;
    CHECK_MESSAGE(!document.Save((root / "empty.yaml").string()), "unloaded save accepted");
    REQUIRE_MESSAGE(document.Load(source.string()), "VaporQube scene failed to load");
    CHECK_MESSAGE(!document.IsDirty(), "newly loaded scene is dirty");
    REQUIRE_MESSAGE(document.SetPosition("light", 2, 40, -3), "position edit failed");
    CHECK_MESSAGE(document.IsDirty(), "edit did not mark dirty");
    REQUIRE_MESSAGE(document.Save(output.string()), "save failed");
    CHECK_MESSAGE(!document.IsDirty(), "save did not clear dirty");
    YAML::Node expected = YAML::LoadFile(source.string());
    expected["scene"]["objects"][0]["transform"]["pos"]["x"] = 2.0;
    expected["scene"]["objects"][0]["transform"]["pos"]["y"] = 40.0;
    expected["scene"]["objects"][0]["transform"]["pos"]["z"] = -3.0;
    CHECK_MESSAGE(YAML::Dump(expected) == YAML::Dump(YAML::LoadFile(output.string())),
                  "save changed unrelated scene fields");
    REQUIRE_MESSAGE(document.Load(output.string()), "saved scene cannot reopen");
    CHECK_MESSAGE(!document.SetPosition("missing", 0, 0, 0), "unknown object accepted");
    CHECK_MESSAGE(!document.SetPosition("light", std::numeric_limits<double>::infinity(), 0, 0),
                  "nonfinite position accepted");
    CHECK_MESSAGE(!document.IsDirty(), "rejected edit dirtied scene");
}

TEST_CASE_FIXTURE(SceneFilesFixture, "Saving any shipped scene keeps the lines that weren't edited")
{
    size_t scenes = 0;
    for (const auto &entry : fs::recursive_directory_iterator(resources))
    {
        if (entry.path().extension() != ".yaml" || entry.path().string().find("scenes") == std::string::npos)
        {
            continue;
        }
        ++scenes;
        CAPTURE(entry.path().string());
        const std::string before = ReadFile(entry.path());
        fs::copy_file(entry.path(), authoredCopy, fs::copy_options::overwrite_existing);
        SceneSession session;
        REQUIRE(session.Open(authoredCopy.string()));
        REQUIRE(session.Save());
        CHECK_MESSAGE(ReadFile(authoredCopy) == before, "a save without edits changed the file");

        // An added object, once undone, leaves no trace. While it is there, it is the only difference.
        REQUIRE(session.AddObject("AddedByTest"));
        REQUIRE(session.Save());
        std::string added = ReadFile(authoredCopy);
        const auto place = added.find("    - name: AddedByTest\n");
        REQUIRE(place != std::string::npos);
        const std::string object = "    - name: AddedByTest\n      transform:\n        pos: { x: 0, y: 0, z: 0 }\n";
        CHECK(added.substr(place, object.size()) == object);
        added.erase(place, object.size());
        CHECK_MESSAGE((added == before || added == before + "\n"), "adding an object changed other lines");
        REQUIRE(session.Undo());
        REQUIRE(session.Save());
        CHECK_MESSAGE(ReadFile(authoredCopy) == before, "undoing an added object left something behind");

        // Remove, save, undo and save again: comments come back too.
        const auto objects = session.Snapshot()["scene"]["objects"];
        const auto last = objects[objects.size() - 1]["name"].as<std::string>();
        REQUIRE(session.RemoveObject(last));
        REQUIRE(session.Save());
        CHECK(ReadFile(authoredCopy) != before);
        REQUIRE(session.Undo());
        REQUIRE(session.Save());
        CHECK_MESSAGE(ReadFile(authoredCopy) == before, "undoing a removal after a save lost something");
    }
    CHECK_MESSAGE(scenes >= 10, "no scenes were tested");
}

TEST_CASE_FIXTURE(SceneFilesFixture, "Moving an object rewrites only the numbers that differ")
{
    WriteFile(authoredCopy, "scene:\n  objects:\n    # The door\n    - name: door\n      transform:\n"
                            "        pos: { x: 1.0, y: 2.0, z: 3.0 }   # on its hinge\n");
    SceneSession session;
    REQUIRE(session.Open(authoredCopy.string()));
    REQUIRE(session.SetPositionText("door", 1, "2.5"));
    REQUIRE(session.Save());
    CHECK(ReadFile(authoredCopy) == "scene:\n  objects:\n    # The door\n    - name: door\n      transform:\n"
                                    "        pos: { x: 1.0, y: 2.5, z: 3.0 }   # on its hinge\n");
}

TEST_CASE_FIXTURE(SceneFilesFixture, "A failed load or save keeps the document and the file on disk")
{
    SceneDocument document;
    REQUIRE_MESSAGE(document.Load(source.string()), "VaporQube scene failed to load");
    REQUIRE_MESSAGE(document.Save(output.string()), "save failed");
    const auto saved = YAML::Dump(YAML::LoadFile(output.string()));
    REQUIRE_MESSAGE(document.SetPosition("light", 5, 6, 7), "second edit failed");
    WriteFile(root / "invalid.yaml", "scene: [broken");
    CHECK_MESSAGE(!document.Load((root / "invalid.yaml").string()), "malformed YAML accepted");
    CHECK_MESSAGE(document.IsDirty(), "failed load discarded dirty state");
    CHECK_MESSAGE(!document.Save((root / "missing-parent/out.yaml").string()), "invalid destination accepted");
    CHECK_MESSAGE(document.IsDirty(), "failed save discarded dirty state");
    fs::create_directory(output.string() + ".imhotep-save");
    CHECK_MESSAGE(!document.Save(output.string()), "reserved destination accepted");
    CHECK_MESSAGE(saved == YAML::Dump(YAML::LoadFile(output.string())), "failed save damaged existing file");
    fs::remove(output.string() + ".imhotep-save");
    REQUIRE_MESSAGE(document.Save(output.string()), "save after recovery failed");
    CHECK_MESSAGE(YAML::LoadFile(output.string())["scene"]["objects"][0]["transform"]["pos"]["x"].as<int>() == 5,
                  "failed load replaced document");

    fs::create_directory(root / "destination-directory");
    CHECK_MESSAGE(!document.Save((root / "destination-directory").string()), "directory replaced as scene");
    CHECK_MESSAGE(!fs::exists((root / "destination-directory").string() + ".imhotep-save"),
                  "failed replacement left reservation behind");
}

TEST_CASE_FIXTURE(SceneFilesFixture, "Unknown fields and components survive a save")
{
    SceneDocument document;
    WriteFile(root / "custom.yaml", "custom: keep\nscene:\n  objects:\n    - name: object\n      transform:\n        pos: {x: 0, y: 0, z: 0, custom: keep}\n      components: [{type: FutureComponent, value: keep}]\n");
    REQUIRE_MESSAGE(document.Load((root / "custom.yaml").string()), "custom scene rejected");
    REQUIRE_MESSAGE(document.SetPosition("object", 1, 2, 3), "custom position edit failed");
    REQUIRE_MESSAGE(document.Save(output.string()), "custom save failed");
    const auto custom = YAML::LoadFile(output.string());
    CHECK_MESSAGE(custom["custom"].as<std::string>() == "keep", "unknown fields lost");
    CHECK_MESSAGE(custom["scene"]["objects"][0]["transform"]["pos"]["custom"].as<std::string>() == "keep",
                  "unknown fields lost");
    CHECK_MESSAGE(custom["scene"]["objects"][0]["components"][0]["type"].as<std::string>() == "FutureComponent",
                  "unknown component lost");
}

TEST_CASE_FIXTURE(SceneFilesFixture, "Malformed scenes are rejected")
{
    SceneDocument document;
    WriteFile(root / "duplicate.yaml", "scene: {objects: [{name: duplicate}, {name: duplicate}]}\n");
    CHECK_MESSAGE(!document.Load((root / "duplicate.yaml").string()), "ambiguous object names accepted");
    WriteFile(root / "components-not-sequence.yaml", "scene: {objects: [{name: broken, components: {type: RenderComponent}}]}\n");
    CHECK_MESSAGE(!document.Load((root / "components-not-sequence.yaml").string()), "non-sequence components accepted");
    WriteFile(root / "component-no-type.yaml", "scene: {objects: [{name: broken, components: [{shader: Basic.shader}]}]}\n");
    CHECK_MESSAGE(!document.Load((root / "component-no-type.yaml").string()), "component without scalar type accepted");
    WriteFile(root / "component-nonscalar-type.yaml", "scene: {objects: [{name: broken, components: [{type: [RenderComponent]}]}]}\n");
    CHECK_MESSAGE(!document.Load((root / "component-nonscalar-type.yaml").string()),
                  "component with non-scalar type accepted");
    WriteFile(root / "component-not-map.yaml", "scene: {objects: [{name: broken, components: [RenderComponent]}]}\n");
    CHECK_MESSAGE(!document.Load((root / "component-not-map.yaml").string()), "non-map component accepted");
    WriteFile(root / "components-optional.yaml", "scene: {objects: [{name: omitted}, {name: empty, components: []}]}\n");
    REQUIRE_MESSAGE(document.Load((root / "components-optional.yaml").string()),
                    "missing or empty components were rejected");
}

TEST_CASE_FIXTURE(SceneFilesFixture, "A failed open or Save As keeps the session and its edits")
{
    SceneSession session;
    REQUIRE_MESSAGE(session.Open(source.string()), "session open failed");
    const auto originalPath = session.GetPath();
    REQUIRE_MESSAGE(session.SetPosition("light", 8, 9, 10), "session edit failed");
    CHECK_MESSAGE(!session.Open(source.string()), "dirty switch was not guarded");
    WriteFile(root / "invalid.yaml", "scene: [broken");
    CHECK_MESSAGE(!session.Open((root / "invalid.yaml").string(), true), "discard should not accept a broken file");
    CHECK_MESSAGE(session.IsDirty(), "failed open changed session");
    CHECK_MESSAGE(session.GetPath() == originalPath, "failed open changed session");
    bool prepared = false;
    CHECK_MESSAGE(!session.Open(source.string(), true, [&](const YAML::Node &, std::string &error)
    {
        prepared = true;
        error = "missing preview resource";
        return false;
    }), "failed preview committed document");
    CHECK_MESSAGE(prepared, "failed preview lost document state");
    CHECK_MESSAGE(session.IsDirty(), "failed preview lost document state");
    CHECK_MESSAGE(session.GetPath() == originalPath, "failed preview lost document state");
    CHECK_MESSAGE(session.Snapshot()["scene"]["objects"][0]["transform"]["pos"]["x"].as<int>() == 8,
                  "failed switch lost edits");
    CHECK_MESSAGE(!session.Save((root / "missing-parent/other.yaml").string()), "failed Save As reported success");
    CHECK_MESSAGE(session.GetPath() == originalPath, "failed Save As changed current path");
    CHECK_MESSAGE(session.IsDirty(), "failed Save As changed current path");
}

TEST_CASE_FIXTURE(SceneFilesFixture, "Save As, Save and reopen")
{
    SceneSession session;
    REQUIRE_MESSAGE(session.Open(source.string()), "session open failed");
    REQUIRE_MESSAGE(session.SetPosition("light", 8, 9, 10), "session edit failed");
    REQUIRE_MESSAGE(session.Save(output.string()), "Save As failed");
    CHECK_MESSAGE(session.GetPath() == output.string(), "Save As did not establish clean path");
    CHECK_MESSAGE(!session.IsDirty(), "Save As did not establish clean path");
    auto snapshot = session.Snapshot();
    snapshot["scene"]["objects"][0]["name"] = "external mutation";
    CHECK_MESSAGE(session.Snapshot()["scene"]["objects"][0]["name"].as<std::string>() == "light",
                  "snapshot mutated document");
    REQUIRE_MESSAGE(session.SetPosition("light", 8, 9, 10), "unchanged position dirtied scene");
    CHECK_MESSAGE(!session.IsDirty(), "unchanged position dirtied scene");
    REQUIRE_MESSAGE(session.SetPosition("light", 11, 12, 13), "edit after Save As failed");
    REQUIRE_MESSAGE(session.Save(), "Save current path failed");
    REQUIRE_MESSAGE(session.Open(output.string()), "saved session cannot reopen");
    CHECK_MESSAGE(session.Snapshot()["scene"]["objects"].size() == 5, "runtime objects appeared in authored save");
    CHECK_MESSAGE(session.Snapshot()["scene"]["objects"][0]["transform"]["pos"]["x"].as<int>() == 11,
                  "reopened session lost edit");
}

TEST_CASE_FIXTURE(SceneFilesFixture, "A drag of an object is one undo step, and going nowhere is none")
{
    using Values = std::array<double, 3>;
    SceneSession session;
    REQUIRE(session.Open(source.string()));
    const Values start = session.GetTransform("light", "pos");
    CHECK(start == Values{9, 24, -14});
    CHECK_MESSAGE((session.GetTransform("light", "rotation") == Values{0, 0, 0}), "the scene says nothing about it");
    CHECK(session.GetTransform("missing", "scale") == Values{1, 1, 1});

    REQUIRE(session.SetTransform("light", "pos", start));
    CHECK_FALSE(session.IsDirty());
    CHECK(session.GetUndoDepth() == 0);
    for (const double x : {9.5, 10.25, 11.0})
    {
        REQUIRE(session.SetTransform("light", "pos", {x, 24, -14}));
    }
    CHECK(session.GetUndoDepth() == 1);
    session.EndEditGroup();
    REQUIRE(session.SetTransform("light", "pos", {12, 24, -14}));
    REQUIRE(session.SetTransform("light", "rotation", {0, 45, 0}));
    CHECK(session.GetUndoDepth() == 3);
    CHECK(session.GetTransform("light", "rotation") == Values{0, 45, 0});
    REQUIRE(session.Undo());
    REQUIRE(session.Undo());
    CHECK(session.GetTransform("light", "pos") == Values{11, 24, -14});
    REQUIRE(session.Undo());
    CHECK(session.GetTransform("light", "pos") == start);
    CHECK_FALSE(session.SetTransform("missing", "pos", {1, 2, 3}));
}

TEST_CASE_FIXTURE(SceneFilesFixture, "Invalid transform text blocks saving until it is fixed or discarded")
{
    SceneSession session;
    REQUIRE_MESSAGE(session.Open(source.string()), "session open failed");
    REQUIRE_MESSAGE(session.SetPosition("light", 11, 12, 13), "session edit failed");
    REQUIRE_MESSAGE(session.Save(output.string()), "Save As failed");
    CHECK_MESSAGE(!session.SetPosition("light", std::numeric_limits<double>::max(), 0, 0),
                  "engine-incompatible float overflow accepted");
    WriteFile(root / "bad-transform.yaml", "scene: {objects: [{name: broken, transform: {pos: {x: invalid}}}]}\n");
    CHECK_MESSAGE(!session.Open((root / "bad-transform.yaml").string()), "invalid numeric transform accepted");
    CHECK_MESSAGE(!session.SetPositionText("light", 0, "-"), "invalid position draft accepted");
    REQUIRE_MESSAGE(session.SetPositionText("light", 1, "12.125"), "valid neighboring draft rejected");
    CHECK_MESSAGE(!session.Save(), "focus change allowed an invalid draft to save");
    CHECK_MESSAGE(!session.Open(source.string()), "invalid draft allowed unconfirmed switch");
    REQUIRE_MESSAGE(session.SetPositionText("light", 0, "11"), "corrected draft rejected");
    REQUIRE_MESSAGE(session.Save(), "corrected draft did not allow save");
    CHECK_MESSAGE(!session.SetPositionText("light", 2, "   "), "whitespace draft accepted");
    session.DiscardInvalidTransformDrafts("light");
    CHECK_MESSAGE(!session.IsDirty(), "discarding rejected draft dirtied saved document");
    const auto yBefore = session.Snapshot()["scene"]["objects"][0]["transform"]["pos"]["y"].as<double>();
    REQUIRE_MESSAGE(session.SetPositionText("light", 0, "1.23456789"), "precise text rejected");
    CHECK_MESSAGE(session.Snapshot()["scene"]["objects"][0]["transform"]["pos"]["y"].as<double>() == yBefore,
                  "editing X changed Y");
}

TEST_CASE_FIXTURE(AuthoredSceneFixture, "An authored scene saves and reopens")
{
    const auto built = created.Snapshot();
    CHECK_MESSAGE(built["scene"]["objects"].size() == 2, "authored object count incorrect");
    CHECK_MESSAGE(built["scene"]["objects"][0]["components"][0]["shader"].as<std::string>() == "Basic.shader",
                  "render reference changed");
    CHECK_MESSAGE(built["scene"]["objects"][1]["components"][0]["script"].as<std::string>() == "games/vaporqube/scripts/GameGrid.lua",
                  "Lua path changed");
    CHECK_MESSAGE(built["scene"]["objects"][1]["components"][0]["model"].as<std::string>() == "cube.obj",
                  "Lua property lost");
}

TEST_CASE_FIXTURE(AuthoredSceneFixture, "Rejected authoring commands change nothing")
{
    const auto beforeRejected = YAML::Dump(created.Snapshot());
    CHECK_MESSAGE(!created.AddObject("GameGrid"), "duplicate name accepted");
    CHECK_MESSAGE(!created.AddObject("bad/name"), "invalid object name accepted");
    CHECK_MESSAGE(!created.AssignLuaScript("light", resources, "games/vaporqube/scripts/GameGrid.lua", "", ""),
                  "Lua name mismatch accepted");
    CHECK_MESSAGE(!created.AssignLuaScript("GameGrid", resources, "missing/GameGrid.lua", "", ""),
                  "missing Lua accepted");
    CHECK_MESSAGE(!created.AssignRenderComponent("light", resources, "../shaders/Basic.shader", "../missing.obj"),
                  "missing resource accepted");
    CHECK_MESSAGE(!created.AssignRenderComponent("light", resources, (fs::path(resources) / "shaders/Basic.shader").string(), "cube.obj"),
                  "absolute resource path accepted");
    CHECK_MESSAGE(!created.AddObject("rejected", [](const YAML::Node &, std::string &error)
    {
        error = "preview rejected";
        return false;
    }), "failed preview committed new object");
    CHECK_MESSAGE(YAML::Dump(created.Snapshot()) == beforeRejected, "rejected operation changed clean scene");
    CHECK_MESSAGE(!created.IsDirty(), "rejected operation changed clean scene");
    REQUIRE_MESSAGE(created.AssignLuaScript("GameGrid", resources, "games/vaporqube/scripts/GameGrid.lua", "", ""),
                    "unchanged Lua assignment failed");
    CHECK_MESSAGE(!created.IsDirty(), "unchanged Lua assignment dirtied scene");
}

TEST_CASE_FIXTURE(AuthoredSceneFixture, "New asks before it discards edits")
{
    REQUIRE_MESSAGE(created.SetPosition("light", 1, 2, 3), "edit before new scene guard failed");
    CHECK_MESSAGE(!created.Create("Replacement"), "New discarded dirty edits without explicit choice");
    CHECK_MESSAGE(!created.Create("invalid name", true), "invalid New accepted");
    CHECK_MESSAGE(created.GetPath() == authoredCopy.string(), "failed New lost old path or dirty state");
    CHECK_MESSAGE(created.IsDirty(), "failed New lost old path or dirty state");
    CHECK_MESSAGE(!created.Create("Replacement", true, [](const YAML::Node &, std::string &error)
    {
        error = "preview rejected";
        return false;
    }), "failed New preview committed");
    CHECK_MESSAGE(created.GetPath() == authoredCopy.string(), "failed New preview lost edits");
    CHECK_MESSAGE(created.IsDirty(), "failed New preview lost edits");
    REQUIRE_MESSAGE(created.Create("Replacement", true), "explicit discard and New failed");
    CHECK_MESSAGE(created.Snapshot()["scene"]["objects"].size() == 0, "New retained old objects/path");
    CHECK_MESSAGE(created.GetPath().empty(), "New retained old objects/path");
}

TEST_CASE_FIXTURE(AuthoredSceneFixture, "Reassigning a component keeps custom properties and its neighbors")
{
    WriteFile(root / "extended.yaml", "scene: {objects: [{name: light, custom: keep, components: [{type: RenderComponent, shader: Basic.shader, model: cube.obj, custom: keep}, {type: FutureComponent, custom: keep}]}]}\n");
    REQUIRE_MESSAGE(created.Open((root / "extended.yaml").string(), true), "extended scene open failed");
    REQUIRE_MESSAGE(created.AssignRenderComponent("light", resources, "Lighting.shader", "cube.obj"),
                    "resource reassignment failed");
    const auto extended = created.Snapshot()["scene"]["objects"][0];
    CHECK_MESSAGE(extended["custom"].as<std::string>() == "keep", "assignment discarded unknown fields");
    CHECK_MESSAGE(extended["components"][0]["custom"].as<std::string>() == "keep",
                  "assignment discarded unknown fields");
    CHECK_MESSAGE(extended["components"][1]["custom"].as<std::string>() == "keep",
                  "assignment discarded unknown fields");
}

TEST_CASE_FIXTURE(AuthoredSceneFixture, "Render and Lua components on one object stay independent")
{
    REQUIRE_MESSAGE(created.AssignRenderComponent("GameGrid", resources, "Basic.shader", "cube.obj"),
                    "mixed render assignment failed");
    REQUIRE_MESSAGE(created.AssignLuaScript("GameGrid", resources, "games/vaporqube/scripts/GameGrid.lua", "OutlinedCube.shader", "cube.obj"),
                    "mixed Lua assignment failed");
    const auto mixed = created.Snapshot()["scene"]["objects"][1]["components"];
    CHECK_MESSAGE(mixed[0]["type"].as<std::string>() == "LuaScript", "render assignment overwrote Lua properties");
    CHECK_MESSAGE(mixed[0]["shader"].as<std::string>() == "OutlinedCube.shader",
                  "render assignment overwrote Lua properties");
    CHECK_MESSAGE(mixed[1]["type"].as<std::string>() == "RenderComponent",
                  "Lua assignment overwrote render references");
    CHECK_MESSAGE(mixed[1]["shader"].as<std::string>() == "Basic.shader", "Lua assignment overwrote render references");
    CHECK_MESSAGE(!created.AssignRenderComponent("light", "", "Basic.shader", "cube.obj"),
                  "empty resource root accepted");
}

TEST_CASE_FIXTURE(AuthoredSceneFixture, "Modules, capabilities and strict mode")
{
    std::vector<std::string> modules = {"games/vaporqube/scripts/GameConstants.lua", "games/vaporqube/scripts/GameInput.lua"};
    REQUIRE_MESSAGE(created.SetModules(resources, modules), "module assignment failed");
    REQUIRE_MESSAGE(created.SetCapability("ui", true), "capabilities failed");
    REQUIRE_MESSAGE(created.SetCapability("input", true), "capabilities failed");
    REQUIRE_MESSAGE(created.SetStrictMode(true), "strict mode failed");
    REQUIRE_MESSAGE(created.Save(authoredCopy.string()), "module roundtrip failed");
    REQUIRE_MESSAGE(created.Open(authoredCopy.string()), "module roundtrip failed");
    CHECK_MESSAGE(created.Snapshot()["scripts"][1].as<std::string>() == modules[1], "module order changed");
    CHECK_MESSAGE(created.Snapshot()["strict"].as<bool>(), "configuration lost");
    CHECK_MESSAGE(created.Snapshot()["capabilities"]["ui"].as<bool>(), "configuration lost");
    const auto configured = YAML::Dump(created.Snapshot());
    REQUIRE_MESSAGE(created.SetModules(resources, modules), "module no-op dirtied scene");
    CHECK_MESSAGE(!created.IsDirty(), "module no-op dirtied scene");
    CHECK_MESSAGE(!created.SetModules(resources, {modules[0], modules[0]}), "duplicate module accepted");
    CHECK_MESSAGE(!created.SetModules(resources, {"missing.lua"}), "missing module accepted");
    CHECK_MESSAGE(!created.SetCapability("unknown", true), "unknown capability accepted");
    CHECK_MESSAGE(YAML::Dump(created.Snapshot()) == configured, "rejected module edit changed scene");
    CHECK_MESSAGE(!created.IsDirty(), "rejected module edit changed scene");
    std::reverse(modules.begin(), modules.end());
    REQUIRE_MESSAGE(created.SetModules(resources, modules), "module reorder failed");
    CHECK_MESSAGE(created.IsDirty(), "module reorder failed");
}

TEST_CASE_FIXTURE(RecreatedSceneFixture, "The VaporQube scene can be recreated through editor commands")
{
    const auto complete = recreated.Snapshot();
    CHECK_MESSAGE(complete["scene"]["objects"].size() == reference["scene"]["objects"].size(),
                  "runtime objects entered authored scene");
    CHECK_MESSAGE(complete["scene"]["objects"][0]["transform"]["scale"]["x"].as<double>() ==
                      reference["scene"]["objects"][0]["transform"]["scale"]["x"].as<double>(),
                  "light scale lost");
    for (size_t index = 0; index < reference["scene"]["objects"].size(); ++index)
    {
        const auto expected = reference["scene"]["objects"][index];
        const auto actual = complete["scene"]["objects"][index];
        CHECK_MESSAGE(actual["name"].as<std::string>() == expected["name"].as<std::string>(),
                      "object identity/order changed");
        for (const auto *field : {"type", "script", "shader", "model"})
        {
            const auto expectedField = expected["components"][0][field];
            if (expectedField)
                CHECK_MESSAGE(actual["components"][0][field].as<std::string>() == expectedField.as<std::string>(),
                              "component reference changed on reopen");
        }
    }
    const auto actualProps = complete["scene"]["objects"][4]["components"][0];
    const auto expectedProps = reference["scene"]["objects"][4]["components"][0];
    CHECK_MESSAGE(expectedProps.size() == 20, "FlyingProps fields missing from the reference");
    for (const auto &field : expectedProps)
    {
        const auto key = field.first.as<std::string>();
        CHECK_MESSAGE(actualProps[key].as<std::string>() == field.second.as<std::string>(), key, " changed");
    }
}

TEST_CASE_FIXTURE(RecreatedSceneFixture, "Rejected properties and scale text change nothing")
{
    const auto clean = YAML::Dump(recreated.Snapshot());
    CHECK_MESSAGE(!recreated.SetScriptField("light", resources, "speed", "12"), "field given to an object without a script");
    CHECK_MESSAGE(!recreated.SetScriptField("missing", resources, "speed", "12"), "field given to a missing object");
    CHECK_MESSAGE(!recreated.SetScriptField("FlyingProps", resources, "script", "init.lua"), "script swapped as a setting");
    CHECK_MESSAGE(!recreated.SetScriptField("FlyingProps", resources, "shader", "missing.shader"), "missing shader accepted");
    CHECK_MESSAGE(recreated.SetScriptField("FlyingProps", resources, "maxProps", "24"), "same value rejected");
    CHECK_MESSAGE(YAML::Dump(recreated.Snapshot()) == clean, "rejected property changed document");
    CHECK_MESSAGE(!recreated.IsDirty(), "rejected property changed document");
    CHECK_MESSAGE(!recreated.SetScaleText("light", 0, "-"), "invalid scale draft accepted");
    CHECK_MESSAGE(!recreated.Save(), "invalid scale draft escaped save guard");
    CHECK_MESSAGE(recreated.IsDirty(), "invalid scale draft escaped save guard");
    REQUIRE_MESSAGE(recreated.SetPositionText("light", 0, "0"), "position correction cleared scale error");
    CHECK_MESSAGE(!recreated.Save(), "position correction cleared scale error");
    REQUIRE_MESSAGE(recreated.SetScaleText("light", 0, "0.5"), "scale correction failed");
    REQUIRE_MESSAGE(recreated.Save(), "scale correction failed");
    CHECK_MESSAGE(!recreated.SetScaleText("light", 1, "1e100"), "overflow scale accepted");
    recreated.DiscardInvalidTransformDrafts("light");
    CHECK_MESSAGE(!recreated.IsDirty(), "scale draft discard did not restore clean state");
}

TEST_CASE_FIXTURE(RecreatedSceneFixture, "A slider's drag is one undo step, and a reset removes the field")
{
    const auto field = [&] { return recreated.Snapshot()["scene"]["objects"][3]["components"][0]["mountainHeight"]; };
    const auto saved = YAML::Dump(recreated.Snapshot());
    const auto depth = recreated.GetUndoDepth();
    for (const char *value : {"250", "300", "310"})
    {
        REQUIRE(recreated.SetScriptField("TiledBackground", resources, "mountainHeight", value));
    }
    recreated.EndEditGroup();
    CHECK(recreated.GetUndoDepth() == depth + 1);
    CHECK(field().as<double>() == 310.0);

    REQUIRE(recreated.SetScriptField("TiledBackground", resources, "mountainHeight", "320"));
    recreated.EndEditGroup();
    CHECK(recreated.GetUndoDepth() == depth + 2);
    REQUIRE(recreated.Undo());
    CHECK(field().as<double>() == 310.0);

    REQUIRE(recreated.SetScriptField("TiledBackground", resources, "mountainHeight", std::nullopt));
    CHECK_FALSE(field());
    CHECK(YAML::Dump(recreated.Snapshot()) == saved);
    REQUIRE(recreated.Undo());
    REQUIRE(recreated.Undo());
    CHECK(YAML::Dump(recreated.Snapshot()) == saved);
    CHECK_FALSE(recreated.IsDirty());
}

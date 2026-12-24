/** @file EditorSnapshotTests.cpp Live snapshot and edit requests while the Editor is stopped. */
#include "editor/Editor.h"

#include <doctest/doctest.h>

#include <string>

TEST_CASE("A stopped Editor refuses snapshots and live edits")
{
    auto &editor = Editor::GetInstance();
    SceneSession::AuthoredSnapshot output;
    output.revision = 91;
    std::string error;
    CHECK_MESSAGE(!editor.TryGetAuthoredSceneSnapshot(output, error),
                  "stopped editor unexpectedly returned a scene snapshot");
    CHECK_MESSAGE(error == doctest::Contains("stopped"), "stopped editor did not report its lifecycle state");
    CHECK_MESSAGE(output.revision == 91, "stopped editor did not preserve output");

    EditorSnapshotIpc::Request edit;
    edit.kind = EditorSnapshotIpc::Request::Kind::SetPosition;
    edit.object = "light";
    error.clear();
    CHECK_MESSAGE(!editor.HandleLiveEditorRequest(edit, output, error), "stopped editor accepted a live edit");
    CHECK_MESSAGE(error == doctest::Contains("stopped"), "refused live edit did not report the lifecycle state");
}

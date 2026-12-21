# Editor and MCP plan

> **Roadmap.** Planned work, not current behavior. Source code wins where they differ. Current behavior: [Editor](../architecture/EDITOR.md) and [MCP server](../guides/MCP_SERVER.md).

Goal: an AI agent can build and change a game through the MCP server, inside the same editor a person uses, and every change it makes can be reviewed and undone.

## Where things stand

- The editor and the MCP server share `SceneSession` (`src/editor/SceneSession.cpp`), which validates edits, tracks a revision and keeps undo/redo history.
- MCP edit sessions are headless and in memory. They can only move objects, and they can't save.
- The live editor is visible to the MCP only through the read-only snapshot socket (`src/editor/EditorSnapshotIpc.cpp`).

## Steps, in order

| # | Step | Size | Notes |
|---|------|------|-------|
| 1 | Undo/redo history | Small | Done: `SceneSession` history, editor shortcuts, `undo_scene_edit`/`redo_scene_edit`. |
| 2 | MCP authoring tools | Small–medium | Bind the `SceneSession` edits the editor already has (add object, assign mesh or Lua script, scale, modules, capabilities, strict) and add a save tool limited to the project root. |
| 3 | Live editor edits | Medium | Accept edit commands on the editor socket, applied on the editor thread with the same revision checks, so a person sees and can undo agent edits. |
| 4 | Feedback tools | Medium | Validate a scene against the Lua module contracts, play it headless and return logs and errors, capture a screenshot. Reuse the scenario capture in `src/main.cpp`. |
| 5 | Missing object edits | Small each | Delete, rename, duplicate, rotation, parenting. Add each to `SceneDocument`, then the editor and MCP. |
| 6 | Lua script files | Medium | Create and edit game scripts under the resource root, with the same path limits as `project_files.py`. |
| 7 | Windows socket support | Medium | The snapshot socket is Unix-only. |

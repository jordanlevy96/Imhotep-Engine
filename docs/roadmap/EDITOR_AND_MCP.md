# Editor and MCP plan

> **Roadmap**, not current behavior. See [Editor](../architecture/EDITOR.md) and [MCP server](../guides/MCP_SERVER.md).

Goal: an AI agent builds and edits games through the MCP, in the same editor a person uses, and every change can be undone.

Today the editor and MCP share `SceneSession`. MCP sessions are headless but can now create, edit and save scenes. Over the editor socket, MCP can move objects in the open editor and undo or redo there.

| # | Step | Size | Notes |
|---|------|------|-------|
| 1 | Undo/redo | Small | Done (#31). |
| 2 | MCP authoring | Small–medium | Bind the editor's existing `SceneSession` edits; add save. |
| 3 | Live editor edits | Medium | Started: position, undo and redo over the editor socket. Other edits follow step 2. |
| 4 | Feedback tools | Medium | Done: editor and game screenshots, frame timing, scene checks and headless play runs with logs. Play runs send no input yet. |
| 5 | Object edits | Small each | Delete, rename and rotation done, in the editor and MCP sessions, and dragging in the scene view. Next: duplicate, parenting. |
| 6 | Lua script files | Medium | Create and edit scripts under the resource root. |
| 7 | Windows socket | Medium | Snapshot socket is Unix-only. |

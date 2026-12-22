# Roadmap

> **Design history / roadmap.** This page lists planned work, not current behavior. Source code wins where they differ.

## Current focus

- **Editor and its MCP server.** Build out scene authoring in the editor and the MCP tools in `tools/mcp/`. Current behavior: [Editor](../architecture/EDITOR.md).

## Later

- **2D rendering, frame timing and scale.** The ECS core already fits a "one 3D transform, 2D is a camera choice" model. Missing: an orthographic camera, sprites, a few frame-timing fixes, and draw batching. Details, file paths and suggested order: [Rendering and timing](RENDERING_AND_TIMING.md).
- **Scale and ECS data layout.** Component storage already uses packed per-type arrays; the code that reads it adds copies and checked lookups per entity. Also covers a stress scene, sleeping entities and moving hot loops out of Lua. Details: [Scale and data layout](SCALE_AND_DATA_LAYOUT.md).

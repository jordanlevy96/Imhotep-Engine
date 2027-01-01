# Documentation

Source code and CMake configuration win where they differ from these notes.

## Build and use

- [README](../README.md) — prerequisites, build, run options, test, package.
- [Workflows](guides/WORKFLOWS.md) — common changes to scenes, Lua, UI, and C++.
- [Code conventions](guides/CODE_CONVENTIONS.md) — style, Doxygen, logging, crash handling, versioning.
- [MCP server](guides/MCP_SERVER.md) — local scene inspection and editing over MCP.

## Current behavior

- [Engine overview](architecture/CURRENT_ARCHITECTURE.md) — structure and diagrams.
- [Runtime contracts](architecture/API_CONTRACTS.md) — config, scenes, Lua modules, entities, frame order.
- [UI](architecture/UI_SYSTEM.md) — templates, directives, state refresh, events, threading.
- [Event test UI](../res/ui/EVENT_TEST_README.md) — manual test page for UI events and `v-table`.
- [Entity transforms](architecture/TRANSFORM_PIPELINE.md) — local and world transforms.
- [Data tables](architecture/DATA_TABLES.md) — a game's content as checked tables: format, mistakes, scripts.
- [Grid simulation](architecture/GRID_SIMULATION.md) — belts, miners, chests, arms and machines with recipes on a grid, for many machines.
- [Editor](architecture/EDITOR.md) — scene authoring, play sessions, viewport.
- [Testing](architecture/TESTING.md) — test commands, CI, display requirements.

## Plans

- [Editor and MCP plan](roadmap/EDITOR_AND_MCP.md) — next steps for scene authoring and agent tools.

## History and credits

- [CHANGELOG](../CHANGELOG.md) — releases, unreleased changes, and abandoned approaches.
- [REFERENCES](../REFERENCES.md) — dependencies, licenses, and attribution.

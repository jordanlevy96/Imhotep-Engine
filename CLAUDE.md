# CLAUDE.md - AI Assistant Context for Imhotep

> Last Updated: 2026-12-22
> Version: 0.1.0

## Project Overview

**Imhotep** is an experimental C++ game engine (OpenGL, Lua, Python). Ships VaporQube as its proof-of-concept game.

**Key innovation**: Declarative, reactive UI using HTML/CSS templates + Lua state (Vue.js-inspired), rendered via litehtml on a dedicated thread.

---

## Content Policy

- Do not add AI-generated creative writing, narrative, or marketing copy.
- Do not add AI-generated imagery or artwork.
- Filler text: Lorem Ipsum or CC0/public-domain only.

---

## Repository Guidelines

- `src/` — implementations; `include/` — public headers. Mirror the structure.
- `res/` — runtime assets; `external/` — third-party submodules (don't edit).
- `build/` — gitignored CMake output. Always run the engine from `build/`.
- Resource paths use `../res/` prefix from `build/` (e.g. `../res/shaders/Composite.shader`). Look up what a scene, script or config names with `conf.GetResources().Find()`, because a game can have its own folder.
- Commit messages follow Conventional Commits: `feat(vaporqube): ...`, `fix: ...`, `docs: ...`.
- When adding a dependency: update **README.md** (install) and **REFERENCES.md** (license).
- Pull requests: open every PR with the format in `.github/pull_request_template.md` (What changed, Why, Before / After, How to try it, Risk, Checks), filled in plainly and short enough to read on a phone. Put extra detail below the line.

**Build** (from repository root):
```sh
cmake -S . -B build
cmake --build build --parallel
cd build && ./imhotep
```

**Tests**: `ctest --test-dir build --output-on-failure` (`IMHOTEP_BUILD_TESTS` defaults to `ON`; smoke/click need a display, or `xvfb-run -a` on Linux)

**CI**: pull requests only, Ubuntu 24.04, headless tests. Don't add macOS runners or triggers that duplicate runs.

**Coding style**: 4-space indent, Allman braces, PascalCase types/methods, camelCase locals, `m_` member prefix.

---

## Architecture

```
Game / Editor entrypoints (src/main.cpp, src/editor/main.cpp)
├─► EngineCore      — startup and system wiring
│   Init order: Logger → Window → Splash → HTMLRenderer → ScriptManager → Registry → UI
├─► WindowManager   — window, input, OpenGL context (the only code that calls GLFW)
├─► Camera          — 3D camera
├─► RenderSystem    — 3D scene rendering
├─► HTMLRendererMT  — UI rendering (RUNS ON SEPARATE THREAD)
│   ├─► ReactiveUI      — template + state management
│   ├─► TemplateParser  — v-if, v-for directives
│   └─► LuaUIState      — Lua state files
├─► ScriptManager   — Lua + Python VMs
└─► Registry        — ECS (entities & components)
```

---

## Key Rules

### Threading (HTMLRendererMT)
litehtml runs on a **render thread** — never access its internals from the main thread.

- **Main thread safe**: `LoadHTML()`, `Render()`, `Resize()`, reading `m_frontBuffer` (with `m_bufferMutex`)
- **Render thread only**: writing `m_backBuffer`, FreeType ops, litehtml rendering
- Key mutexes: `m_mutex` (HTML state), `m_bufferMutex` (front/back buffer swap)

See `docs/architecture/UI_SYSTEM.md` for full details.

### Language Separation
Each language has a strict domain — do not cross boundaries:

- **C++** — engine, main loop, rendering, input, and simulations of many alike parts (the [grid simulation](docs/architecture/GRID_SIMULATION.md))
- **Lua** — UI state and game logic. For a C++ simulation, Lua describes the parts (what machines there are, their numbers) and decides what happens; the C++ knows no game by name
- **Python** — data exports, analytics, external tooling

### Bundled Python Distribution
PathResolver (`include/util/PathResolver.h`) detects dev vs. `.app` bundle at runtime.
CMake options: `IMHOTEP_BUILD_BUNDLE`, `IMHOTEP_BUNDLE_PYTHON`, `IMHOTEP_PYTHON_BUNDLE_PATH`.
See `README.md` for current build and packaging commands.

---

## Decision Guide

**Ask first**:
- Architecture changes, new libraries, new design patterns
- Breaking changes to existing systems
- Deleting significant code

**Proceed confidently**:
- Bug fixes and features following established patterns
- Single-file refactoring
- Documentation improvements

---

## Common Pitfalls

- **Threading**: never touch `m_backBuffer` from the main thread.
- **Paths**: always run from `build/`; all resource paths use `../res/` prefix.
- **Abandoned approaches**: check `CHANGELOG.md` before suggesting alternatives.

---

## Where to Find Things

| Task / Area | Go here |
|-------------|---------|
| Add UI, scene module, component, system, dependency | `docs/guides/WORKFLOWS.md` |
| Naming, Doxygen, file headers, logging, crash handler | `docs/guides/CODE_CONVENTIONS.md` |
| UI threading, directives, events | `docs/architecture/UI_SYSTEM.md` |
| Runtime and scene contracts | `docs/architecture/API_CONTRACTS.md` |
| A game's content in tables | `docs/architecture/DATA_TABLES.md` |
| Belts and machines on a grid | `docs/architecture/GRID_SIMULATION.md` |
| Test strategy and extending tests | `docs/architecture/TESTING.md` |
| Current editor behavior | `docs/architecture/EDITOR.md` |
| Bundled Python / PathResolver | `README.md` and `src/util/PathResolver.cpp` |
| MCP server, Editor snapshot socket | `docs/guides/MCP_SERVER.md` |
| Command-line options | `README.md` |
| Why architecture evolved this way | `CHANGELOG.md` |
| Documentation | `docs/INDEX.md` |
| Build setup, dependencies, platform install | `README.md` |

---

## Project Structure Quick Reference

```
include/          Headers (.h): components/, controllers/, systems/, util/
src/              Implementations (.cpp) — mirrors include/
  games/<game>/   Game-specific C++ (e.g. VaporQube tests); linked into the game executable, not core
res/
  ui/             Editor/test templates, styles, and Lua state
  shaders/        GLSL shaders (Basic, Composite, Lighting, Picking, …)
  scenes/         Engine scene YAML files
  conf/           Engine config (editor_settings.yaml, tetriminos.yaml)
  scripts/        Engine Lua scripts
  games/          Games kept with the engine; a game can also live in any folder (examples/game-folder)
    vaporqube/
      conf/       settings.yaml
      scenes/     Scene.yaml
      scripts/    Game*.lua
      ui/         templates/game.html, styles/game.css, state/game.lua
external/         Third-party submodules
docs/
  architecture/   System design docs
  guides/         How-to recipes (WORKFLOWS.md, CODE_CONVENTIONS.md)
scripts/          export.sh — cross-platform distribution packaging
build/            CMake output (gitignored)
```

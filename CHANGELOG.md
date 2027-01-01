# Changelog

All notable changes to Imhotep documented in chronological order.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

---

## [Unreleased]

### Added
- **Games in their own folder**: `--game <folder>` plays a game that lives anywhere, such as its own repository, and the editor opens, saves and plays it there. Its files go before the engine's of the same name, and everything else comes from `res/` ([how](docs/guides/WORKFLOWS.md#make-a-game-in-its-own-folder), example in `examples/game-folder`). The scene check and the MCP server take the folder too
- **Data tables**: a game keeps its content in tables, one file for each kind of thing in its `tables/` folder, with a row for each and columns with types, ranges, defaults and references to other tables. A mistake is named by table, row and field before the game starts, and by the scene check. Scripts and pages read them with `DataTables.Get("things")` ([how](docs/architecture/DATA_TABLES.md)). Example: `imhotep --game ../examples/data-tables`
- **Data tables in the editor**: View > Data tables shows them as sheets. Fill in rows by typing, pick pictures, colors and links on the right, add columns and tables, and see mistakes in red, with undo. Another name for a row is written in every table that uses it, and the scene view shows changes at once ([how](docs/architecture/EDITOR.md#data-tables))
- **The mouse in Lua**: `GameManager.window:GetCursor()`, `GameManager.window:IsMousePressed(button)`, and `GetGroundPoint(x, y, height)` for the place on the ground under the cursor, with any camera
- **Grid simulation**: belts, miners and chests on a grid, in C++, for games with many machines ([how it works](docs/architecture/GRID_SIMULATION.md)). Lua files describe the machines, and scripts use it through `GridSim`. A running grid can be saved and goes on exactly after loading. Figures can walk on it and bump into machines (`GridWalker`), and `scripts/grid/GridBuilder.lua` builds with the mouse. Optional; no shipped game uses it yet. `imhotep-grid-bench` times it. Demo: `imhotep --config ../res/conf/grid_demo.yaml`
- **Recipes and arms on the grid**: two new kinds of machine for the grid simulation. A `maker` turns items into others by recipes from the machine file, and an `arm` takes items between belts, chests and makers. Both sleep when they have nothing to do, and older saved grids still load ([fields and calls](docs/architecture/GRID_SIMULATION.md#machine-files))
- **Belts that say when they stand still**: `grid:GetBelt(x, y)` tells a script whether a belt's items can move, so that a moving belt picture can stop where they can't ([calls](docs/architecture/GRID_SIMULATION.md#gridsim-in-scripts))
- **Sun, ambient light and exposure**: a scene's optional `environment` block lights every lit object, in the game and the editor ([fields](docs/architecture/API_CONTRACTS.md#light-and-color)). VaporQube and the editor test scene use it
- **Light sliders**: the editor's new Light tab sets the sun, the surrounding light and the brightness of any scene, with undo
- **Light that follows the sky**: with `sun.followSky`, a scene's light and shadows come from the sun its sky shows ([how](docs/architecture/API_CONTRACTS.md#light-and-color)). Any script that draws a sun can say where it is (`SkySun`). VaporQube uses it and looks the same
- **Sun shadows**: solid lit objects cast shadows from the scene's sun, in the game and the editor ([settings](docs/architecture/API_CONTRACTS.md#light-and-color)). VaporQube's ground catches them, as dark as its **Ground shadows** slider in the editor says. `imhotep-stress-bench --render --shadows` times them
- **Faster drawing**: objects with the same mesh and shader are drawn in one call, whatever their color or light, in the picture and in the shadow map. See-through objects are drawn after the solid ones, so they no longer hide solid objects that were made after them. Shaders for scene objects now take `include/Object.glsl` ([contract](docs/architecture/API_CONTRACTS.md#shaders-for-scene-objects)); `RenderSystem::RenderEntity` is gone
- **Smooth edges**: the 3D scene is drawn with 4 samples per pixel; `window.antiAliasing` in the game config changes or turns it off
- Shaders can share code with `#include "include/Lighting.glsl"`
- **A second terrain**: `terrain: "peaks"` gives the tiled background separate peaks in place of long folds, and near mountains hide the ones behind them ([settings](docs/architecture/API_CONTRACTS.md#terrain)). The first terrain stays the default and looks the same
- **Full screen and UI size from Lua**: `GameManager.window:SetFullscreen(true)`, and `GameManager.htmlRenderer:SetPixelRatio(...)` for larger menus or full-size ones on Retina displays ([how](docs/architecture/API_CONTRACTS.md#window-and-ui-size))
- **Terrain sliders**: drag mountain height, ruggedness and six more settings and see the land change, switch between looks, and save one as `mine`. Run `imhotep --config ../res/conf/terrain_demo.yaml`
- **Script settings in the editor**: a Lua script lists its settings in a `controls` table, one line each, and the editor shows them as sliders, colors, buttons or text, with undo, saved in the scene file ([format](docs/architecture/API_CONTRACTS.md#script-settings)). The sky, the tiled ground and the flying props have them. This replaces the FlyingProps-only property list
- The editor's scene view shows a scene's sky and ground, from the place `editorCamera` names, and `imhotep-editor --scene <file>` opens a scene at the start
- **Script previews in the editor**: a script's `editorPreview` function shows what it makes in the scene view, without saving it in the scene ([format](docs/architecture/API_CONTRACTS.md#script-previews)). VaporQube shows its board, blocks and flying shapes
- UI handlers with an argument also get the event, events say where on the element the cursor is (`across`), and a pressed element keeps getting `mousemove` outside its bounds
- **Pause and game speed**: Lua can pause, resume and set the speed of any game (`GameManager:TogglePause()`, `GameManager:SetSimulationSpeed(SimulationSpeed.FAST)`). Scripts, tweens and the sky follow game time; input, UI and camera keep running. Demo: `imhotep --config ../res/conf/clock_demo.yaml`
- **A camera without perspective**: a scene's optional `camera` block says where the game looks from, and with `viewHeight` without perspective, as in games drawn from a fixed angle ([fields](docs/architecture/API_CONTRACTS.md#camera)). Lua has `camera:SetOrthographic(viewHeight)`. The editor's View menu switches perspective on and off, and **Tools > Put game camera here** writes the view into the scene
- **Pictures in the scene**: a `Sprite` component shows a picture file at an object's place, standing or flat on the ground, with frames that play in game time. Pictures cover each other by where they stand, thousands are drawn in few calls, and Lua makes and plays them ([fields](docs/architecture/API_CONTRACTS.md#pictures-in-the-scene)). Demo: `imhotep --config ../res/conf/pictures_demo.yaml`. `imhotep-stress-bench --render --sprites` times them
- **Pictures in the editor**: the inspector's new Picture tab gives an object a picture, from a list of the files in the resource folder, and the Settings tab has sliders for its size, frames, layer and pivot, with undo. Pictures are clicked, outlined and dragged by their shape ([how](docs/architecture/EDITOR.md#pictures))
- **Shadows of pictures**: with `shadow`, a standing picture lays its own shape on the ground, away from the scene's sun ([how](docs/architecture/API_CONTRACTS.md#pictures-in-the-scene))
- **Neon glow**: a scene's `environment.glow` makes its bright parts bleed light, in the game and the editor ([fields](docs/architecture/API_CONTRACTS.md#screen-effects)). Off unless a scene asks for it; no scene does yet. Try it with `imhotep --glow 2`
- **Screen effects**: a scene has an ordered list of effects on its finished picture. The editor's new Effects tab adds, orders, switches and tunes them, with undo; the game draws the same ([format](docs/architecture/API_CONTRACTS.md#screen-effects)). The effects are general ones to combine: `Bloom` (the neon glow), `Color`, `Lens`, `Lines`, `Noise`, `Pixels` and `Wave`. Presets such as Old TV, Video tape and Old film fill the list with ready-made settings. No shipped game scene uses any. MCP edit sessions can change them too (`add_scene_effect`, `use_scene_effect_preset`, `set_scene_effect`, `move_scene_effect`, `remove_scene_effect`)
- **Delete and rename objects** in the editor, with buttons, the Edit menu or keys, and undo ([how](docs/architecture/EDITOR.md#renaming-and-deleting-objects)). MCP edit sessions gain `rename_scene_object`. Esc now leaves a text field before it closes the editor
- **Look around in the editor**: drag in the scene view to turn it, drag with the right button or Shift to slide, scroll to zoom, F to look at the selected object, and **Reset view** to go back ([how](docs/architecture/EDITOR.md#looking-around)). The view is the editor's own and never saved
- **Move and turn objects with the mouse** in the editor: drag the selected object, its arrows or its rings, one undo step each ([how](docs/architecture/EDITOR.md#moving-and-turning-objects))
- **Rotation in scene files**: an object's `transform` can have a `rotation` in degrees, typed in the editor's inspector like position and scale, with undo ([format](docs/architecture/API_CONTRACTS.md#scene-yaml)). MCP edit sessions gain `set_scene_rotation`
- **Shader panel**: the editor shows a screen effect's code under its picture, with notes on what each line means. The picture and the sliders follow what is typed, mistakes show at their line, and each effect in the list can be looked at alone or with those before it. Files saved in another code editor are picked up at once ([how](docs/architecture/EDITOR.md#shader-panel))
- **UI pages in the editor**: View > UI pages shows a game's menus and other pages as the game draws them, over its scene, and they follow while you type their HTML, CSS and Lua state. One click shows each screen, such as the start or pause menu, mistakes show at their line, and nothing is written until you save ([how](docs/architecture/EDITOR.md#ui-pages)). This replaces the UI template view
- **Shape menus with the mouse**: click anything in a UI page to go to its HTML and CSS, drag its edges, padding, margins or place, and pick its colors. The editor writes ordinary CSS into the rule that is already there, one undo step per drag. Ctrl/Cmd and drag turns any number in the code, in shaders too ([how](docs/architecture/EDITOR.md#shaping-a-page-with-the-mouse))
- **Play in the editor**: Play (Ctrl/Cmd+P) runs the open scene in the scene view, with everything that isn't saved yet, and with the keyboard and the mouse. Pause it, go on one tick at a time, and Stop brings the scene back as it was. The game is a process of its own, so a script error or a crash costs no edits. Playing in a separate window is still there, and no longer needs a saved scene either ([how](docs/architecture/EDITOR.md#playing))
- **Shader settings**: a `uniform` line that ends in braces is a slider, color or button in the editor, so a new effect is one shader file and no C++
- **Scene checks and play runs**: `imhotep-scene-inspect --check` (MCP `check_scene`) lists every mistake in a scene with its file and line. `imhotep --play <ticks>` (MCP `play_scene`) plays a scene with no visible window and prints script logs, warnings and errors by tick; the same seed gives the same report
- **MCP feedback tools**: `capture_editor_view` (PNG of the live editor's viewport or window), `read_editor_timing` (FPS and per-system ms per frame over the last 600 frames) and `capture_game_frame` (runs the game, optionally on a chosen scene, and returns a frame). The game gains `--scene` and `--capture-frame`
- **Render tests** (#38): golden-image checks of a VaporQube frame and the editor with a selection; `scripts/render-tests.sh` runs them (`--update` refreshes references), writing a reference | actual | diff image on failure. CI runs them with software OpenGL under Xvfb. Seeded scenario runs now seed Lua before the scene loads, so their frames repeat exactly
- **Editor polish**: restyled menu bar, tabs, buttons and inspector; sans UI font with monospace for paths and values; a clean outline for the selected object in place of the see-through wireframe. The HTML renderer now draws rounded corners, linear gradients and bold text
- **MCP scene authoring**: create scenes, add/delete objects, add/edit/remove components and save, all undoable (`create_edit_session`, `add_scene_object`, `delete_scene_object`, `set_scene_component`, `remove_scene_component`, `save_edit_session`)
- **Live editor edits from MCP** (#34): `set_editor_position`, `undo_editor_edit` and `redo_editor_edit` change the scene open in the editor, revision-checked and undoable there
- **Stress benchmark**: `imhotep-stress-bench` builds a seeded scene of thousands of entities headless and prints per-system ms per tick as JSON; the MCP `run_stress_benchmark` tool runs it
- **Render timing in the stress benchmark**: `--render` (MCP `render: true`) draws every entity as a lit cube through `RenderSystem` and reports draw-call and GPU-wait time per tick, plus the GL renderer
- **Scene undo/redo** (#31): 100-step history for every scene edit, in the editor (shortcuts and buttons) and the MCP (`undo_scene_edit`, `redo_scene_edit`)
- **Editor scene authoring** (#18): open, edit, create, and save authored YAML scenes
  - Guarded open/save, transform edits, scene creation, and assignment of existing resources
  - Scene module/capability settings and owned Play/Stop sessions that never write runtime entities back to YAML
  - Validation of reference-scene fields and runtime module contracts
- **MCP server** (#19): `tools/mcp/` stdio server built on the official MCP Python SDK
  - Read-only profile for saved scene inspection and resource listing
  - Session profile with revision-checked in-memory scene edits
  - Opt-in same-user Unix socket (`--mcp-snapshot-socket`) for live Editor scene snapshots
- **Deterministic scenario capture** (#20): seeded engine-owned input scenario for VaporQube
  - Captures selected frames or a bounded 60 Hz JPEG sequence with synchronized HUD state
  - Suppresses physical input while a scenario runs; rejects capture while background tiles are pending
- **CI** (#16, #27): GitHub Actions builds and runs the headless CTest suite and MCP protocol tests on pull requests, on Ubuntu 24.04 (GCC 15 cannot build the bundled yaml-cpp). Docs-only changes skip CI
- **Crash handler** (#25): stack traces on fatal signals, Windows SEH exceptions, and uncaught C++ exceptions, written to stderr and the log before the process exits
- **Runtime log level** (#25): `--log-level` (game and editor) and the `IMHOTEP_LOG_LEVEL` environment variable override the CMake default
- **UI templates** (#26): `v-for` accepts any expression and exposes loop variables to nested `v-for`, `v-if`, and `:class`; `:attr` / `v-bind:attr` bindings
- `Game` frame API (`StepFrame`, `Render`, `EndFrame`, `ShouldClose`, `IsTestMode`) and `Registry::AttachLighting` (#23)
- **Editor menus**: File, Edit, View and Tools open lists of commands with their shortcuts. A menu item is one line in `res/ui/state/editor.lua`
- **Quit dialog**: closing the editor with unsaved changes offers Save and quit, Quit without saving, or Cancel
- The mouse wheel scrolls the editor's object list
- **Editor window tests** (`render.editor-window`): the real editor driven with test mouse and keyboard input, at 1 and 2 pixels per window unit (`--simulate-pixel-ratio`)

### Changed
- Shader compile errors name the line in the shader file, not in its vertex or fragment section
- Lit objects are brighter and show their color on shaded sides: light adds up in linear color, highlights are compressed instead of clipped, and ambient light went from 10% to a soft sky and ground color
- `OutlinedCube.shader` no longer paints faces black when they are seen at a flat angle, so VaporQube's blocks show their sides
- `WindowManager` is the only code that calls GLFW. It gains `HasWindow`, `PollEvents`, `SwapBuffers`, `SetVSync`, `ShouldClose`, `CancelClose`, `GetFramebufferSize` and clipboard access, and other targets can no longer include GLFW. Input events use Imhotep's own `InputMods`, `InputActions` and `MouseButtons`, with the same numbers as before
- C++ tests use doctest 2.5.3 in place of a hand-written check helper per file. A failure shows the file, line and values, and no longer hides later checks. CTest names are unchanged
- Scene fields of a Lua script keep the type of the script's own value (number or boolean) instead of always being text, and `sunPos.y` sets a field inside a table
- Terrain settings a scene gives win over the look it names with `terrain`
- A drag in the UI goes on when the page changes under it
- `SparseSet` moved from `Registry.h` to `util/SparseSet.h`, with its own tests (`engine.sparse-set`)
- VaporQube click and scenario tests moved from `Game` to `src/games/vaporqube/`, linked only into the game executable; `Game::Initialize` has no VaporQube default config (#23)
- `CreateCube` takes the light entity name; a missing light logs a warning instead of attaching `ENTITY_NULL` (#23)
- `{{ }}` output and static text are HTML-escaped; use `v-html` for trusted markup. The `v-for` index is the 1-based Lua index (#26)
- Identical HTML submissions are no longer re-rendered, and template parses are cached (#26)
- The UI picks a monospace font available on macOS, Linux, or Windows (#26)
- CI no longer uses macOS runners; release builds are Linux and Windows only (#27)
- Systems loop over packed component arrays with `Registry::ForEach` instead of copying ID lists; entities destroyed mid-loop are dead at once and removed when the loop ends. At 50k entities a tick is about 11% faster (tweens 34%, hierarchy 17%; `imhotep-stress-bench`, #33)

### Fixed
- The editor didn't build on macOS, where `sol::nil` can be missing. Write `sol::lua_nil`: `sol::nil` is now an error on every system (#88)
- The editor's object list no longer jumps down at the first change: Undo, Redo and the discard buttons keep their place and turn gray when there is nothing to do
- A page whose event handler names a field of a loop value that has none, as in `@click="select(name.id)"` over a list of texts, no longer crashes the program
- The sky's sun stays where it is in the scene when the editor's view turns, and so does a light that follows it. The game draws its sky as before
- The editor shows no arrows and rings on objects whose script puts everything in places of its own, such as VaporQube's board, sky and ground
- Saving a scene in the editor or through MCP keeps its comments and layout: only the edited lines change ([details](docs/architecture/EDITOR.md#saving)). It used to rewrite the whole file
- Lighting ignored rotation: a turned object kept the shading it had before, and `OutlinedCube.shader` hid faces of turned cubes. Shading now follows rotation and uneven scale. See it with `imhotep --config ../res/conf/graphics_demo.yaml`
- Games ran slower than real time because each frame dropped its fraction of a millisecond: 4% at 60 and 120 Hz, 13% at 144 Hz. VaporQube now runs that much faster at normal speed
- After a stall, a game no longer runs every missed tick at once; one frame adds at most 250 ms of game time
- Editor text and controls were half their size on Retina displays. They now keep their size and are drawn at full resolution (`HTMLRendererMT::SetPixelRatio`). Games are unchanged
- An object whose shader is written the old way was invisible. It now shows in bright pink, in the game and the editor, and the log and the **Mesh** tab say what to change ([how](docs/architecture/API_CONTRACTS.md#shaders-for-scene-objects))
- Long folder names in a scene's path ran out of the editor's side panel, over the scene. The UI renderer now supports `overflow: hidden`
- `WaitForHTMLRevision` could return before a page had its new size or pixel ratio
- The editor could not be closed without saving once a scene had changes
- The editor's File, Edit and Tools menus did nothing, and its UI templates view had no way to pick or create a template
- Pressing numpad Enter or Insert crashed the engine. They now arrive as `KP_ENTER` and `INSERT`, and a key without a name arrives as `UNKNOWN`
- A Lua script that raised an error every tick made healthy scripts skip ticks with "C stack overflow" after about 200 errors
- Lua's `pairs()` visited string keys in a different order on every run, so seeded runs could differ
- A scene without an input module logged an error every frame. An input module without `handleInput` now warns once
- Scene load errors name the object that failed, and a `LuaScript` whose file defines no table with the object's name is reported
- Lua scene and script load failures now propagate and abort scene loading (#12)
- A tween callback that added tweens could crash: growing the tween array freed the callback while it ran. The callback is now kept alive for the whole call
- Engine subsystems shut down in dependency order, with GL resources released while the context is current (#14)
- Registry tracks entity liveness so destroyed entities are excluded from lookups and counts (#15)
- Destroying an entity from a script or tween callback during a system pass no longer throws or touches moved components
- Re-adding a component to an entity updates it in place instead of duplicating it (#13)
- Opening a scene rejects malformed `components` lists and entries (#21)
- Segfault on every exit: the Lua VM now closes before the GL context is destroyed (#24)
- `Logger::Shutdown()` runs on every exit path of both executables (#25)
- UI: render-thread shutdown hang, clicks hit-tested against another frame's handlers, unstable z-order between equal z-index elements, hidden elements receiving clicks, and 0x0 resizes when minimized (#26)
- Python `engine` module now shares the engine's Registry and Game instead of getting empty copies of its own; `Registry.GetTransform` returns a handle looked up by entity ID, so it no longer dangles when entities are added or destroyed (April architecture review)
- Window resize no longer casts the window's user pointer to `Game`; the game updates its camera from a resize handler (April architecture review)
- `Registry::Shutdown()` clears names and liveness and restarts entity IDs at 0 (April architecture review)

### Documentation
- Documentation overhaul (#17): shorter index and guides, four architecture diagrams, obsolete docs removed
- Documentation pass for #21–#28: README trimmed, MCP server docs moved to `docs/guides/MCP_SERVER.md`, command-line options and CI documented
- Slimmed CLAUDE.md and added `docs/guides/WORKFLOWS.md` and `docs/guides/CODE_CONVENTIONS.md`
- Corrected Registry headers that described it as EnTT-based (it uses custom SparseSet storage)

### Removed
- `@lines` line counts and line-numbered function indexes from source file headers (they drifted by design)
- Tracked IDE state (`.vs/`, per-machine `.vscode` files), stray root debug images, and the stale `external/imgui` submodule entry

---

## [0.2.2] - 2026-03-16

### Fixed
- Splash-screen hang when `EventQueue` is nil during `glfwPollEvents`

### Changed
- Reformatted VaporQube `game.html` and set the title to VAPORQUBE

---

## [0.2.1] - 2026-03-16

### Fixed
- VaporQube border entities are destroyed on reset, fixing a visual bug when switching from mini to standard mode

---

## [0.2.0] - 2026-03-08

### Changed
- **VaporQube Rename**: Renamed game internals from "Tetris" to "VaporQube" with generic script names
  - `res/games/tetris/` → `res/games/vaporqube/` (directory rename)
  - Script renames: `TetrisConstants` → `GameConstants`, `TetrisGame` → `GameLogic`, `TetrisInput` → `GameInput`, `TetrisGrid` → `GameGrid`
  - Scene rename: `TetrisScene.yaml` → `Scene.yaml`
  - All Lua globals, YAML configs, C++ references, and test files updated
- **Engine/Game Separation**: Game resources namespaced under `res/games/vaporqube/`
  - `Game::Initialize()` accepts a config path parameter (default: `res/games/vaporqube/conf/settings.yaml`)
  - Added `--config <path>` CLI argument for specifying game config at launch
  - Removed hardcoded `"scripts/"` prefix from SceneLoader and Registry; scene YAML paths are now relative to `resourcePath`
- **Python Made Optional**: Python scripting can be disabled at build time
  - `IMHOTEP_ENABLE_PYTHON` CMake option (default ON)
  - `#ifdef USE_PYTHON_SCRIPTING` guards in Game.h, ScriptManager.h/.cpp
- **Cross-Platform Build Config**: Parameterized game name and config path
  - `IMHOTEP_GAME_NAME` and `IMHOTEP_GAME_CONFIG` CMake cache variables
  - Compile-time config resolution via PathResolver
  - Linux RPATH set to `$ORIGIN` for portable installs
- Reduced per-frame UI/renderer log spam by downgrading noisy logs
- Upgraded Quill v7.4.0 → v11.0.2 for MSVC compatibility

### Added
- **Splash screen** during engine initialization
- **VaporQube gameplay**: SRS rotation, T-spin detection, pause state, and a 4-wide mini mode
- **Vaporwave background**: tiled procedural ground, sky pass, and mountain silhouettes (#11)
- **Editor hover effects** via `@mouseenter`/`@mouseleave` UI events (#10)
- **Engine regression tests**: smoke test (`--smoke-test`), C++ unit tests, and click-event integration test (`--click-test`)
- **Cross-Platform Export Script**: `scripts/export.sh` builds distributable packages
  - macOS → `.dmg`, Linux → `.tar.gz`, Windows → `.zip`
  - Usage: `./scripts/export.sh --game vaporqube [--skip-python]`
  - Automatic bundled Python download on macOS
- **GitHub Actions Release Workflow**: `.github/workflows/release.yml`
  - Triggered by `v*` tags, builds all 3 platforms
  - Uploads artifacts to GitHub Releases
- **PathResolver Cross-Platform Support**: Win/Linux installed mode detection
  - `IsInstalledBundle()` checks for `res/` adjacent to executable
  - Platform-specific resource path and bundled Python resolution
- **Bundled Python Distribution**: Support for distributing games with a portable Python runtime
  - `PathResolver` utility for runtime environment detection (dev vs installed .app bundle)
  - `PreInitializePython()` sets PYTHONHOME/PYTHONPATH before interpreter initialization
  - Config fields for Python (`PythonHome`, `PythonPath`, `BundledPython`) with YAML support
  - Engine bindings: `engine.getResourcePath()`, `engine.isInstalledBundle()`, `engine.getExecutableDir()`
  - CMake install targets for macOS app bundles (`IMHOTEP_BUILD_BUNDLE`, `IMHOTEP_BUNDLE_PYTHON`)
  - `scripts/export.sh` cross-platform export script for distribution builds
- **ARM64 Python Auto-Detection**: CMake automatically finds Homebrew ARM64 Python on Apple Silicon
  - Validates Python architecture matches build target to prevent linker errors
  - Multi-source discovery: user-specified → conda → Homebrew ARM64 → system
- **CMake Improvements**: CMP0135 policy for FetchContent timestamps, suppressed duplicate library warnings
- Build-time log verbosity flag: `IMHOTEP_LOG_LEVEL` (default `Info`)
- Lua logging helpers with level routing (`log`, `log_debug`, `log_warning`, etc.)
- Scene module contracts for Tetris scripts (roles, dependencies, capabilities)
- Scene capability declarations for Tetris (`ui`, `input`)
- Semantic versioning system with `Version.h` header
- CMake-generated version constants (MAJOR, MINOR, PATCH)
- Version logging on engine startup
- **ExpressionCache**: Lua expression compilation cache (99.8% hit rate achieved)
- **Performance instrumentation**: TemplateParser timing (~3.2ms avg, 10ms budget)
- **Quick-stats headers**: Navigation headers for 19/79 C++ files (24% complete)
  - Lists key functions with line numbers for efficient code navigation
  - Includes thread safety notes, performance metrics, integration context
  - Documented pattern in CLAUDE.md for Claude Code efficiency
- **Automated game benchmark tests** via CTest
  - Added `imhotep-game-tests` Lua behavior test runner
  - Added `vaporqube.lua.behavior` CTest entry
  - Validates gravity curve, lifecycle/UI state transitions, piece preview layout, and input routing

### Performance
- **Baseline metrics established**: UI rendering at 3.2ms average (68% under 10ms budget)
- **Cache statistics logging**: ExpressionCache logs hit/miss rates every 100 operations
- **Regression detection**: Performance budget warnings trigger when renders exceed 10ms

### Documentation
- Added comprehensive handoff document for bundled Python distribution
- Added comprehensive handoff document for incremental UI update architecture
- Removed obsolete plan files (superseded by implementation)
- Cleaned time estimates from architecture docs per project philosophy
- Updated CLAUDE.md with quick-stats pattern and usage examples
- Updated dependency docs after legacy renderer/UI cleanup


### Removed
- Legacy single-threaded `HTMLRenderer` implementation and header (fully replaced by `HTMLRendererMT`)
- Legacy ImGui wrapper (`systems/UI.h/.cpp`) and related CMake wiring
- Unused `ServiceRegistry` prototype header
- Unused legacy shaders `Text.shader` and `UI.shader`

---

## [0.1.0] - 2026-01-13

First versioned release. This version encompasses all development from project inception through the current feature set.

### Added
- **Core Engine**: OpenGL 3.3 rendering pipeline with GLFW window management
- **Entity Component System (ECS)**: Custom sparse set-based registry for entities and components
- **Declarative UI System**: HTML/CSS templates with Vue.js-inspired directives (v-if, v-for, {{ }})
- **Multi-threaded HTML Renderer**: litehtml-based UI rendering on separate thread
- **Reactive State Management**: LuaUIState for reactive UI updates
- **Event System**: @click, @mouseover directives with Lua event handlers
- **Scripting**: Lua (game logic, UI state) and Python (data export, analytics)
- **Logging**: Quill async logging with file and console output
- **3D Rendering**: Camera controls, lighting, mesh loading
- **Tween System**: Animation and interpolation support
- **Hierarchy System**: Parent-child transform composition
- **Editor**: Standalone imhotep-editor with three-panel layout
- **Tetris Game**: Fully functional Tetris as proof-of-concept

### Platform Support
- macOS (Apple Silicon and Intel)
- Linux (Ubuntu/Debian, Fedora)
- Windows (partial, via Visual Studio)

---

## Development History

The following sections document the chronological development history prior to semantic versioning.
This repository's git history begins December 2, 2023; entries before that date are not reflected in it.

---

## [2023-10] - Project Inception

### October 9, 2023
- **Initial Commit** - Project created
- Set up basic C++ OpenGL framework

### October 11-25, 2023
- **Basic Rendering Pipeline** - Triangle → rectangle → textures
- **GameManager & WindowManager** - Singleton pattern for core systems
- **Cross-platform builds** - macOS, Windows (WSL), Linux support
- **Mathematics & Transformations** - GLM integration for translate/rotate/scale
- **Input System** - Keyboard and mouse handling foundation

### October 30 - November 7, 2023
- **Camera Implementation** - Working 3D camera controls
- Started 3D object loading (OBJ files)
- Rendered Stanford bunny model successfully
- Rendered multiple 3D cubes

---

## [2023-11] - 3D Rendering & UI

### November 2023
- Renamed Model class to Mesh for clarity
- More robust camera controls (WASD + mouse)
- Added scroll wheel zooming using FOV
- Fixed M1 Mac-specific rendering bug with glDrawElements
- Fixed camera start position
- Started lighting shader implementation

### Late November 2023
- **Lua Scripting Integration** - First working Lua script
- Experimented with Nuklear GUI (ultimately abandoned)
- **Dear ImGui Integration** - Basic ImGui working
- Refactored ImGui into UI class
- Linux build compatibility

---

## [2023-12] - Lighting & ECS Foundation

### December 2023
- Cleanup and refactoring of codebase
- Generalized handling of shader uniforms
- **Lighting System** - Implemented lighting on 3D bunny model
- **YAML Parsing** - Added configuration file support
- **Entity Component System (ECS) Refactor** - Switched to shared_ptr-based registry
- Linux compatibility fixes

---

## [2024-01 to 2024-05] - Tetris Development Begins

### January 2024
- Cleaned up entity management
- Created tetriminos.yaml configuration
- Started Tetrimino rendering work
- **Working Tetrimino** - First tetris piece rendered
- Created basic class diagram for architecture
- Added new config settings
- Fixed specular lighting

### February - May 2024
- **Input Handling in Lua** - Moved input logic from C++ to Lua scripts
- Refactored tetriminos as proper entities
- Created CompositeEntity and ResourceManager
- **Rotation System** - Simple tetrimino rotations working
- Moved Transform functionality to TransformUtils utility
- Removed Emitter component (unused)
- Component cleanup and refactoring

---

## [2024-05 to 2025-07] - Scripting Systems & Game Logic

### May 2024
- **ScriptSystem** - Basic implementation for running Lua scripts per entity
- Set up example scripts
- Created TetrisGrid Lua class
- Major cleanup and refactoring

### July 2025
- Windows debugging session and path fixes
- Tetris grid rendering and camera alignment
- **Colored Tetriminos** - Spawned pieces in Lua with colors
- Tetrimino movement controls
- **Tween System** - Animation/interpolation implementation
- Enforced 16:9 aspect ratio

### July 26, 2025
- **Sparse Set Optimization** - Replaced std::map with custom SparseSet for ECS
  - Improved cache performance for component iteration
  - Removed shared_ptr overhead from entity management
- Added entity list to SparseSet for fast iteration
- Fixed ScriptComponent deconstruction issues
- Fixed Tetrimino rendering and movement after ECS refactor
- **Gravity System** - Added gravity to falling tetriminos
- **Python Scripting** - Added Python as scripting option alongside Lua
  - Built Python modules from C++ using pybind11
  - Made Sol2 (Lua) and pybind11 mutually exclusive builds
- Cleaned up Python/Lua input handling
- Fedora build support

---

## [2025-12] - Major Architecture Evolution

### December 24-25, 2025
- Updated all dependencies
- Claude Code cleanup session
- **Lua-First Approach** - Moved ALL Tetris game logic to Lua
  - Game is now 100% Lua-scripted
  - C++ engine just provides rendering/ECS infrastructure

### December 27, 2025
- **Unified Scripting** - Python and Lua can coexist (no longer mutually exclusive)
- Organized Tetris Lua code into Object-Oriented model
  - Created TetrisGrid.lua, Tetrimino.lua, TetrisConstants.lua
- Fixed collision detection and grid snapping issues
- **FPS Tracking** - Added FPS counter to main game loop

### December 28, 2025
- **HTML Rendering Experiment** - Started multi-process HTML rendering
  - Explored using litehtml for UI rendering
  - Integrated FreeType for font rendering
  - Initial implementation used separate process for rendering
- Fixed character positioning bug in text rendering

### December 30, 2025
- **Architecture Change: Multi-threaded Rendering**
  - Switched from multi-process to multi-threaded approach (HTMLRendererMT)
  - Implemented ReactiveUI system with Vue.js-style directives
  - Created TemplateParser for v-if, v-for, {{ }} interpolation
  - Added LuaUIState for reactive state management
  - Cleaner architecture with shared memory instead of IPC
- **Tetris UI Complete**
  - Added startup screen with "Press SPACE to start"
  - Implemented side panels showing game stats
  - Created game over screen with restart functionality

### December 31, 2025
- Fixed game over screen input handling
- Added restart and return-to-menu functionality
- **Quill Logging System** - Replaced std::cout with async logging
  - Optimized compilation by separating Logger header/implementation
  - Fixed macro redefinition warnings
  - Resolved Python linking errors (arm64 architecture)
- **Documentation Overhaul**
  - Created CLAUDE.md for AI assistant context
  - Created comprehensive CHANGELOG.md
  - Reorganized docs/ directory (deleted outdated V8/multiprocess docs)
  - Added comprehensive UI_SYSTEM.md architecture documentation

---

## Abandoned Experiments

### V8 JavaScript Engine (December 2025)
- Explored using V8 for UI scripting (see archived docs)
- **Decision**: Switched to Lua for consistency
  - Lua already used for game logic
  - V8 has ~20MB overhead vs Lua ~200KB
  - Simpler integration with Sol2 (already in use)

### Multi-Process HTML Rendering (December 28, 2025)
- Initially implemented HTML rendering in separate process with IPC
- **Decision**: Switched to multi-threaded approach
  - Simpler architecture (no IPC complexity)
  - Shared memory instead of serialization
  - Sufficient performance for game UI needs
  - Easier debugging

---

## [2026-01] - Interactive UI & Quality Improvements

### January 1, 2026
- **External HTML/CSS Templates**
  - Moved HTML templates from inline code in App.cpp to external files
  - Created `res/ui/templates/tetris.html` for template separation
  - Created `res/ui/styles/tetris.css` for stylesheet separation
  - ReactiveUI now loads templates from files via LoadTemplateFromFile()
  - Improved maintainability and separation of concerns

- **Web-Based UI Event Handling**
  - Implemented `@event` directive parsing in TemplateParser
  - Added support for `@click`, `@mouseover`, and other event directives
  - Auto-generate `data-event-id` attributes for interactive elements
  - Created event handler mapping system (elementId → {eventType → handlerExpr})
  - ReactiveUI DispatchEvent() method for calling Lua event handlers
  - Support for event objects with coordinates, button data, element ID
  - Auto-mark state dirty after event execution for UI updates

- **Interactive UI Elements**
  - Added clickable buttons with Lua event handlers
  - Implemented `@click` directives on START GAME, RESTART, and MAIN MENU buttons
  - Created Lua event handlers in fps.lua (onStartGame, onRestart, onMainMenu)
  - Added button hover effects (green glow, background highlight)
  - UI now supports both mouse clicks and keyboard shortcuts
  - Fixed race condition by setting event handlers before LoadHTML()

- **Input System Integration**
  - Extended WindowManager InputEvent to support position data
  - Click events now include vec3(x, y, button) for mouse button tracking
  - Added HTMLRendererMT Lua bindings (HandleClickEvent, UpdateHoverState)
  - Created OnClick and OnCursorMove handlers in input.lua
  - Full event flow: GLFW → WindowManager → Lua → HTMLRendererMT → ReactiveUI

- **Rendering Fixes**
  - Fixed HTML rendering coordinate system and text positioning
  - Corrected viewport transformation for proper UI alignment

- **Platform Support**
  - Added ARM64 Mac build instructions to CLAUDE.md and README
  - Documented Python 3.13 ARM64 integration for Apple Silicon
  - Added CMake command examples for forcing ARM64 Python on M1/M2 Macs

### January 2, 2026
- **FreeType Glyph Rendering Fix**
  - Fixed corrupted glyph rendering (especially 'E' character)
  - Added FT_LOAD_NO_HINTING flag to prevent aggressive hinting corruption
  - Implemented proper bitmap pitch handling with row-by-row copy
  - Added support for negative pitch (bottom-up bitmaps)
  - Added pixel mode validation for grayscale bitmaps
  - Significantly improved text rendering quality

- **Documentation Cleanup**
  - Removed obsolete BUILD_NOTES.md
  - Updated CLAUDE.md with latest architecture details
  - Improved HTML/CSS template documentation
  - Added event handling system documentation
  - Consolidated MULTITHREADING.md into comprehensive UI_SYSTEM.md

### January 3, 2026
- **Editor Phase 1 Implementation**
  - Created standalone `imhotep-editor` executable
  - Basic HTML/CSS UI with three-panel layout (Scene Hierarchy, Viewport, Inspector)
  - ESC key to quit editor
  - Dark theme UI (VS Code-inspired)
  - Proper HiDPI/Retina display support
  - Logger initialization fix (resolved segfault at startup)

### January 8, 2026
- **Architecture Refactoring**
  - Split monolithic `App` class into `EngineCore` (common init) + `Game` (game loop)
  - Shared initialization between Game and Editor, reduced code duplication
  - New files: `EngineCore.h`, `EngineCore.cpp`, `Game.h`, `Game.cpp`

- **UI Event Coordinate Scaling Fix**
  - Fixed button clicks not working on Retina/HiDPI displays
  - Added coordinate scaling in `HandleClickEvent()` and `UpdateHoverState()`
  - Buttons and interactive elements now work correctly on all display types

- **Rendering Fixes**
  - Fixed viewport and camera projection to use framebuffer size
  - Window resize now correctly updates camera projection matrix

### January 12, 2026
- **HierarchySystem for Transform Pipeline**
  - Added `HierarchySystem` for proper parent-child transform composition
  - Computes world matrices using matrix multiplication (fixes incorrect position composition)
  - Supports multi-level hierarchies (grandparents, etc.)
  - Clear system boundaries: scripts modify local transforms, HierarchySystem computes world transforms
  - New files: `HierarchySystem.h`, `HierarchySystem.cpp`

- **Input Event Queue Improvements**
  - Updated input event handling for better UI reactivity
  - Transform pipeline updates for smoother animations

### January 13, 2026
- **Documentation Cleanup**
  - Removed "current status" and "future work" references from all documentation
  - Removed timeline estimates from implementation phases
  - Updated all documentation dates


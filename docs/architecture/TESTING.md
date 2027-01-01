# Testing

Tests are CTest targets registered in `CMakeLists.txt` (built when `IMHOTEP_BUILD_TESTS=ON`, the default). List them with `ctest --test-dir build -N`.

```sh
ctest --test-dir build --output-on-failure                                        # all
ctest --test-dir build --output-on-failure -E '^(engine\.smoke|engine\.click)$'   # headless only
xvfb-run -a ctest --test-dir build --output-on-failure                            # all, headless Linux
```

`engine.smoke` and `engine.click` open a real window and OpenGL context, so they need a display (or Xvfb on Linux). Everything else is headless. `engine.crash-handler` is POSIX-only.

## C++ tests

`tests/*.cpp` use [doctest](https://github.com/doctest/doctest). A failure prints the file, line, both values and the message, and later checks still run. Each file builds into its own executable, because many tests share engine singletons. Run one directly to pick test cases:

```sh
cd build
./imhotep-engine-tests -ltc                       # list test cases
./imhotep-engine-tests -tc="ExpressionCache*"     # run some of them
```

- `CHECK` for what a test verifies; `REQUIRE` for a step the rest of the test case needs. Add `_MESSAGE` when the expression doesn't explain itself.
- Split `a && b` into two checks, so the failure shows which half broke.
- Pass message parts separated by commas (`"loop ", i`), and wrap a `const char *` variable in `std::string(...)`, or it prints as `1`.
- `tests/support/` has the shared pieces: a default `main()`, `RunLoggedTests()` for code that logs, `RegistryFixture`, `TemporaryDirectory`, `ReadFile`/`WriteFile` and glm printing.

Not doctest: `engine.smoke`, `engine.click` and the render tests are modes of the real programs, and the `*.py` tests drive executables and the MCP server from outside.

## Scene checks and play runs

For any game's scenes, by hand or through the [MCP tools](../guides/MCP_SERVER.md) `check_scene` and `play_scene`. From `build/`:

```sh
./imhotep-scene-inspect --check ../res scenes/tests/Broken.yaml   # every mistake in the file; runs no Lua
./imhotep --scene scenes/tests/PlayScriptError.yaml --play 300    # 300 ticks (5 s), then a report
```

For a game [in its own folder](../guides/WORKFLOWS.md#make-a-game-in-its-own-folder), add the folder: `./imhotep-scene-inspect --check ../res scenes/Main.yaml <folder>` and `./imhotep --game <folder> --play 300`.

The check covers YAML and scene structure, component types and fields, missing files, light names, Lua syntax and, for a game with its own folder, its [data tables](DATA_TABLES.md#mistakes). Each line is `file:line: object: message`.

### Play runs

`--play` loads the scene in a hidden window and runs the simulation as fast as it goes, without drawing. The report holds each script log line, warning and error with its tick, the named objects that moved, and a result. Any error makes it `FAILED` (exit code 1). The full engine log still goes to the usual log file.

- **Repeatable**: the same scene, ticks and `--play-seed` (default 1) give the same report, so two reports can be compared with `diff`. Keep it that way: no `os.time()` or `os.clock()` in game logic, and no `pairs()` over keys that are tables or functions, whose order still varies. String and number keys are safe.
- **Test a rule**: add a scene with an extra `LuaScript` object that sets things up, calls `log_error(...)` when something is wrong, and `GameManager.window:CloseWindow()` when it's done. Play runs send no keys or clicks.
- **Pause and speed**: a tick is one tick at any `SetSimulationSpeed`. A play run ends early if the game pauses itself, because no input will resume it.
- **Repeats**: a message logged on consecutive ticks is written once and counted at the end.
- **Needs OpenGL**: loading compiles shaders, so headless Linux needs `xvfb-run -a`. To see the scene, use `--capture-frame`.

`mcp.scene-inspect-boundaries` and `render.play-runs` test these on the scenes in `res/scenes/tests/`, and on a copy of `examples/game-folder` outside the repository.

## Render tests

Golden-image tests (CTest label `render`) draw a fixed frame and compare it with a checked-in reference image:

| Test | Frame |
|---|---|
| `render.terrain-peaks` | VaporQube's sky and ground with the `peaks` terrain and the terrain sliders, frame 30 (`--config ../res/conf/terrain_demo.yaml`) |
| `render.vaporqube-scenario` | VaporQube, seed 1, scenario tick 4 (`--scenario-test`) |
| `render.graphics-demo` | Shapes turning over a floor under a lamp and a sun that casts shadows, tick 160 (`--config ../res/conf/graphics_demo.yaml`; run it without `--capture-frame` to watch) |
| `render.flat-view` | Equal blocks in rows from a fixed angle without perspective, with shadows, tick 10 (`--config ../res/conf/graphics_demo.yaml --scene scenes/tests/FlatView.yaml`) |
| `render.pictures-demo` | Pictures that cover each other and a 3D block, tick 102 (`--config ../res/conf/pictures_demo.yaml`) |
| `render.many-lights` | Shapes with a lamp each, a floor without one and a glass pane, tick 80 (`--config ../res/conf/many_lights.yaml`) |
| `render.game-folder` | `examples/game-folder`, whose model and shader are its own, tick 40 (`--game ../examples/game-folder`) |
| `render.data-tables` | `examples/data-tables`, whose content comes from its tables, tick 40 (`--game ../examples/data-tables`) |
| `render.grid-demo` | Belts, miners, chests, arms and a mixer on a small grid, tick 240 (`--config ../res/conf/grid_demo.yaml`; run it without `--capture-frame` to watch) |
| `render.editor-selection` | Editor with `EditorTest.yaml` open and Cube1 selected (`imhotep-editor --render-capture`) |
| `render.effects-demo` | Shapes with the presets Neon glow and Old TV, tick 60 (`--config ../res/conf/effects_demo.yaml`) |
| `render.editor-effects` | The same scene in the editor, with the Effects tab open (`--render-capture-tab effects`) |
| `render.editor-code` | The same with the shader panel open (`--render-capture-tab code`) |
| `render.editor-ui` | The UI pages view with VaporQube's page (`--render-capture-tab ui`) |
| `render.editor-tables` | The data tables view with a table of `examples/data-tables` (`--render-capture-tab tables --render-capture-select things`) |
| `render.editor-hidpi` | The frame of `render.editor-selection` with 2 pixels per window unit, as on a Retina display (`--simulate-pixel-ratio 2`) |

```sh
scripts/render-tests.sh            # build, run, compare
scripts/render-tests.sh --update   # replace the references with fresh captures (review, then commit)
scripts/render-tests.sh -R editor  # extra arguments go to ctest
```

On Linux without a display the script uses `xvfb-run`. The virtual display needs `-noreset`: without it, it restarts whenever a test closes its window, and the next window sometimes finds no display. A failure leaves `actual.png`, `diff.png` (changed pixels in magenta) and `compare.png` (reference | actual | diff) in `build/render-tests/<test>/`.

`render.grid-demo-controls` plays the grid demo with test keys and a test mouse: it walks, builds, saves and loads. `render.vaporqube-glow` is the VaporQube frame again with `--glow 2`, and `render.screen-effects` checks effects by numbers on simple shapes. `./imhotep-screen-effects-tests -ns -tc="Cost*"` (from `build/`) prints what Bloom and the preset Old TV cost per frame on your machine.

`render.editor-play` plays a small game inside the editor: unsaved edits, keys and clicks, pause and single ticks, script errors, a crash and a hang. `editor.view-link` tests the connection between the two without a window.

`render.window-mode` opens a window, fills the screen with it for a moment and changes the size of its UI.

- **References per platform**: `tests/render/references/<linux|macos|windows>/<test>.png`. macOS draws with a different GPU, fonts and Retina scale, so its frames can't match Linux's. A platform with no reference yet reports the test as skipped; run `--update` there once and commit the images.
- **Linux uses software OpenGL** (Mesa llvmpipe, forced through `LIBGL_ALWAYS_SOFTWARE`), the same renderer as CI, so results don't depend on the local GPU. Runs are pixel-exact; the default tolerance (channel change over 8 on more than 0.02% of pixels) only absorbs small driver updates.
- **Intended visual changes** (new UI style, shader changes): run `--update` and commit the new references in the same PR, so the reviewer sees the image change.
- **Adding a test**: give the executable a mode that draws a fixed frame and saves it (see `Editor::RunRenderCapture` and `FrameCapture`), then register it with `imhotep_add_render_test()` in `CMakeLists.txt` (`cmake/RenderTests.cmake` documents the arguments). Anything random must be seeded and time must come from fixed steps.

## Editor window tests

`render.editor-window` (`tests/EditorWindowTests.cpp`) opens the real editor, finds buttons by their handler and sends clicks, drags and keys through `WindowManager`'s input handlers (`SendTestMouseButton`, `SendTestKey`), then checks the editor's state. It compares no pictures. `SetSimulatedPixelRatio(2)` makes the window behave as on a Retina display, so run size and click tests at both 1 and 2. A new button or menu item needs no new test to be checked for a missing handler.

## CI

`.github/workflows/ci.yml` runs on pull requests (and manual dispatch) on Ubuntu 24.04. It builds, runs the headless suite, runs the render tests under Xvfb with software OpenGL (uploading the diff images when they fail), and runs the MCP protocol tests ([MCP server](../guides/MCP_SERVER.md#tests)). Changes to only `*.md` or `docs/` skip CI. There are no macOS runners, and `engine.smoke` and `engine.click` are not run in CI, so run them locally before merging UI or rendering changes. Ubuntu is pinned to 24.04 because the bundled yaml-cpp does not compile with GCC 15.

## Click test

`VaporQube::RunClickTest()` (`src/games/vaporqube/VaporQubeTests.cpp`) finds the rendered bounds of the `onStartGame` button, dispatches a click at its center through the renderer hit test, and checks that Lua state changed. It does not generate an operating-system mouse event. `VaporQube::RunScenarioTest()` in the same file backs `--scenario-test`.

## Adding tests

- Add a `TEST_CASE` to the file that covers the area. For a new file, copy a small one such as `tests/ScenarioInputTests.cpp` and link its executable to `imhotep_test_support`.
- Prefer a headless target. Use a display test only when a real window, OpenGL context, or rendered HTML is required, and add it to the `-E` exclusion in CI.
- Game-specific test code goes in `src/games/<game>/`, which is linked into the game executable, not `core`.
- Register targets in `CMakeLists.txt`.

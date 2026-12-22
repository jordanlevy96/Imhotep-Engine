# Testing

Tests are CTest targets registered in `CMakeLists.txt` (built when `IMHOTEP_BUILD_TESTS=ON`, the default). List them with `ctest --test-dir build -N`.

```sh
ctest --test-dir build --output-on-failure                                        # all
ctest --test-dir build --output-on-failure -E '^(engine\.smoke|engine\.click)$'   # headless only
xvfb-run -a ctest --test-dir build --output-on-failure                            # all, headless Linux
```

`engine.smoke` and `engine.click` open a real window and OpenGL context, so they need a display (or Xvfb on Linux). Everything else is headless. `engine.crash-handler` is POSIX-only.

## Render tests

Golden-image tests (CTest label `render`) draw a fixed frame and compare it with a checked-in reference image:

| Test | Frame |
|---|---|
| `render.vaporqube-scenario` | VaporQube, seed 1, scenario tick 4 (`--scenario-test`) |
| `render.editor-selection` | Editor with `EditorTest.yaml` open and Cube1 selected (`imhotep-editor --render-capture`) |

```sh
scripts/render-tests.sh            # build, run, compare
scripts/render-tests.sh --update   # replace the references with fresh captures (review, then commit)
scripts/render-tests.sh -R editor  # extra arguments go to ctest
```

On Linux without a display the script uses `xvfb-run`. A failure leaves `actual.png`, `diff.png` (changed pixels in magenta) and `compare.png` (reference | actual | diff) in `build/render-tests/<test>/`.

- **References per platform**: `tests/render/references/<linux|macos|windows>/<test>.png`. macOS draws with a different GPU, fonts and Retina scale, so its frames can't match Linux's. A platform with no reference yet reports the test as skipped; run `--update` there once and commit the images.
- **Linux uses software OpenGL** (Mesa llvmpipe, forced through `LIBGL_ALWAYS_SOFTWARE`), the same renderer as CI, so results don't depend on the local GPU. Runs are pixel-exact; the default tolerance (channel change over 8 on more than 0.02% of pixels) only absorbs small driver updates.
- **Intended visual changes** (new UI style, shader changes): run `--update` and commit the new references in the same PR, so the reviewer sees the image change.
- **Adding a test**: give the executable a mode that draws a fixed frame and saves it (see `Editor::RunRenderCapture` and `FrameCapture`), then register it with `imhotep_add_render_test()` in `CMakeLists.txt` (`cmake/RenderTests.cmake` documents the arguments). Anything random must be seeded and time must come from fixed steps.

## CI

`.github/workflows/ci.yml` runs on pull requests (and manual dispatch) on Ubuntu 24.04. It builds, runs the headless suite, runs the render tests under Xvfb with software OpenGL (uploading the diff images when they fail), and runs the MCP protocol tests ([MCP server](../guides/MCP_SERVER.md#tests)). Changes to only `*.md` or `docs/` skip CI. There are no macOS runners, and `engine.smoke` and `engine.click` are not run in CI, so run them locally before merging UI or rendering changes. Ubuntu is pinned to 24.04 because the bundled yaml-cpp does not compile with GCC 15.

## Click test

`VaporQube::RunClickTest()` (`src/games/vaporqube/VaporQubeTests.cpp`) finds the rendered bounds of the `onStartGame` button, dispatches a click at its center through the renderer hit test, and checks that Lua state changed. It does not generate an operating-system mouse event. `VaporQube::RunScenarioTest()` in the same file backs `--scenario-test`.

## Adding tests

- Prefer a headless target. Use a display test only when a real window, OpenGL context, or rendered HTML is required, and add it to the `-E` exclusion in CI.
- Game-specific test code goes in `src/games/<game>/`, which is linked into the game executable, not `core`.
- Register targets in `CMakeLists.txt`.

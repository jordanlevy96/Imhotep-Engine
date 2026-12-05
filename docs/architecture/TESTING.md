# Testing

Tests are CTest targets registered in `CMakeLists.txt` (built when `IMHOTEP_BUILD_TESTS=ON`, the default). List them with `ctest --test-dir build -N`.

```sh
ctest --test-dir build --output-on-failure                                        # all
ctest --test-dir build --output-on-failure -E '^(engine\.smoke|engine\.click)$'   # headless only
xvfb-run -a ctest --test-dir build --output-on-failure                            # all, headless Linux
```

`engine.smoke` and `engine.click` open a real window and OpenGL context, so they need a display (or Xvfb on Linux). Everything else is headless. `engine.crash-handler` is POSIX-only.

## CI

`.github/workflows/ci.yml` runs on pull requests (and manual dispatch) on Ubuntu 24.04. It builds, runs the headless suite, and runs the MCP protocol tests ([MCP server](../guides/MCP_SERVER.md#tests)). Changes to only `*.md` or `docs/` skip CI. There are no macOS runners, and the display tests are not run in CI, so run them locally before merging UI or rendering changes. Ubuntu is pinned to 24.04 because the bundled yaml-cpp does not compile with GCC 15.

## Click test

`VaporQube::RunClickTest()` (`src/games/vaporqube/VaporQubeTests.cpp`) finds the rendered bounds of the `onStartGame` button, dispatches a click at its center through the renderer hit test, and checks that Lua state changed. It does not generate an operating-system mouse event. `VaporQube::RunScenarioTest()` in the same file backs `--scenario-test`.

## Adding tests

- Prefer a headless target. Use a display test only when a real window, OpenGL context, or rendered HTML is required, and add it to the `-E` exclusion in CI.
- Game-specific test code goes in `src/games/<game>/`, which is linked into the game executable, not `core`.
- Register targets in `CMakeLists.txt`.

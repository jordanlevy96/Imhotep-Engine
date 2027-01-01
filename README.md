# Imhotep Engine

Imhotep is an experimental C++17/OpenGL game engine with a custom ECS, Lua gameplay scripting, optional embedded Python, and a declarative HTML/CSS UI. The included game is **VaporQube**.

Documentation: [index](docs/INDEX.md) · [architecture](docs/architecture/CURRENT_ARCHITECTURE.md) · [workflows](docs/guides/WORKFLOWS.md) · [runtime contracts](docs/architecture/API_CONTRACTS.md) · [editor](docs/architecture/EDITOR.md) · [testing](docs/architecture/TESTING.md) · [MCP server](docs/guides/MCP_SERVER.md)

## Prerequisites

- CMake 3.12+ and a C++17 compiler
- OpenGL and FreeType development packages
- Python 3 development files (unless `IMHOTEP_ENABLE_PYTHON=OFF`)
- Submodules: `git submodule update --init --recursive` (GLM, litehtml, Lua/sol2, pybind11, yaml-cpp; GLAD is vendored). CMake fetches Quill, GLFW and, for tests, doctest.

macOS (Homebrew):

```sh
brew install cmake freetype
```

Ubuntu 24.04:

```sh
sudo apt-get install cmake g++ pkg-config python3-dev libfreetype6-dev libgl-dev \
  libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libwayland-dev libxkbcommon-dev
```

The bundled yaml-cpp does not compile with GCC 15 (the default on Ubuntu 26.04); use GCC 14 or earlier.

## Build

From the repository root:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel
```

| CMake variable | Default | Purpose |
|---|---|---|
| `IMHOTEP_GAME_NAME` | `imhotep` | Game executable name |
| `IMHOTEP_GAME_CONFIG` | `games/vaporqube/conf/settings.yaml` | Default game config, relative to `res/` |
| `IMHOTEP_ENABLE_PYTHON` | `ON` | Embedded Python (`OFF` for a Lua-only build) |
| `IMHOTEP_BUILD_TESTS` | `ON` | CTest targets |
| `IMHOTEP_LOG_LEVEL` | `Info` | Default log level |
| `IMHOTEP_BUILD_BUNDLE`, `IMHOTEP_BUNDLE_PYTHON` | `OFF` | macOS app bundle and bundled Python (used by `scripts/export.sh`) |

## Run

Run from `build/` so resources resolve at `../res/`. Both executables need a display and OpenGL.

```sh
cd build
./imhotep                # game
./imhotep-editor         # editor; Play (Ctrl/Cmd+P) runs the open scene inside it
./imhotep-editor --scene ../res/games/vaporqube/scenes/Scene.yaml   # editor with VaporQube open
./imhotep --game ../examples/game-folder          # a game that has its own folder, anywhere
./imhotep-editor --game ../examples/game-folder   # the same in the editor
```

A game can live outside this repository: [what its folder needs](docs/guides/WORKFLOWS.md#make-a-game-in-its-own-folder).

| Option | Applies to | Effect |
|---|---|---|
| `--game <folder>` | game, editor | Open the game in this folder, with its `conf/settings.yaml` |
| `--config <path>` | game | Use another game config |
| `--scene <path>` | game | Load this scene (relative to the game's folder or `res/`) instead of the config's |
| `--glow <strength>` | game | Use this strength for the scene's bloom ([screen effects](docs/architecture/API_CONTRACTS.md#screen-effects)), adding one if it has none; 0 is none |
| `--play <ticks>` [`--play-seed <n>`] [`--play-log <file>`] | game | Play with no window and print a [log by tick](docs/architecture/TESTING.md#play-runs) |
| `--log-level <level>` | game, editor | Override log level (`trace_l3` … `critical`, `off`); also `IMHOTEP_LOG_LEVEL` env var. Flag beats env var beats CMake default |
| `--smoke-test`, `--click-test` | game | Run the display-backed test modes used by CTest |
| `--scenario-test [--scenario-seed <n>]` | game | Run the seeded VaporQube input scenario |
| `--scenario-capture-dir <dir>` with `--scenario-capture-tick <1..5>` (up to 4) or `--scenario-capture-video-frames <1..300>` | game | Save scenario frames as JPEGs to an existing directory |
| `--mcp-snapshot-socket <path>` | editor | Serve live scene snapshots to the [MCP server](docs/guides/MCP_SERVER.md) |
| `--scene <path>` | editor | Open this scene file (a path from `build/`) at the start |
| `--simulate-pixel-ratio <1..4>` | editor | Lay the UI out as on a Retina/HiDPI display with that many pixels per window unit (tests) |
| `--render-capture <file.ppm>` [`--render-capture-select <name>`] [`--render-capture-tab <light|effects|code|ui|tables>`] [`--render-capture-frames <n>`] | editor | Draw fixed frames, save the last one and exit (render tests) |

On a crash, both executables print a stack trace to stderr and the log; see [Logging](docs/guides/CODE_CONVENTIONS.md#logging).

## Test

```sh
ctest --test-dir build --output-on-failure
```

`engine.smoke` and `engine.click` need a display; on headless Linux use `xvfb-run -a ctest --test-dir build`. CI runs everything else on Ubuntu 24.04 for pull requests. See [Testing](docs/architecture/TESTING.md).

Render tests compare a VaporQube frame and the editor against reference images:

```sh
scripts/render-tests.sh            # compare (headless Linux needs xvfb); diffs land in build/render-tests/<test>/compare.png
scripts/render-tests.sh --update   # accept an intended visual change, then commit the new images
```

## Package

```sh
./scripts/export.sh --game vaporqube [--skip-python]
```

Writes a `.dmg` (macOS), `.tar.gz` (Linux), or `.zip` (Windows) to `dist/`. Pushing a `v*` tag builds Linux and Windows releases on GitHub.

## Content policy

AI tools assist development and technical design. Project assets are human-created or permissively licensed, and attributed in [REFERENCES.md](REFERENCES.md).

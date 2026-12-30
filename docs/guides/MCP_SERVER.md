# MCP server

`tools/mcp/imhotep_server.py` is a local [Model Context Protocol](https://modelcontextprotocol.io/specification/2025-11-25/basic/transports) server built on the official [Python SDK](https://github.com/modelcontextprotocol/python-sdk) (pinned in `tools/mcp/uv.lock`). It uses stdio only: stdout carries protocol messages and diagnostics go to stderr. It never launches the Editor.

Run all commands below from the repository root.

## Read-only mode

Exposes `inspect_scene`, `check_scene` and `list_resources`. `check_scene` lists every mistake in a saved scene with its file and line (see [Scene checks](../architecture/TESTING.md#scene-checks-and-play-runs)); its path is relative to the resource root. `inspect_scene` reads saved scene YAML through the C++ `SceneDocument` (via the `imhotep-scene-inspect` helper); it does not see unsaved Editor state, run Lua, touch the Registry, or write files.

```sh
cmake --build build --target imhotep-scene-inspect --parallel 1
uv sync --project tools/mcp
uv run --project tools/mcp python tools/mcp/imhotep_server.py \
  --project-root "$PWD" --resource-root "$PWD/res" \
  --scene-helper "$PWD/build/imhotep-scene-inspect" \
  --read-only
```

`--project-root` bounds scene paths and `--resource-root` must lie inside it. Both are resolved at startup; per-call paths that traverse or symlink outside them are rejected.

For a game [in its own folder](WORKFLOWS.md#make-a-game-in-its-own-folder), add `--game-root <folder>` (any mode). Scenes are then read and saved in that folder, files are looked up there before the resource root, and `play_scene` and `capture_game_frame` run that game.

## Session mode

Omit `--read-only` and add `--session-module-dir "$PWD/build"` to also expose headless, revision-checked, in-memory scene edit sessions. This needs the Python-enabled build and the `imhotep_scene_session` module built against the same Python ABI as the MCP environment. Find that interpreter with `uv python find --project tools/mcp` and configure CMake with `-DPython3_EXECUTABLE=<it>` if needed.

Session tools:

- `open_edit_session` (saved scene) or `create_edit_session` (new, unsaved scene); `inspect_edit_session`; `close_edit_session`
- `add_scene_object`, `rename_scene_object` ([what follows the new name](../architecture/EDITOR.md#renaming-and-deleting-objects)), `delete_scene_object`, `set_scene_position`, `set_scene_rotation` ([degrees](../architecture/API_CONTRACTS.md#scene-yaml))
- `set_scene_component` adds a `RenderComponent`, `Sprite`, `LuaScript` or `Lighting`, or changes fields on the existing one; a `null` field value removes that field. Resource paths and Lighting lights are validated. `remove_scene_component` removes one.
- `add_scene_effect`, `use_scene_effect_preset`, `set_scene_effect` (settings, and `enabled`), `move_scene_effect` and `remove_scene_effect` edit the scene's [screen effects](../architecture/API_CONTRACTS.md#screen-effects), by their place in the `effects` that every edit returns.
- `undo_scene_edit`, `redo_scene_edit` (every edit above), `undo_scene_position` (older, position only)
- `save_edit_session` writes the scene: to its own file, or to `scene_path` (a `.yaml` under the project root whose folder exists). Replacing a different existing file needs `overwrite: true`. Undo history survives a save. Comments and layout stay ([Saving](../architecture/EDITOR.md#saving)).

Every edit and save takes the current `expected_revision`; object tools take the session's opaque object handle. Edits go through the same `SceneSession` as the Editor and stay in memory until saved. A renamed object, or a deleted one that undo restores, gets a new handle.

## Stress benchmark

Add `--stress-bench "$PWD/build/imhotep-stress-bench"` (any mode) to expose `run_stress_benchmark`. It builds a seeded scene of thousands of entities headless, runs it for N fixed 60 Hz ticks, and returns JSON with ms per tick (mean, p50, p95, max) and entity counts for `ScriptSystem`, `TweenSystem` and `HierarchySystem`, plus the whole tick. It runs in its own process and writes no files. With `render: true` it opens a window (needs a display; on headless Linux, `xvfb-run`), draws every entity as a lit cube each tick, and adds `RenderSystem` (CPU time issuing draw calls) and `GpuFinish` (waiting for the GPU) plus a `render` block naming the GL renderer.

Arguments (all optional): `entities` (default 5000, up to 200000), `ticks` (300), `warmup_ticks` (10), `scripted_percent` (20), `tweened_percent` (50), `children_per_root` (4), `seed` (1), `render` (false). The same numbers work as flags on the executable, e.g. `./build/imhotep-stress-bench --entities 20000 --ticks 600`, or `--render [--width N] [--height N]` (default 1280x720). `--render --shadows` adds a sun and times its shadow map as `ShadowMap`. `--render --sprites` draws pictures that play frames, from four files, in place of the cubes, and with `--shadows` each with its shadow. Engine and driver messages go to stderr, so stdout stays JSON; note that `xvfb-run` merges stderr into stdout, so redirect inside it: `xvfb-run -a sh -c './imhotep-stress-bench --render 2>/dev/null'`.

## Play a scene

Add `--game-binary "$PWD/build/imhotep"` (any mode) to expose `play_scene`. It runs the game in its own process with no visible window for `ticks` fixed ticks (default 600, 10 seconds of game time; up to 216000) and returns the [play run](../architecture/TESTING.md#play-runs) report: script logs, warnings and errors by tick, objects that moved, and `result: OK` or `result: FAILED`. `seed` (default 1) makes a run repeatable. `scene_path` works as in `capture_game_frame`. Reports longer than `max_lines` (default 200) keep their start, end and errors. A run still going after 90 seconds is stopped, and the log so far is returned.

## Game frame

The same `--game-binary` exposes `capture_game_frame`. It runs the game in its own process from that binary's folder, plays `frames` fixed 60 Hz frames (default 30, up to 600) and returns the next frame as a PNG image. `scene_path` (optional) is a saved scene YAML under the resource root; without it the game's start scene runs. Like Play, it uses saved files only and writes no project files. On Linux with no display it runs under `xvfb-run` with software OpenGL. The same capture works by hand: `./imhotep [--scene scenes/EditorTest.yaml] --capture-frame shot.png [--capture-frames 30]` from `build/`.

## Live Editor

The Editor can answer snapshot requests for its currently authored (possibly unsaved) scene, and apply edits to it, over a same-user Unix-domain socket. It is off unless started with `--mcp-snapshot-socket`; Windows is not supported. The socket path must be absolute, inside an existing directory owned by the current user with mode `0700`, and its parent must not traverse a symlink. The Editor removes the socket on shutdown.

From `build/`:

```sh
snapshot_dir="$(mktemp -d "${TMPDIR:-/tmp}/imhotep-snapshot.XXXXXX")"
chmod 700 "$snapshot_dir"
socket_path="$(cd "$snapshot_dir" && pwd -P)/editor.sock"   # pwd -P: /tmp is a symlink on macOS
./imhotep-editor --mcp-snapshot-socket "$socket_path"
```

Once a scene is open, start the server in session mode with `--editor-snapshot-socket "$socket_path"`. Only then are the live tools registered; none are available in read-only mode.

- `inspect_editor_scene`: the open scene's YAML, `document_identity` and `revision`, labeled as live and possibly unsaved.
- `set_editor_position`: moves an object in the open scene. It shows in the viewport and inspector at once.
- `undo_editor_edit`, `redo_editor_edit`: step the Editor's own history, whoever made the edit.
- `capture_editor_view`: a PNG screenshot of the scene viewport (`region: "viewport"`, default) or the whole Editor window (`"window"`), including unsaved edits. An agent can move something and look at the result.
- `read_editor_timing`: FPS and ms per frame (mean, p50, p95, max) over the last 600 frames for the whole frame and `TweenSystem`, `HierarchySystem`, `SceneViewport`, `EditorUI`, `UIEditorPreview` and `SwapBuffers`. These are CPU times on the Editor thread; render entries measure GL submission, not GPU time.

Edits take the `document_identity` and `expected_revision` from the last inspect or edit, and are refused if the person changed the scene or opened another one since. Each MCP edit is one step in the Editor's undo history, so Ctrl/Cmd+Z undoes it. Nothing is saved.

Troubleshooting: don't loosen the directory's permissions to fix a bind failure. In a sandbox, `Operation not permitted` on bind/connect means the Editor and client need the host's local-socket access. XPC warnings on macOS alone don't mean startup failed; look for the Editor main-loop and snapshot IPC startup log lines.

### Socket protocol

The client sends one line, then half-closes its write side:

```
snapshot
edit/1 set_position <identity> <revision> <x> <y> <z> <object name to end of line>
edit/1 undo <identity> <revision>
edit/1 redo <identity> <revision>
capture/1 <viewport|window>
timing/1
```

The reply to every request is the scene after it starts with `IMHOTEP_SNAPSHOT/1 OK` plus byte lengths for the document identity, path, and YAML body (revision and dirty flag included), or `IMHOTEP_SNAPSHOT/1 ERROR` plus an error-body length. `capture/1` and `timing/1` answer `IMHOTEP_SNAPSHOT/1 DATA <png|json> <length>` followed by that many bytes (32 MiB at most). The Editor's main thread services requests; one not serviced within 1.5 seconds times out.

## Tests

```sh
uv sync --project tools/mcp
cmake --build build --target imhotep-scene-inspect imhotep_scene_session --parallel 1
uv run --project tools/mcp python tests/MCPReadOnlyProtocolTests.py build/imhotep-scene-inspect
uv run --project tools/mcp python tests/MCPProtocolTests.py build/imhotep-scene-inspect
uv run --project tools/mcp python tests/MCPActiveEditorProtocolTests.py build/imhotep-scene-inspect
uv run --project tools/mcp python tests/MCPStressBenchmarkProtocolTests.py build/imhotep-scene-inspect build/imhotep-stress-bench
uv run --project tools/mcp python tests/MCPFeedbackToolsProtocolTests.py build/imhotep-scene-inspect
```

These cover initialization, tool discovery, saved-scene and resource calls, malformed input, missing or invalid scenes, path boundaries, the live Editor snapshot and edit tools, the stress benchmark, and the play, screenshot and timing tools (against stand-ins, so no display is needed). CI runs the last four. The CTest suite also includes `mcp.scene-inspect-boundaries`, `perf.stress-benchmark`, `perf.stress-bench-cli`, `editor.snapshot-ipc` (binds a real owner-only socket and fails if it can't), `editor.snapshot-ipc-paths` (path validation only, no socket) and `mcp.feedback-tools` (crop, PNG, rolling timings). `render.play-runs` (render label, needs a display) plays the scenes in `res/scenes/tests/`. `render.feedback-tools-live` (render label, needs a display) runs the real game capture and asks a real Editor for screenshots and timings; its images stay in `build/feedback-captures/`. `perf.stress-bench-render` (render label, needs a display) runs the stress benchmark with `--render`.

# MCP server

`tools/mcp/imhotep_server.py` is a local [Model Context Protocol](https://modelcontextprotocol.io/specification/2025-11-25/basic/transports) server built on the official [Python SDK](https://github.com/modelcontextprotocol/python-sdk) (pinned in `tools/mcp/uv.lock`). It uses stdio only: stdout carries protocol messages and diagnostics go to stderr. It never launches the Editor.

Run all commands below from the repository root.

## Read-only mode

Exposes `inspect_scene` and `list_resources`. `inspect_scene` reads saved scene YAML through the C++ `SceneDocument` (via the `imhotep-scene-inspect` helper); it does not see unsaved Editor state, run Lua, touch the Registry, or write files.

```sh
cmake --build build --target imhotep-scene-inspect --parallel 1
uv sync --project tools/mcp
uv run --project tools/mcp python tools/mcp/imhotep_server.py \
  --project-root "$PWD" --resource-root "$PWD/res" \
  --scene-helper "$PWD/build/imhotep-scene-inspect" \
  --read-only
```

`--project-root` bounds scene paths and `--resource-root` must lie inside it. Both are resolved at startup; per-call paths that traverse or symlink outside them are rejected.

## Session mode

Omit `--read-only` and add `--session-module-dir "$PWD/build"` to also expose headless, revision-checked, in-memory scene edit sessions. This needs the Python-enabled build and the `imhotep_scene_session` module built against the same Python ABI as the MCP environment. Find that interpreter with `uv python find --project tools/mcp` and configure CMake with `-DPython3_EXECUTABLE=<it>` if needed.

Session tools: `open_edit_session`, `inspect_edit_session`, `set_scene_position`, `undo_scene_edit`, `redo_scene_edit`, `undo_scene_position` (older, position only) and `close_edit_session`. Changes take the current `expected_revision`. Nothing is written to disk.

## Stress benchmark

Add `--stress-bench "$PWD/build/imhotep-stress-bench"` (any mode) to expose `run_stress_benchmark`. It builds a seeded scene of thousands of entities headless, runs it for N fixed 60 Hz ticks, and returns JSON with ms per tick (mean, p50, p95, max) and entity counts for `ScriptSystem`, `TweenSystem` and `HierarchySystem`, plus the whole tick. It runs in its own process and writes no files. `RenderSystem` is not measured (it needs a GL context).

Arguments (all optional): `entities` (default 5000, up to 200000), `ticks` (300), `warmup_ticks` (10), `scripted_percent` (20), `tweened_percent` (50), `children_per_root` (4), `seed` (1). The same numbers work as flags on the executable, e.g. `./build/imhotep-stress-bench --entities 20000 --ticks 600`.

## Live Editor snapshots

The Editor can answer read-only snapshot requests for its currently authored (possibly unsaved) scene over a same-user Unix-domain socket. It is off unless started with `--mcp-snapshot-socket`; Windows is not supported. The socket path must be absolute, inside an existing directory owned by the current user with mode `0700`, and its parent must not traverse a symlink. The Editor removes the socket on shutdown.

From `build/`:

```sh
snapshot_dir="$(mktemp -d "${TMPDIR:-/tmp}/imhotep-snapshot.XXXXXX")"
chmod 700 "$snapshot_dir"
socket_path="$(cd "$snapshot_dir" && pwd -P)/editor.sock"   # pwd -P: /tmp is a symlink on macOS
./imhotep-editor --mcp-snapshot-socket "$socket_path"
```

Once a scene is open, start the server in session mode with `--editor-snapshot-socket "$socket_path"`. Only then is `inspect_editor_scene` registered; its result is labeled as a live, possibly unsaved snapshot. It is not available in read-only mode.

Troubleshooting: don't loosen the directory's permissions to fix a bind failure. In a sandbox, `Operation not permitted` on bind/connect means the Editor and client need the host's local-socket access. XPC warnings on macOS alone don't mean startup failed; look for the Editor main-loop and snapshot IPC startup log lines.

### Socket protocol

The client sends exactly `snapshot\n`, then half-closes its write side. The reply starts with `IMHOTEP_SNAPSHOT/1 OK` plus byte lengths for the document identity, path, and YAML body, or `IMHOTEP_SNAPSHOT/1 ERROR` plus an error-body length. The Editor's main thread services requests; one not serviced within 1.5 seconds times out.

## Tests

```sh
uv sync --project tools/mcp
cmake --build build --target imhotep-scene-inspect imhotep_scene_session --parallel 1
uv run --project tools/mcp python tests/MCPReadOnlyProtocolTests.py build/imhotep-scene-inspect
uv run --project tools/mcp python tests/MCPProtocolTests.py build/imhotep-scene-inspect
uv run --project tools/mcp python tests/MCPActiveEditorProtocolTests.py build/imhotep-scene-inspect
uv run --project tools/mcp python tests/MCPStressBenchmarkProtocolTests.py build/imhotep-scene-inspect build/imhotep-stress-bench
```

These cover initialization, tool discovery, saved-scene and resource calls, malformed input, missing or invalid scenes, path boundaries, the live Editor snapshot, and the stress benchmark. CI runs the last three. The CTest suite also includes `mcp.scene-inspect-boundaries`, `perf.stress-benchmark`, `perf.stress-bench-cli`, `editor.snapshot-ipc` (binds a real owner-only socket and fails if it can't), and `editor.snapshot-ipc-paths` (path validation only, no socket).

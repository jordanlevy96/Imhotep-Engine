#!/usr/bin/env python3
"""Local MCP tools for saved files, headless sessions, live Editor inspection, screenshots and timings."""

import argparse
import importlib
import json
import numbers
from pathlib import Path
import subprocess
import sys
import threading
import uuid

from mcp.server.fastmcp import FastMCP
from mcp.types import ToolAnnotations
from project_files import (contained_path, contained_scene, contained_target,
                           list_resources as enumerate_resources)
from editor_snapshot_client import (SnapshotError, inspect_editor_scene as fetch_editor_snapshot,
                                    set_editor_position as send_editor_position,
                                    step_editor_history)
from stress_benchmark import register_stress_benchmark_tool
from feedback_tools import register_feedback_tools


def make_server(project_root: Path, resource_root: Path, helper: Path, session_module,
                editor_snapshot_socket: Path | None = None, read_only_only: bool = False,
                game_root: Path | None = None) -> FastMCP:
    """Build the local MCP server for saved-scene and optional Editor tools.

    Args:
        project_root: Root used to contain saved-scene paths.
        resource_root: Root used to enumerate resource files.
        helper: Scene inspection executable.
        session_module: Optional C++ SceneSession bindings, required in full mode.
        editor_snapshot_socket: Optional endpoint for live authored snapshots.
        read_only_only: Register only saved-file inspection and resource listing.
        game_root: Folder of a game that has its own. It then contains the saved-scene paths, and its files go
            before those of resource_root.

    Returns:
        Configured FastMCP server; the caller chooses and starts its transport.
    """
    server = FastMCP("Imhotep authored-scene tools")
    # What edit sessions look files up in. Read-only mode has neither sessions nor the binding.
    resources = str(resource_root)
    if game_root is not None:
        project_root = game_root
        if session_module is not None:
            resources = session_module.ResourceFolders(str(game_root), str(resource_root))
    sessions = {}
    sessions_lock = threading.RLock()
    read_only = ToolAnnotations(readOnlyHint=True, destructiveHint=False, idempotentHint=True, openWorldHint=False)
    in_memory = ToolAnnotations(readOnlyHint=False, destructiveHint=False, idempotentHint=False, openWorldHint=False)
    close_session = ToolAnnotations(readOnlyHint=False, destructiveHint=True, idempotentHint=False, openWorldHint=False)
    writes_file = ToolAnnotations(readOnlyHint=False, destructiveHint=True, idempotentHint=True, openWorldHint=False)
    scene_suffixes = {".yaml", ".yml"}

    def check_revision(expected_revision) -> None:
        if isinstance(expected_revision, bool) or not isinstance(expected_revision, int) or expected_revision < 0:
            raise ValueError("expected_revision must be a nonnegative integer")

    def session_state(session_id: str, entry) -> dict:
        """Refresh opaque handles after an edit that may add or remove objects, then describe the session."""
        session = entry["session"]
        known = {name: token for token, (name, _) in entry["handles"].items()}
        handles = {}
        for name, handle in session.object_handles():
            handles[known.get(name, uuid.uuid4().hex)] = (name, handle)
        entry["handles"] = handles
        return {
            "session_id": session_id,
            "revision": session.revision,
            "undo_depth": session.undo_depth,
            "redo_depth": session.redo_depth,
            "dirty": session.dirty,
            "scene_path": relative_scene_path(session),
            "objects": [{"name": name, "handle": token} for token, (name, _) in handles.items()],
            "effects": [{"index": index, "effect": name, "enabled": enabled}
                        for index, (name, enabled) in enumerate(session.effects)],
        }

    def relative_scene_path(session):
        """The session's file relative to the project root, or None before its first save."""
        if not session.path:
            return None
        path = Path(session.path)
        return path.relative_to(project_root).as_posix() if path.is_relative_to(project_root) else str(path)

    def add_session(session) -> dict:
        """Register a new session, enforcing the open-session limit. Caller holds sessions_lock."""
        if len(sessions) >= 16:
            raise ValueError("editing session limit reached; close an unused session")
        session_id = uuid.uuid4().hex
        sessions[session_id] = {"session": session, "handles": {}}
        return session_state(session_id, sessions[session_id])

    def lookup_object(entry, object_handle: str):
        target = entry["handles"].get(object_handle)
        if target is None:
            raise ValueError("object handle is invalid for this session; handles are session-local")
        return target[1]

    def object_edit(session_id: str, object_handle: str, expected_revision: int, edit) -> str:
        """Run one revision-checked edit on an object and return the refreshed session state."""
        check_revision(expected_revision)
        with sessions_lock:
            entry = lookup_session(session_id)
            edit(entry["session"], lookup_object(entry, object_handle))
            return json.dumps(session_state(session_id, entry), indent=2)

    def effect_edit(session_id: str, expected_revision: int, edit, *places) -> str:
        """Run one revision-checked edit on the list of screen effects and return the refreshed session state."""
        check_revision(expected_revision)
        if any(isinstance(place, bool) or not isinstance(place, int) or place < 0 for place in places):
            raise ValueError("places in the list of effects are integers from 0")
        with sessions_lock:
            entry = lookup_session(session_id)
            edit(entry["session"])
            return json.dumps(session_state(session_id, entry), indent=2)

    def lookup_session(session_id: str):
        entry = sessions.get(session_id)
        if entry is None:
            raise ValueError("editing session is unknown, closed, or expired after server restart")
        return entry

    @server.tool(annotations=read_only)
    def inspect_scene(scene_path: str) -> str:
        """Inspect a saved authored YAML scene under the project root. This does not read unsaved Editor state or execute Lua."""
        scene = contained_path(project_root, scene_path)
        if not scene.is_file() or scene.suffix.lower() not in {".yaml", ".yml"}:
            raise ValueError("scene path must be a regular YAML scene file")
        result = subprocess.run(
            [str(helper), str(project_root), str(scene.relative_to(project_root))],
            check=False,
            capture_output=True,
            text=True,
            timeout=10,
        )
        if result.returncode:
            raise ValueError(result.stderr.strip() or "scene inspection failed")
        return result.stdout

    @server.tool(annotations=read_only)
    def check_scene(scene_path: str) -> str:
        """Find every mistake in a saved scene before playing it: bad YAML, missing shader, model or script files, wrong light names, unknown component types and Lua syntax errors, one "file:line: object: message" per line, or "OK". scene_path is under the resource root (for example scenes/EditorTest.yaml), as in play_scene. Runs no Lua; use play_scene for errors that only show when the game runs."""
        scene = contained_scene(resource_root, scene_path, game_root)
        game = [] if game_root is None else [str(game_root)]
        result = subprocess.run([str(helper), "--check", str(resource_root), scene, *game],
                                check=False, capture_output=True, text=True, timeout=10)
        # Exit code 1 means the check ran and found problems, which is a result and not a tool failure.
        if result.returncode not in (0, 1):
            raise ValueError(result.stderr.strip() or "scene check failed")
        return result.stdout

    @server.tool(annotations=read_only)
    def list_resources() -> str:
        """List regular project resource files under the configured resource root; symlink escapes are omitted."""
        if game_root is None:
            return enumerate_resources(resource_root)
        game, engine = (json.loads(enumerate_resources(root)) for root in (game_root, resource_root))
        return json.dumps({"resources": list(dict.fromkeys(game["resources"] + engine["resources"])),
                           "truncated": game["truncated"] or engine["truncated"]}, indent=2)

    if editor_snapshot_socket is not None and not read_only_only:
        @server.tool(annotations=read_only)
        def inspect_editor_scene() -> str:
            """Inspect the live Editor's current authored scene, including unsaved state; distinct from saved-file and headless-session inspection."""
            try:
                snapshot = fetch_editor_snapshot(editor_snapshot_socket)
            except SnapshotError as exc:
                raise ValueError(str(exc)) from exc
            return json.dumps(snapshot, indent=2)

        def editor_edit_result(snapshot: dict) -> str:
            # The YAML is left out to keep replies small; inspect_editor_scene returns it.
            return json.dumps({
                "source": "live_editor_authored_snapshot",
                "document_identity": snapshot["document_identity"],
                "revision": snapshot["revision"],
                "dirty": snapshot["dirty"],
                "scene_path": snapshot["scene_path"],
                "saved_file": False,
            }, indent=2)

        @server.tool(annotations=in_memory)
        def set_editor_position(object_name: str, document_identity: str, expected_revision: int,
                                x: float, y: float, z: float) -> str:
            """Move an object in the live Editor's open scene; it shows at once and Ctrl/Cmd+Z undoes it. Pass the document_identity and revision from inspect_editor_scene or the previous edit. Does not save."""
            try:
                return editor_edit_result(send_editor_position(
                    editor_snapshot_socket, document_identity, expected_revision, object_name, x, y, z))
            except SnapshotError as exc:
                raise ValueError(str(exc)) from exc

        @server.tool(annotations=in_memory)
        def undo_editor_edit(document_identity: str, expected_revision: int) -> str:
            """Undo the newest edit in the live Editor's scene, whether a person or MCP made it. Does not save."""
            try:
                return editor_edit_result(step_editor_history(
                    editor_snapshot_socket, document_identity, expected_revision, redo=False))
            except SnapshotError as exc:
                raise ValueError(str(exc)) from exc

        @server.tool(annotations=in_memory)
        def redo_editor_edit(document_identity: str, expected_revision: int) -> str:
            """Redo the newest undone edit in the live Editor's scene. Does not save."""
            try:
                return editor_edit_result(step_editor_history(
                    editor_snapshot_socket, document_identity, expected_revision, redo=True))
            except SnapshotError as exc:
                raise ValueError(str(exc)) from exc

    # The first integration milestone intentionally has a narrower public surface:
    # saved files and resource names only. Keep the later in-memory authoring
    # tools available in the existing full server mode.
    register_session_tool = server.tool if not read_only_only else lambda **_kwargs: lambda function: function

    @register_session_tool(annotations=in_memory)
    def open_edit_session(scene_path: str) -> str:
        """Open a saved YAML scene as a headless in-memory editing session. This does not attach to the live Editor or write files."""
        scene = contained_path(project_root, scene_path)
        if not scene.is_file() or scene.suffix.lower() not in {".yaml", ".yml"}:
            raise ValueError("scene path must be a regular YAML scene file")
        with sessions_lock:
            session = session_module.SceneSession()
            session.open(str(scene))
            state = add_session(session)
            state["persistence"] = "in memory until save_edit_session; close or server restart discards unsaved edits"
            return json.dumps(state, indent=2)

    @register_session_tool(annotations=in_memory)
    def create_edit_session(scene_name: str) -> str:
        """Start a new, empty, unsaved scene in a headless editing session. Use save_edit_session with scene_path to write it."""
        with sessions_lock:
            session = session_module.SceneSession()
            session.create(scene_name)
            state = add_session(session)
            state["persistence"] = "in memory until save_edit_session; close or server restart discards unsaved edits"
            return json.dumps(state, indent=2)

    @register_session_tool(annotations=read_only)
    def inspect_edit_session(session_id: str) -> str:
        """Inspect the current revision, opaque object handles, and authored YAML in an open headless edit session."""
        with sessions_lock:
            entry = lookup_session(session_id)
            session = entry["session"]
            state = session_state(session_id, entry)
            state["scene_yaml"] = session.scene_yaml()
            return json.dumps(state, indent=2)

    @register_session_tool(annotations=in_memory)
    def set_scene_position(session_id: str, object_handle: str, expected_revision: int,
                           x: float, y: float, z: float) -> str:
        """Apply one expected-revision position edit to the session's in-memory authored scene; never saves or plays it."""
        if isinstance(expected_revision, bool) or not isinstance(expected_revision, int) or expected_revision < 0:
            raise ValueError("expected_revision must be a nonnegative integer")
        coordinates = (x, y, z)
        if any(isinstance(value, bool) or not isinstance(value, numbers.Real) for value in coordinates):
            raise ValueError("position coordinates must be numbers")
        with sessions_lock:
            entry = lookup_session(session_id)
            target = entry["handles"].get(object_handle)
            if target is None:
                raise ValueError("object handle is invalid for this session; handles are session-local")
            session = entry["session"]
            session.set_position(target[1], expected_revision, float(x), float(y), float(z))
            return json.dumps({"session_id": session_id, "revision": session.revision}, indent=2)

    @register_session_tool(annotations=in_memory)
    def set_scene_rotation(session_id: str, object_handle: str, expected_revision: int,
                           x: float, y: float, z: float) -> str:
        """Turn an object to these angles in degrees: around the world's X axis first, then Y, then Z. 0, 0, 0 is not turned. Undoable; no disk write occurs."""
        return object_edit(session_id, object_handle, expected_revision,
                           lambda session, handle: session.set_rotation(handle, expected_revision, x, y, z))

    @register_session_tool(annotations=in_memory)
    def undo_scene_position(session_id: str, object_handle: str, expected_revision: int) -> str:
        """Undo the most recent position edit for this handle in the in-memory session; no disk write occurs."""
        if isinstance(expected_revision, bool) or not isinstance(expected_revision, int) or expected_revision < 0:
            raise ValueError("expected_revision must be a nonnegative integer")
        with sessions_lock:
            entry = lookup_session(session_id)
            target = entry["handles"].get(object_handle)
            if target is None:
                raise ValueError("object handle is invalid for this session; handles are session-local")
            session = entry["session"]
            session.undo_position(target[1], expected_revision)
            return json.dumps({"session_id": session_id, "revision": session.revision}, indent=2)

    @register_session_tool(annotations=in_memory)
    def undo_scene_edit(session_id: str, expected_revision: int) -> str:
        """Undo the newest edit of any kind in the in-memory session; repeat to step further back. No disk write occurs."""
        check_revision(expected_revision)
        with sessions_lock:
            entry = lookup_session(session_id)
            entry["session"].undo(expected_revision)
            return json.dumps(session_state(session_id, entry), indent=2)

    @register_session_tool(annotations=in_memory)
    def redo_scene_edit(session_id: str, expected_revision: int) -> str:
        """Redo the newest undone edit in the in-memory session. A new edit clears the redo history. No disk write occurs."""
        check_revision(expected_revision)
        with sessions_lock:
            entry = lookup_session(session_id)
            entry["session"].redo(expected_revision)
            return json.dumps(session_state(session_id, entry), indent=2)

    @register_session_tool(annotations=in_memory)
    def add_scene_object(session_id: str, expected_revision: int, name: str) -> str:
        """Add an empty object at the origin. Names start with a letter or underscore and use letters, digits or underscores. Undoable; no disk write occurs."""
        check_revision(expected_revision)
        with sessions_lock:
            entry = lookup_session(session_id)
            entry["session"].add_object(expected_revision, name)
            return json.dumps(session_state(session_id, entry), indent=2)

    @register_session_tool(annotations=in_memory)
    def delete_scene_object(session_id: str, object_handle: str, expected_revision: int) -> str:
        """Delete an object and its components. Refused while another object uses it as its Lighting light. Undoable (the restored object gets a new handle); no disk write occurs."""
        return object_edit(session_id, object_handle, expected_revision,
                           lambda session, handle: session.remove_object(handle, expected_revision))

    @register_session_tool(annotations=in_memory)
    def rename_scene_object(session_id: str, object_handle: str, expected_revision: int, new_name: str) -> str:
        """Rename an object. Lighting components that use it as their light follow; Lua code that looks it up by name does not. Refused for an object with a script, because both share one name. Undoable (the object gets a new handle each time its name changes); no disk write occurs."""
        return object_edit(session_id, object_handle, expected_revision,
                           lambda session, handle: session.rename_object(handle, expected_revision, new_name))

    @register_session_tool(annotations=in_memory)
    def set_scene_component(session_id: str, object_handle: str, expected_revision: int,
                            component_type: str, fields: dict[str, str | int | float | bool | None]) -> str:
        """Add a component, or change fields on the object's existing one of that type. Types: RenderComponent (shader, model), Sprite (picture = a .png or .jpg under the resource root; optional columns, rows, frame, frames, fps, loop, pixelsPerUnit, pivotX, pivotY, facing camera|ground, flip, layer, smooth), LuaScript (script, optional shader/model, any other scalar settings), Lighting (shader, model, light = an earlier object's name). shader/model/script are paths under the resource root's shaders/, models/ and root. A null value removes a field. Undoable; no disk write occurs."""
        if not isinstance(fields, dict):
            raise ValueError("fields must be an object of field names to scalar values")
        return object_edit(session_id, object_handle, expected_revision,
                           lambda session, handle: session.set_component(
                               handle, expected_revision, resources, component_type, fields))

    @register_session_tool(annotations=in_memory)
    def remove_scene_component(session_id: str, object_handle: str, expected_revision: int,
                               component_type: str) -> str:
        """Remove the object's component of this type. Undoable; no disk write occurs."""
        return object_edit(session_id, object_handle, expected_revision,
                           lambda session, handle: session.remove_component(handle, expected_revision, component_type))

    @register_session_tool(annotations=in_memory)
    def add_scene_effect(session_id: str, expected_revision: int, effect: str) -> str:
        """Add a screen effect to the end of the scene's list. effect is the name of a file in the resource root's shaders/effects, without .shader (list_resources shows them), such as Bloom, Color, Lens, Lines, Noise, Pixels or Wave. Effects change the finished 3D picture in the order of the list. Undoable; no disk write occurs."""
        return effect_edit(session_id, expected_revision,
                           lambda session: session.add_effect(expected_revision, resources, effect))

    @register_session_tool(annotations=in_memory)
    def use_scene_effect_preset(session_id: str, expected_revision: int, preset: str, replace: bool = False) -> str:
        """Copy a ready-made list of screen effects into the scene, at the end of its list or, with replace=true, in place of it. preset is the name of a file in the resource root's shaders/effects/presets, without .yaml, such as OldTV. The effects are the scene's own afterwards, so tune them with set_scene_effect. Undoable as one step; no disk write occurs."""
        if not isinstance(replace, bool):
            raise ValueError("replace must be a boolean")
        return effect_edit(session_id, expected_revision, lambda session: session.use_effect_preset(
            expected_revision, resources, preset, replace))

    @register_session_tool(annotations=in_memory)
    def set_scene_effect(session_id: str, expected_revision: int, index: int,
                         fields: dict[str, int | float | bool | None]) -> str:
        """Change one screen effect, by its index in the session's effects. fields holds settings of its shader (the uniform lines that end in braces; a color is name.r, name.g and name.b) and "enabled", which false turns the effect off. A null value goes back to the shader's own. Undoable as one step; no disk write occurs."""
        if not isinstance(fields, dict):
            raise ValueError("fields must be an object of setting names to numbers, booleans or null")
        return effect_edit(session_id, expected_revision,
                           lambda session: session.set_effect(expected_revision, resources, index, fields), index)

    @register_session_tool(annotations=in_memory)
    def move_scene_effect(session_id: str, expected_revision: int, index: int, to_index: int) -> str:
        """Move a screen effect so that it ends up at to_index in the list. Undoable; no disk write occurs."""
        return effect_edit(session_id, expected_revision,
                           lambda session: session.move_effect(expected_revision, index, to_index), index, to_index)

    @register_session_tool(annotations=in_memory)
    def remove_scene_effect(session_id: str, expected_revision: int, index: int) -> str:
        """Remove a screen effect, by its index in the session's effects. Undoable; no disk write occurs."""
        return effect_edit(session_id, expected_revision,
                           lambda session: session.remove_effect(expected_revision, index), index)

    @register_session_tool(annotations=writes_file)
    def save_edit_session(session_id: str, expected_revision: int, scene_path: str | None = None,
                          overwrite: bool = False) -> str:
        """Write the session's scene to disk. Without scene_path it saves to the file it came from; a new scene needs scene_path (a .yaml path under the project root whose folder exists). Replacing a different existing file needs overwrite=true. Undo history is kept."""
        check_revision(expected_revision)
        if not isinstance(overwrite, bool):
            raise ValueError("overwrite must be a boolean")
        with sessions_lock:
            entry = lookup_session(session_id)
            session = entry["session"]
            current = Path(session.path) if session.path else None
            if scene_path is None:
                if current is None:
                    raise ValueError("this scene has never been saved; give scene_path")
                target = current
            else:
                target = contained_target(project_root, scene_path)
                if target.suffix.lower() not in scene_suffixes:
                    raise ValueError("scene_path must end in .yaml or .yml")
                if target.exists() and not target.is_file():
                    raise ValueError("scene_path must be a regular file")
                if target.exists() and target != current and not overwrite:
                    raise ValueError("another file already exists at scene_path; pass overwrite=true to replace it")
            session.save(expected_revision, str(target))
            return json.dumps(session_state(session_id, entry), indent=2)

    @register_session_tool(annotations=close_session)
    def close_edit_session(session_id: str) -> str:
        """Close a headless in-memory editing session and discard its unsaved edits."""
        with sessions_lock:
            if session_id not in sessions:
                raise ValueError("editing session is unknown, closed, or expired after server restart")
            del sessions[session_id]
        return json.dumps({"session_id": session_id, "closed": True}, indent=2)

    return server


def main() -> None:
    """Parse command-line settings, validate configured roots, and serve stdio MCP."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--project-root", required=True, type=Path)
    parser.add_argument("--resource-root", required=True, type=Path)
    parser.add_argument("--scene-helper", required=True, type=Path)
    parser.add_argument("--session-module-dir", type=Path,
                        help="directory containing the optional C++ SceneSession binding")
    parser.add_argument("--read-only", action="store_true",
                        help="expose only inspect_scene, check_scene and list_resources; do not load the editing binding")
    parser.add_argument("--editor-snapshot-socket", type=Path,
                        help="optional existing owner-only Unix socket from an explicitly launched Editor")
    parser.add_argument("--stress-bench", type=Path,
                        help="optional imhotep-stress-bench executable; adds the run_stress_benchmark tool")
    parser.add_argument("--game-binary", type=Path,
                        help="optional imhotep game executable; adds the play_scene and capture_game_frame tools")
    parser.add_argument("--game-root", type=Path,
                        help="optional folder of a game outside the project; saved-scene paths are then relative to it")
    args = parser.parse_args()
    try:
        project_root = args.project_root.resolve(strict=True)
        resource_root = args.resource_root.resolve(strict=True)
        helper = args.scene_helper.resolve(strict=True)
        stress_bench = args.stress_bench.resolve(strict=True) if args.stress_bench else None
        game_binary = args.game_binary.resolve(strict=True) if args.game_binary else None
        game_root = args.game_root.resolve(strict=True) if args.game_root else None
        if game_root is not None and not (game_root / "conf/settings.yaml").is_file():
            raise ValueError("the game root needs a conf/settings.yaml")
        session_module_dir = args.session_module_dir.resolve(strict=True) if args.session_module_dir else None
        if (not project_root.is_dir() or not resource_root.is_dir() or not helper.is_file() or
                (stress_bench is not None and not stress_bench.is_file()) or
                (game_binary is not None and not game_binary.is_file()) or
                (not args.read_only and (session_module_dir is None or not session_module_dir.is_dir()))):
            raise ValueError("project/resource roots must be directories and the scene helper and required module directory must exist")
        # The resource root must itself be inside the selected project root.
        resource_root.relative_to(project_root)
    except (OSError, RuntimeError, ValueError) as exc:
        print(f"invalid MCP roots/helper: {exc}", file=sys.stderr)
        raise SystemExit(2)
    session_module = None
    if not args.read_only:
        sys.path.insert(0, str(session_module_dir))
        try:
            session_module = importlib.import_module("imhotep_scene_session")
        except ImportError as exc:
            print(f"could not load C++ SceneSession binding: {exc}", file=sys.stderr)
            raise SystemExit(2)
    server = make_server(project_root, resource_root, helper, session_module,
                         editor_snapshot_socket=args.editor_snapshot_socket,
                         read_only_only=args.read_only, game_root=game_root)
    if stress_bench is not None:
        register_stress_benchmark_tool(server, stress_bench)
    # Screenshots and timings read the Editor or run the game; neither writes project files.
    register_feedback_tools(server,
                            editor_socket=args.editor_snapshot_socket if not args.read_only else None,
                            game_binary=game_binary, resource_root=resource_root, game_root=game_root)
    server.run(transport="stdio")


if __name__ == "__main__":
    main()

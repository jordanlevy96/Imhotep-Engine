"""MCP tools that let an agent check its own work: screenshots and per-system timings.

Two sources, each optional:
- the live Editor's owner-only socket (capture_editor_view, read_editor_timing), and
- the game executable, run once in a separate process (capture_game_frame).
"""

import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from typing import Literal

from mcp.server.fastmcp import FastMCP, Image
from mcp.types import ToolAnnotations

from editor_snapshot_client import (SnapshotError, capture_editor_frame, png_size,
                                    read_editor_timing as fetch_editor_timing)
from project_files import contained_path

GAME_FRAME_LIMITS = (1, 600)
GAME_TIMEOUT_SECONDS = 90
MAX_PNG_BYTES = 32 * 1024 * 1024
VIRTUAL_SCREEN = "-screen 0 1920x1200x24"


def display_wrapper(environment: dict) -> list[str]:
    """Command prefix that gives a child process a display.

    On Linux with no DISPLAY or WAYLAND_DISPLAY this is xvfb-run with Mesa's software renderer
    (the same one the render tests use); elsewhere it is empty.

    Raises:
        ValueError: If no display is available and xvfb-run is not installed.
    """
    if not sys.platform.startswith("linux") or environment.get("DISPLAY") or environment.get("WAYLAND_DISPLAY"):
        return []
    xvfb = shutil.which("xvfb-run")
    if xvfb is None:
        raise ValueError("no display: set DISPLAY, or install Xvfb (Ubuntu: sudo apt-get install xvfb)")
    environment.setdefault("LIBGL_ALWAYS_SOFTWARE", "1")
    environment.setdefault("GALLIUM_DRIVER", "llvmpipe")
    return [xvfb, "-a", "-s", VIRTUAL_SCREEN]


def register_feedback_tools(server: FastMCP, editor_socket: Path | None = None,
                            game_binary: Path | None = None, resource_root: Path | None = None) -> None:
    """Add the feedback tools whose source is configured.

    Args:
        server: Server to register on.
        editor_socket: Live Editor socket; adds capture_editor_view and read_editor_timing.
        game_binary: The imhotep executable (run from its own folder, like Play); adds capture_game_frame.
        resource_root: Resource root that scene_path is relative to; required with game_binary.
    """
    read_only = ToolAnnotations(readOnlyHint=True, destructiveHint=False, idempotentHint=False,
                                openWorldHint=False)

    if editor_socket is not None:
        @server.tool(annotations=read_only, structured_output=False)
        def capture_editor_view(region: Literal["viewport", "window"] = "viewport") -> list:
            """Screenshot the live Editor as a PNG: region "viewport" is the 3D scene view only, "window" the whole Editor with its panels. Shows unsaved edits, including ones just made with set_editor_position. Changes nothing."""
            try:
                png = capture_editor_frame(editor_socket, region)
                width, height = png_size(png)
            except (SnapshotError, ValueError) as exc:
                raise ValueError(str(exc)) from exc
            return [Image(data=png, format="png"), f"Live Editor {region}, {width}x{height} pixels."]

        @server.tool(annotations=read_only)
        def read_editor_timing() -> str:
            """Per-system frame timings from the live Editor over its last few hundred frames: FPS, and ms per frame (mean, p50, p95, max) for the whole frame, TweenSystem, HierarchySystem, SceneViewport, EditorUI, UIEditorPreview and SwapBuffers. CPU time on the Editor thread; for game systems at scale use run_stress_benchmark."""
            try:
                return json.dumps(fetch_editor_timing(editor_socket), indent=2)
            except SnapshotError as exc:
                raise ValueError(str(exc)) from exc

    if game_binary is not None:
        if resource_root is None:
            raise ValueError("capture_game_frame needs the resource root")

        @server.tool(annotations=read_only, structured_output=False)
        def capture_game_frame(scene_path: str | None = None, frames: int = 30) -> list:
            """Run the game in a separate process, let it play `frames` fixed 60 Hz frames, and return the next frame as a PNG. scene_path is a saved scene YAML under the resource root (for example scenes/test.yaml); without it the game's own start scene runs. Like Play, it uses the saved file, not unsaved Editor edits. Writes no project files."""
            low, high = GAME_FRAME_LIMITS
            if isinstance(frames, bool) or not isinstance(frames, int) or not low <= frames <= high:
                raise ValueError(f"frames must be a whole number from {low} to {high}")
            scene_argument = []
            if scene_path is not None:
                scene = contained_path(resource_root, scene_path)
                if not scene.is_file() or scene.suffix.lower() not in {".yaml", ".yml"}:
                    raise ValueError("scene_path must be a saved YAML scene under the resource root")
                scene_argument = ["--scene", scene.relative_to(resource_root).as_posix()]
            environment = dict(os.environ)
            # Play also drops this override so the chosen config is the one that runs.
            environment.pop("USER_SETTINGS_PATH", None)
            prefix = display_wrapper(environment)
            with tempfile.TemporaryDirectory(prefix="imhotep-frame-") as temp:
                output = Path(temp) / "frame.png"
                command = prefix + [str(game_binary), *scene_argument, "--capture-frame", str(output),
                                    "--capture-frames", str(frames)]
                try:
                    result = subprocess.run(command, cwd=game_binary.parent, env=environment, check=False,
                                            capture_output=True, text=True, timeout=GAME_TIMEOUT_SECONDS)
                except subprocess.TimeoutExpired as exc:
                    raise ValueError(f"the game did not finish within {GAME_TIMEOUT_SECONDS}s") from exc
                if result.returncode or not output.is_file():
                    lines = [line for line in (result.stderr + result.stdout).splitlines() if line.strip()]
                    detail = "\n".join(lines[-12:]) or f"exit code {result.returncode}"
                    raise ValueError(f"the game could not capture a frame:\n{detail}")
                if output.stat().st_size > MAX_PNG_BYTES:
                    raise ValueError("captured frame is larger than 32 MiB")
                png = output.read_bytes()
            width, height = png_size(png)
            label = scene_path if scene_path is not None else "the game's start scene"
            return [Image(data=png, format="png"),
                    f"Game frame of {label} after {frames} frames, {width}x{height} pixels."]


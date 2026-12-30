"""MCP tools that let an agent check its own work: play runs, screenshots and per-system timings.

Two sources, each optional:
- the live Editor's owner-only socket (capture_editor_view, read_editor_timing), and
- the game executable, run once in a separate process (play_scene, capture_game_frame).
"""

import json
import os
from pathlib import Path
import shutil
import signal
import subprocess
import sys
import tempfile
from typing import Literal

from mcp.server.fastmcp import FastMCP, Image
from mcp.types import ToolAnnotations

from editor_snapshot_client import (SnapshotError, capture_editor_frame, png_size,
                                    read_editor_timing as fetch_editor_timing)
from project_files import contained_scene

GAME_FRAME_LIMITS = (1, 600)
PLAY_TICK_LIMITS = (1, 216000)
PLAY_LINE_LIMITS = (20, 5000)
MAX_SEED = 2**32 - 1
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


def check_whole_number(name: str, value, low: int, high: int) -> None:
    if isinstance(value, bool) or not isinstance(value, int) or not low <= value <= high:
        raise ValueError(f"{name} must be a whole number from {low} to {high}")


def run_game(game_binary: Path, arguments: list[str]) -> tuple[int | None, str]:
    """Run the game from its own folder and wait for it, on a virtual display if there is no real one.

    Returns:
        The exit code, or None if it was stopped at the time limit, and its console output.
    """
    environment = dict(os.environ)
    # Play also drops this override so the chosen config is the one that runs.
    environment.pop("USER_SETTINGS_PATH", None)
    command = display_wrapper(environment) + [str(game_binary), *arguments]
    # Its own session, so a stuck game can be stopped together with the xvfb-run around it.
    process = subprocess.Popen(command, cwd=game_binary.parent, env=environment, stdout=subprocess.PIPE,
                               stderr=subprocess.STDOUT, text=True, errors="replace", start_new_session=True)
    try:
        output, _ = process.communicate(timeout=GAME_TIMEOUT_SECONDS)
        return process.returncode, output
    except subprocess.TimeoutExpired:
        if os.name == "posix":
            os.killpg(process.pid, signal.SIGTERM)
        else:
            process.terminate()
        try:
            output, _ = process.communicate(timeout=5)
        except subprocess.TimeoutExpired:
            if os.name == "posix":
                os.killpg(process.pid, signal.SIGKILL)
            else:
                process.kill()
            output, _ = process.communicate()
        return None, output


def last_lines(output: str, count: int = 12) -> str:
    return "\n".join([line for line in output.splitlines() if line.strip()][-count:])


def shorten_log(log: str, max_lines: int) -> str:
    """Keep a long play log's start and end, and any errors between them."""
    lines = log.splitlines()
    if len(lines) <= max_lines:
        return log
    head = max_lines // 2
    middle = lines[head:len(lines) - (max_lines - head)]
    errors = [line for line in middle if ": error: " in line][:20]
    return "\n".join(lines[:head] + errors + [f"... {len(middle) - len(errors)} more lines left out here; raise max_lines to see them ..."] +
                     lines[len(lines) - (max_lines - head):]) + "\n"


def register_feedback_tools(server: FastMCP, editor_socket: Path | None = None,
                            game_binary: Path | None = None, resource_root: Path | None = None,
                            game_root: Path | None = None) -> None:
    """Add the feedback tools whose source is configured.

    Args:
        server: Server to register on.
        editor_socket: Live Editor socket; adds capture_editor_view and read_editor_timing.
        game_binary: The imhotep executable (run from its own folder, like Play); adds play_scene
            and capture_game_frame.
        resource_root: Resource root that scene_path is relative to; required with game_binary.
        game_root: Folder of a game that has its own: the game to run, and where scene_path is looked up first.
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
            raise ValueError("the game tools need the resource root")
        game_argument = [] if game_root is None else ["--game", str(game_root)]

        @server.tool(annotations=read_only)
        def play_scene(scene_path: str | None = None, ticks: int = 600, seed: int = 1, max_lines: int = 200) -> str:
            """Play a saved scene with no window for `ticks` fixed ticks (60 are one second of game time) as fast as it runs, and return what happened: every script log line, warning and error with its tick, the named objects that moved, and a last "result: OK" or "result: FAILED" line. The same scene, ticks and seed give the same report. Scripts can report with log_info(...), fail the run with log_error(...), and end it early with GameManager.window:CloseWindow() or GameManager:Pause(). scene_path is under the resource root; without it the game's own start scene plays. No keys or clicks are sent, and nothing is drawn; use capture_game_frame to see the game. Run check_scene first: loading stops at the first mistake. Writes no project files."""
            check_whole_number("ticks", ticks, *PLAY_TICK_LIMITS)
            check_whole_number("seed", seed, 0, MAX_SEED)
            check_whole_number("max_lines", max_lines, *PLAY_LINE_LIMITS)
            scene_argument = [] if scene_path is None else ["--scene", contained_scene(resource_root, scene_path, game_root)]
            with tempfile.TemporaryDirectory(prefix="imhotep-play-") as temp:
                log_path = Path(temp) / "play.log"
                exit_code, output = run_game(game_binary, [*game_argument, *scene_argument, "--play", str(ticks), "--play-seed", str(seed),
                                                           "--play-log", str(log_path)])
                log = log_path.read_text(encoding="utf-8", errors="replace") if log_path.is_file() else ""
            if "\nresult: " in log:
                return shorten_log(log, max_lines)
            # The run never finished: say why, with the log so far and the engine's own last words.
            reason = (f"did not finish within {GAME_TIMEOUT_SECONDS}s and was stopped; a script may be stuck in a loop"
                      if exit_code is None else f"stopped before the end of the run (exit code {exit_code})")
            raise ValueError(f"the game {reason}\n{shorten_log(log, max_lines)}--- console ---\n{last_lines(output)}")

        @server.tool(annotations=read_only, structured_output=False)
        def capture_game_frame(scene_path: str | None = None, frames: int = 30) -> list:
            """Run the game in a separate process, let it play `frames` fixed 60 Hz frames, and return the next frame as a PNG. scene_path is a saved scene YAML under the resource root (for example scenes/test.yaml); without it the game's own start scene runs. Like Play, it uses the saved file, not unsaved Editor edits. Writes no project files."""
            check_whole_number("frames", frames, *GAME_FRAME_LIMITS)
            scene_argument = [] if scene_path is None else ["--scene", contained_scene(resource_root, scene_path, game_root)]
            with tempfile.TemporaryDirectory(prefix="imhotep-frame-") as temp:
                output = Path(temp) / "frame.png"
                exit_code, console = run_game(game_binary, [*game_argument, *scene_argument, "--capture-frame", str(output),
                                                            "--capture-frames", str(frames)])
                if exit_code is None:
                    raise ValueError(f"the game did not finish within {GAME_TIMEOUT_SECONDS}s")
                if exit_code or not output.is_file():
                    detail = last_lines(console) or f"exit code {exit_code}"
                    raise ValueError(f"the game could not capture a frame:\n{detail}")
                if output.stat().st_size > MAX_PNG_BYTES:
                    raise ValueError("captured frame is larger than 32 MiB")
                png = output.read_bytes()
            width, height = png_size(png)
            label = scene_path if scene_path is not None else "the game's start scene"
            return [Image(data=png, format="png"),
                    f"Game frame of {label} after {frames} frames, {width}x{height} pixels."]


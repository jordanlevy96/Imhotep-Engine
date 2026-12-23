"""End-to-end checks for the MCP feedback tools against real windows (CTest label "render").

Runs the game's --capture-frame mode, then starts the Editor with its MCP socket and asks it for a
viewport screenshot, a window screenshot and frame timings through the same client the MCP server uses.

Usage: FeedbackCaptureLiveTests.py <imhotep> <imhotep-editor> <build dir>
Needs a display (xvfb-run on headless Linux). Captures are kept in <build dir>/feedback-captures/.
"""

import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

repository = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(repository / "tools/mcp"))

# Only the stdlib socket client: this test needs no MCP library.
from editor_snapshot_client import (SnapshotError, capture_editor_frame, inspect_editor_scene,  # noqa: E402
                                    png_size, read_editor_timing)

game, editor, build = (Path(argument).resolve() for argument in sys.argv[1:4])
captures = build / "feedback-captures"


def require(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def run_game(*arguments: str) -> subprocess.CompletedProcess:
    return subprocess.run([str(game), *arguments], cwd=build, capture_output=True, text=True, timeout=90)


def test_game_capture() -> None:
    frame = captures / "game-start-scene.png"
    result = run_game("--capture-frame", str(frame), "--capture-frames", "5")
    require(result.returncode == 0, f"game capture failed:\n{result.stdout}\n{result.stderr}")
    width, height = png_size(frame.read_bytes())
    require(width > 0 and height > 0, "game capture has no pixels")

    scene_frame = captures / "game-editor-test-scene.png"
    result = run_game("--scene", "scenes/EditorTest.yaml", "--capture-frame", str(scene_frame), "--capture-frames", "5")
    require(result.returncode == 0, f"game capture of a chosen scene failed:\n{result.stdout}\n{result.stderr}")
    require(scene_frame.read_bytes() != frame.read_bytes(), "--scene did not change what the game drew")

    for bad in ("0", "601", "ten"):
        result = run_game("--capture-frame", str(captures / "bad.png"), "--capture-frames", bad)
        require(result.returncode == 2, f"--capture-frames {bad} was accepted")
    result = run_game("--smoke-test", "--capture-frame", str(captures / "bad.png"))
    require(result.returncode == 2, "--capture-frame was combined with --smoke-test")


def wait_for_editor(endpoint: Path, process: subprocess.Popen) -> None:
    deadline = time.monotonic() + 60
    while time.monotonic() < deadline:
        require(process.poll() is None, f"Editor exited early with code {process.returncode}")
        if endpoint.exists():
            try:
                inspect_editor_scene(endpoint)
                return
            except SnapshotError:
                pass  # Running, but no scene open yet.
        time.sleep(0.25)
    raise AssertionError("Editor did not answer on its MCP socket within 60 s")


def test_live_editor() -> None:
    with tempfile.TemporaryDirectory(prefix="im-f-") as temp:
        socket_dir = Path(temp).resolve() / "s"
        socket_dir.mkdir(mode=0o700)
        os.chmod(socket_dir, 0o700)
        endpoint = socket_dir / "e"
        process = subprocess.Popen([str(editor), "--mcp-snapshot-socket", str(endpoint)], cwd=build,
                                   stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        try:
            wait_for_editor(endpoint, process)
            time.sleep(1.0)  # Let the UI thread finish its first layout and a few frames run.

            window = capture_editor_frame(endpoint, "window")
            viewport = capture_editor_frame(endpoint, "viewport")
            (captures / "editor-window.png").write_bytes(window)
            (captures / "editor-viewport.png").write_bytes(viewport)
            window_size = png_size(window)
            viewport_size = png_size(viewport)
            require(0 < viewport_size[0] < window_size[0] and 0 < viewport_size[1] <= window_size[1],
                    f"viewport {viewport_size} should be a part of the window {window_size}")

            timing = read_editor_timing(endpoint)
            names = {system["name"] for system in timing["systems"]}
            require(timing["source"] == "live_editor" and timing["window_frames"] > 0 and timing["fps"] > 0,
                    f"timing has no frames: {timing}")
            for expected in ("TweenSystem", "HierarchySystem", "SceneViewport", "EditorUI", "SwapBuffers"):
                require(expected in names, f"timing is missing {expected}: {sorted(names)}")
            require(timing["frame"]["ms_per_frame"]["max"] >= timing["frame"]["ms_per_frame"]["p50"] > 0,
                    "frame timing figures are inconsistent")
            print(f"Editor: window {window_size}, viewport {viewport_size}, {timing['fps']:.1f} FPS over "
                  f"{timing['window_frames']} frames")
        finally:
            process.terminate()
            try:
                process.wait(timeout=10)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()


def main() -> int:
    shutil.rmtree(captures, ignore_errors=True)
    captures.mkdir(parents=True)
    test_game_capture()
    test_live_editor()
    print(f"Feedback capture live tests passed; images in {captures}")
    return 0


if __name__ == "__main__":
    sys.exit(main())

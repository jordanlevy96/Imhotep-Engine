"""Exercise the MCP screenshot and timing tools through the official MCP Python SDK.

The live Editor is a scripted stand-in on an owner-only socket, and the game is a stand-in script
that writes a PNG, so this runs without a display. tests/FeedbackCaptureLiveTests.py covers the real
Editor and game.

Usage: MCPFeedbackToolsProtocolTests.py <imhotep-scene-inspect>
"""

import asyncio
import base64
from contextlib import asynccontextmanager
import json
import os
from pathlib import Path
import socket
import stat
import struct
import sys
import tempfile
import threading
import zlib

from mcp import ClientSession
from mcp.client.stdio import StdioServerParameters, stdio_client

repository = Path(__file__).resolve().parents[1]
scene_helper = Path(sys.argv[1]).resolve()
server_script = repository / "tools/mcp/imhotep_server.py"


def tiny_png(width: int, height: int) -> bytes:
    def chunk(kind: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    rows = b"".join(b"\x00" + b"\x40\x80\xc0" * width for _ in range(height))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


def data_frame(kind: str, data: bytes) -> bytes:
    return f"IMHOTEP_SNAPSHOT/1 DATA {kind} {len(data)}\n".encode("ascii") + data


def error_frame(message: bytes) -> bytes:
    return f"IMHOTEP_SNAPSHOT/1 ERROR {len(message)}\n".encode("ascii") + message


class ScriptedEditor:
    """Answers one connection per scripted (expected request, reply) pair, in order."""

    def __init__(self, root: Path, script):
        self.endpoint_dir = root / "s"
        self.endpoint_dir.mkdir(mode=0o700)
        os.chmod(self.endpoint_dir, 0o700)
        self.endpoint = self.endpoint_dir / "e"
        self.listener = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.listener.bind(str(self.endpoint))
        os.chmod(self.endpoint, 0o600)
        self.listener.listen(1)
        self.listener.settimeout(8)
        self.script = list(script)
        self.seen = []
        self.failure = None
        self.worker = threading.Thread(target=self._serve, daemon=True)
        self.worker.start()

    def _serve(self):
        try:
            for expected, reply in self.script:
                connection, _ = self.listener.accept()
                with connection:
                    connection.settimeout(3)
                    request = bytearray()
                    while chunk := connection.recv(512):
                        request.extend(chunk)
                    self.seen.append(bytes(request))
                    if bytes(request) != expected:
                        raise AssertionError(f"unexpected request {request!r}, expected {expected!r}")
                    connection.sendall(reply)
        except (OSError, TimeoutError, AssertionError) as exc:
            self.failure = exc
        finally:
            self.listener.close()

    def close(self):
        self.worker.join(timeout=10)
        if self.failure is not None:
            raise AssertionError(f"scripted Editor failed: {self.failure}")


def write_fake_game(path: Path, png: bytes) -> None:
    """A stand-in game: checks its arguments, then writes the PNG where --capture-frame says."""
    path.write_text(f"""#!{sys.executable}
import base64, pathlib, sys
args = sys.argv[1:]
log = pathlib.Path(__file__).with_suffix(".args")
log.write_text("\\n".join(args))
if "--scene" in args and args[args.index("--scene") + 1] == "scenes/broken.yaml":
    print("Failed to load scene: scenes/broken.yaml", file=sys.stderr)
    sys.exit(1)
out = pathlib.Path(args[args.index("--capture-frame") + 1])
out.write_bytes(base64.b64decode("{base64.b64encode(png).decode('ascii')}"))
""")
    path.chmod(path.stat().st_mode | stat.S_IXUSR)


@asynccontextmanager
async def mcp_client(project: Path, extra: list[str]):
    stderr = tempfile.TemporaryFile(mode="w+t")
    environment = dict(os.environ)
    environment["DISPLAY"] = ":stand-in"  # The stand-in game needs no display; skip xvfb-run.
    params = StdioServerParameters(
        command=sys.executable,
        args=[str(server_script), "--project-root", str(project), "--resource-root", str(project / "res"),
              "--scene-helper", str(scene_helper), "--session-module-dir", str(scene_helper.parent), *extra],
        env=environment,
    )
    try:
        async with stdio_client(params, errlog=stderr) as (read, write):
            async with ClientSession(read, write) as client:
                await client.initialize()
                yield client
    finally:
        stderr.close()


def image_and_caption(result) -> tuple[bytes, str]:
    assert not result.isError, result
    assert [item.type for item in result.content] == ["image", "text"], result.content
    assert result.content[0].mimeType == "image/png"
    return base64.b64decode(result.content[0].data), result.content[1].text


async def test_live_editor(root: Path):
    viewport_png = tiny_png(64, 36)
    window_png = tiny_png(128, 72)
    timing = {"source": "live_editor", "window_frames": 600, "fps": 59.9,
              "frame": {"ms_per_frame": {"mean": 16.7, "p50": 16.6, "p95": 17.1, "max": 21.0}},
              "systems": [{"name": "TweenSystem", "ms_per_frame": {"mean": 0.01}}]}
    editor = ScriptedEditor(root, [
        (b"capture/1 viewport\n", data_frame("png", viewport_png)),
        (b"capture/1 window\n", data_frame("png", window_png)),
        (b"capture/1 viewport\n", error_frame(b"The scene viewport is not showing")),
        (b"timing/1\n", data_frame("json", json.dumps(timing).encode("utf-8"))),
        (b"capture/1 window\n", data_frame("json", b"{}")),
    ])
    async with mcp_client(root, ["--editor-snapshot-socket", str(editor.endpoint)]) as client:
        tools = {tool.name: tool for tool in (await client.list_tools()).tools}
        for name in ("capture_editor_view", "read_editor_timing"):
            assert name in tools, f"{name} not registered"
            assert tools[name].annotations.readOnlyHint is True
        assert tools["capture_editor_view"].inputSchema["properties"]["region"]["enum"] == ["viewport", "window"]
        assert "capture_game_frame" not in tools, "game tool registered without --game-binary"

        png, caption = image_and_caption(await client.call_tool("capture_editor_view", {}))
        assert png == viewport_png and "64x36" in caption, caption
        png, caption = image_and_caption(await client.call_tool("capture_editor_view", {"region": "window"}))
        assert png == window_png and "window" in caption, caption
        hidden = await client.call_tool("capture_editor_view", {})
        assert hidden.isError and "not showing" in hidden.content[0].text, hidden
        read = await client.call_tool("read_editor_timing", {})
        assert not read.isError and json.loads(read.content[0].text) == timing, read
        wrong = await client.call_tool("capture_editor_view", {"region": "window"})
        assert wrong.isError and "png" in wrong.content[0].text, wrong
        bad = await client.call_tool("capture_editor_view", {"region": "desktop"})
        assert bad.isError, bad
    editor.close()
    assert len(editor.seen) == 5, "a bad region reached the Editor"


async def test_game_frame(root: Path):
    png = tiny_png(80, 45)
    game = root / "build" / "imhotep"
    game.parent.mkdir()
    write_fake_game(game, png)
    (root / "res/scenes").mkdir(parents=True, exist_ok=True)
    (root / "res/scenes/level.yaml").write_text("name: Level\nscene: {objects: []}\n")
    (root / "res/scenes/broken.yaml").write_text("name: Broken\n")
    (root / "res/notes.txt").write_text("not a scene")
    async with mcp_client(root, ["--game-binary", str(game)]) as client:
        tools = {tool.name: tool for tool in (await client.list_tools()).tools}
        assert "capture_game_frame" in tools and tools["capture_game_frame"].annotations.readOnlyHint is True
        assert "capture_editor_view" not in tools, "Editor tools registered without a socket"

        captured, caption = image_and_caption(await client.call_tool(
            "capture_game_frame", {"scene_path": "scenes/level.yaml", "frames": 12}))
        assert captured == png and "80x45" in caption and "scenes/level.yaml" in caption, caption
        arguments = game.with_suffix(".args").read_text().splitlines()
        assert arguments[:2] == ["--scene", "scenes/level.yaml"], arguments
        assert arguments[-2:] == ["--capture-frames", "12"], arguments

        captured, caption = image_and_caption(await client.call_tool("capture_game_frame", {}))
        assert "--scene" not in game.with_suffix(".args").read_text() and "start scene" in caption, caption

        for arguments, expected in (
            ({"scene_path": "../outside.yaml"}, "escapes"),
            ({"scene_path": "notes.txt"}, "YAML"),
            ({"scene_path": "scenes/missing.yaml"}, "missing"),
            ({"frames": 0}, "from 1 to 600"),
            ({"frames": 601}, "from 1 to 600"),
            ({"scene_path": "scenes/broken.yaml"}, "Failed to load scene"),
        ):
            result = await client.call_tool("capture_game_frame", arguments)
            assert result.isError and expected.lower() in result.content[0].text.lower(), (arguments, result)


async def main():
    with tempfile.TemporaryDirectory(prefix="im-fb-") as temp:
        root = Path(temp).resolve()
        (root / "res").mkdir()
        await test_live_editor(root)
        await test_game_frame(root)
    print("MCP feedback tool protocol tests passed (Editor screenshots and timing, game frame capture)")


asyncio.run(main())

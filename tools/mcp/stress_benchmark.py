"""MCP tool that runs the stress scene and returns per-system timings (rendering optional)."""

import json
from pathlib import Path
import subprocess

from mcp.server.fastmcp import FastMCP
from mcp.types import ToolAnnotations

# Bounds match imhotep-stress-bench's own validation, so bad input fails here with a clear message.
LIMITS = {
    "entities": (1, 200_000),
    "ticks": (1, 100_000),
    "warmup_ticks": (0, 10_000),
    "scripted_percent": (0, 100),
    "tweened_percent": (0, 100),
    "children_per_root": (0, 1_000),
    "seed": (0, 2**32 - 1),
}
TIMEOUT_SECONDS = 120


def register_stress_benchmark_tool(server: FastMCP, helper: Path) -> None:
    """Add run_stress_benchmark to a server.

    Args:
        server: Server to register on.
        helper: The imhotep-stress-bench executable.
    """
    annotations = ToolAnnotations(readOnlyHint=True, destructiveHint=False, idempotentHint=False,
                                  openWorldHint=False)

    @server.tool(annotations=annotations)
    def run_stress_benchmark(entities: int = 5000, ticks: int = 300, warmup_ticks: int = 10,
                             scripted_percent: int = 20, tweened_percent: int = 50,
                             children_per_root: int = 4, seed: int = 1, render: bool = False) -> str:
        """Build a procedural stress scene and run it for N fixed ticks (60 Hz).

        Returns JSON with ms per tick (mean, p50, p95, max) and entity counts for ScriptSystem,
        TweenSystem and HierarchySystem, plus the whole tick. Runs in a separate process; it does
        not touch the Editor, saved scenes or any file. Headless by default. With render=true it
        opens a window (needs a display), draws every entity as a lit cube each tick, and adds
        RenderSystem (CPU draw calls) and GpuFinish (waiting for the GPU) timings plus the GL
        renderer name, so numbers from software GL (llvmpipe) are easy to spot.
        """
        values = {
            "entities": entities, "ticks": ticks, "warmup_ticks": warmup_ticks,
            "scripted_percent": scripted_percent, "tweened_percent": tweened_percent,
            "children_per_root": children_per_root, "seed": seed,
        }
        for name, value in values.items():
            low, high = LIMITS[name]
            if isinstance(value, bool) or not isinstance(value, int) or not low <= value <= high:
                raise ValueError(f"{name} must be a whole number from {low} to {high}")
        if not isinstance(render, bool):
            raise ValueError("render must be true or false")
        arguments = [
            str(helper),
            "--entities", str(entities), "--ticks", str(ticks), "--warmup", str(warmup_ticks),
            "--scripted-percent", str(scripted_percent), "--tweened-percent", str(tweened_percent),
            "--children-per-root", str(children_per_root), "--seed", str(seed),
        ]
        if render:
            arguments.append("--render")
        try:
            result = subprocess.run(arguments, check=False, capture_output=True, text=True,
                                    timeout=TIMEOUT_SECONDS)
        except subprocess.TimeoutExpired as exc:
            raise ValueError(f"stress benchmark took longer than {TIMEOUT_SECONDS}s; "
                             "use fewer entities or ticks") from exc
        if result.returncode:
            raise ValueError(result.stderr.strip() or "stress benchmark failed")
        # Round-trip to guarantee the tool returns valid JSON.
        return json.dumps(json.loads(result.stdout), indent=2)

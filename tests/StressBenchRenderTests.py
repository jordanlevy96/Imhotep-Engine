"""Check imhotep-stress-bench --render: draws the scene, times it, keeps stdout to one JSON object.

Needs a display (xvfb-run on headless Linux); without one it prints RENDER_TEST_SKIPPED.
"""

import json
import os
import pathlib
import subprocess
import sys


helper = pathlib.Path(sys.argv[1]).resolve()

if sys.platform.startswith("linux") and not (os.environ.get("DISPLAY") or os.environ.get("WAYLAND_DISPLAY")):
    print("RENDER_TEST_SKIPPED: no display (run under xvfb-run)")
    sys.exit(0)


def run(*args):
    # Run from another folder: the helper finds res/ next to its build folder, not the working one.
    return subprocess.run([str(helper), *args], text=True, capture_output=True, timeout=80, cwd="/" if os.name != "nt" else None)


result = run("--render", "--entities", "500", "--ticks", "5", "--warmup", "1", "--width", "320", "--height", "240")
assert result.returncode == 0, result.stderr
report = json.loads(result.stdout)  # fails if engine or driver text leaked into stdout
assert report["config"]["render"] is True
names = [system["name"] for system in report["systems"]]
assert names == ["ScriptSystem", "TweenSystem", "HierarchySystem", "RenderSystem", "GpuFinish"], names
for system in report["systems"]:
    assert system["samples"] == 5, system
    assert system["ms_per_tick"]["mean"] >= 0
render = report["render"]
assert render["drawn_entities"] == 501, render  # every stress entity plus the light marker
assert render["light_entities"] == 1
assert render["framebuffer"][0] >= 320 and render["framebuffer"][1] >= 240, render
assert render["gl_renderer"], render
assert 0.0 < render["covered_pixel_fraction"] < 1.0, render  # something drawn, not a solid fill
assert report["systems"][3]["entities"] == 501
assert report["not_measured"] == []

result = run("--render", "--shadows", "--entities", "200", "--ticks", "3", "--warmup", "1", "--width", "320", "--height", "240")
assert result.returncode == 0, result.stderr
report = json.loads(result.stdout)
assert report["config"]["shadows"] is True
shadow_map = report["systems"][3]
assert (shadow_map["name"], shadow_map["entities"], shadow_map["samples"]) == ("ShadowMap", 200, 3), shadow_map

result = run("--render", "--sprites", "--entities", "200", "--ticks", "3", "--warmup", "1", "--width", "320", "--height", "240")
assert result.returncode == 0, result.stderr
report = json.loads(result.stdout)
assert report["config"]["sprites"] is True
assert report["render"]["drawn_entities"] == 200, report["render"]
assert 0.0 < report["render"]["covered_pixel_fraction"] < 1.0, report["render"]

for bad in (["--render", "--width", "10"], ["--render", "--height", "abc"]):
    rejected = run(*bad)
    assert rejected.returncode != 0, bad
    assert rejected.stdout == "", bad

print("stress bench render tests passed")

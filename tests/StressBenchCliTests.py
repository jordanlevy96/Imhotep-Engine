"""Check the imhotep-stress-bench command-line contract: JSON on stdout, bad input rejected."""

import json
import pathlib
import subprocess
import sys


helper = pathlib.Path(sys.argv[1]).resolve()


def run(*args):
    return subprocess.run([str(helper), *args], text=True, capture_output=True, timeout=60)


result = run("--entities", "1000", "--ticks", "5", "--warmup", "1", "--seed", "7")
assert result.returncode == 0, result.stderr
report = json.loads(result.stdout)
assert report["benchmark"] == "stress_scene"
assert report["config"]["entities"] == 1000 and report["config"]["ticks"] == 5
assert report["scene"]["entities"] == 1000
assert report["scene"]["roots"] + report["scene"]["children"] == 1000
names = [system["name"] for system in report["systems"]]
assert names == ["ScriptSystem", "TweenSystem", "HierarchySystem"], names
for system in report["systems"]:
    assert system["samples"] == 5
    assert system["ms_per_tick"]["mean"] >= 0
    assert system["ms_per_tick"]["max"] >= system["ms_per_tick"]["p50"]
hierarchy = report["systems"][2]
assert hierarchy["entities"] == 1000
assert report["tick"]["samples"] == 5
assert any("RenderSystem" in item for item in report["not_measured"])
assert report["config"]["render"] is False and "render" not in report

# Same seed builds the same scene.
again = json.loads(run("--entities", "1000", "--ticks", "1", "--warmup", "0", "--seed", "7").stdout)
assert again["scene"] == {**report["scene"], "build_ms": again["scene"]["build_ms"]}

for bad in (["--entities", "0"], ["--entities", "-5"], ["--entities", "abc"], ["--ticks", "100001"],
            ["--scripted-percent", "101"], ["--bogus", "1"], ["--entities"], ["--width", "63"],
            ["--height", "99999"]):
    rejected = run(*bad)
    assert rejected.returncode != 0, bad
    assert rejected.stdout == "", bad

print("stress bench CLI tests passed")

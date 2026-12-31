"""Check the imhotep-grid-bench command-line contract: JSON on stdout, bad input rejected."""

import json
import pathlib
import subprocess
import sys


helper = pathlib.Path(sys.argv[1]).resolve()


def run(*args):
    return subprocess.run([str(helper), *args], text=True, capture_output=True, timeout=60)


def report(*args):
    result = run(*args)
    assert result.returncode == 0, result.stderr
    return json.loads(result.stdout)


moving = report("--lines", "100", "--steps", "20")
assert moving["benchmark"] == "grid"
assert moving["grid"]["belts"] == 1000 and moving["grid"]["miners"] == 100 and moving["grid"]["chests"] == 100
assert moving["grid"]["items_on_belts"] > 0 and moving["grid"]["lines_awake"] > 0
assert moving["step"]["samples"] == 20
assert moving["save"]["bytes"] > 1000

blocked = report("--lines", "100", "--steps", "20", "--warmup", "4000", "--blocked")
assert blocked["grid"]["lines_awake"] == 0, "full belts sleep"
assert blocked["grid"]["items_on_belts"] > moving["grid"]["items_on_belts"]

chain = report("--lines", "100", "--steps", "20", "--makers")
assert chain["grid"]["makers"] == 100 and chain["grid"]["arms"] == 200

stopped = report("--lines", "100", "--steps", "20", "--warmup", "4000", "--makers", "--blocked")
assert stopped["grid"]["lines_awake"] == 0 and stopped["grid"]["arms_awake"] == 0, "and so do arms"

for bad in (["--lines", "0"], ["--lines", "-5"], ["--lines", "abc"], ["--bogus", "1"], ["--lines"],
            ["--belts", "10", "--miners", "6"], ["--lines", "1000000", "--belts", "10000"]):
    rejected = run(*bad)
    assert rejected.returncode != 0, bad
    assert rejected.stdout == "", bad

print("grid bench CLI tests passed")

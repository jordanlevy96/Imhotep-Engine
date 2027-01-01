"""Play runs end to end (CTest label "render"): imhotep --play on the fixture scenes in res/scenes/tests.

Usage: PlayRunTests.py <imhotep> <build dir>
Needs a display for the hidden window (xvfb-run on headless Linux). Nothing is drawn or compared.
"""

import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

game, build = (Path(argument).resolve() for argument in sys.argv[1:3])
resources = Path(__file__).resolve().parents[1] / "res"


def require(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def play(*arguments: str, scene: str | None = None, cwd: Path = build) -> tuple[int, str]:
    """Exit code and report; the report must be all there is on stdout."""
    command = [str(game), *(["--scene", scene] if scene else []), *arguments]
    result = subprocess.run(command, cwd=cwd, capture_output=True, text=True, timeout=60)
    if result.returncode in (0, 1):
        lines = result.stdout.splitlines()
        require(bool(lines) and lines[0].startswith("play: ") and lines[-1].startswith("result: "),
                f"stdout is not one report:\n{result.stdout}\n--- stderr ---\n{result.stderr}")
    return result.returncode, result.stdout


def test_clean_run_repeats() -> None:
    code, report = play("--play", "400", scene="scenes/tests/Play.yaml")
    require(code == 0 and report.endswith("result: OK, 400 of 400 ticks, 0 errors, 0 warnings\n"), report)
    require("tick 360: info: " in report and "moved: PlayTestMover (0.000, 0.000, 0.000) -> " in report, report)
    require("Block" not in report, f"an object that stayed put is listed:\n{report}")
    require(play("--play", "400", scene="scenes/tests/Play.yaml")[1] == report, "the same seed gave a different report")
    require(play("--play", "400", "--play-seed", "2", scene="scenes/tests/Play.yaml")[1] != report,
            "a different seed gave the same report")
    with tempfile.TemporaryDirectory(prefix="imhotep-play-test-") as temporary:
        log = Path(temporary) / "play.log"
        result = subprocess.run([str(game), "--scene", "scenes/tests/Play.yaml", "--play", "400", "--play-log", str(log)],
                                cwd=build, capture_output=True, text=True, timeout=60)
        require(result.returncode == 0 and result.stdout == "" and log.read_text() == report,
                "--play-log should hold the report that stdout would")


def test_vaporqube_repeats() -> None:
    first = play("--play", "1200")
    require(first[0] == 0, first[1])
    require(play("--play", "1200") == first, "VaporQube's own start scene does not repeat with one seed")


def test_script_error_is_located_and_contained() -> None:
    os.environ["IMHOTEP_LOG_LEVEL"] = "off"  # Must not hide the errors that decide the result.
    try:
        code, report = play("--play", "400", scene="scenes/tests/PlayScriptError.yaml")
    finally:
        del os.environ["IMHOTEP_LOG_LEVEL"]
    require(code == 1, report)
    require("tick 90: error: Lua script error in PlayTestMover: " in report and "PlayTestMover.lua:" in report, report)
    require("repeated 310 more times, last in tick 400: error: " in report, report)
    require(report.endswith("result: FAILED, 400 of 400 ticks, 311 errors, 0 warnings\n"), report)
    # Hundreds of errors used to exhaust Lua's call levels and make healthy script code skip ticks.
    clean = play("--play", "400", scene="scenes/tests/Play.yaml")[1]
    moved = [line for line in clean.splitlines() if line.startswith("moved: ")]
    require(moved == [line for line in report.splitlines() if line.startswith("moved: ")], report)


def test_load_failures_are_reported() -> None:
    code, report = play("--play", "10", scene="scenes/tests/Broken.yaml")
    require(code == 1 and "object 'Light'" in report and "Basics.shader" in report, report)
    require("result: FAILED, the game did not start" in report, report)
    code, report = play("--config", "missing.yaml", "--play", "10")
    require(code == 1 and "result: FAILED, the game did not start" in report, report)


def test_scenes_made_for_one_case() -> None:
    with tempfile.TemporaryDirectory(prefix="imhotep-play-test-") as temporary:
        root = Path(temporary)
        shutil.copytree(resources, root / "res")
        for folder in ("build", "logs"):
            (root / folder).mkdir()
        for module in build.glob("engine*"):  # The embedded Python imports it from the working directory.
            (root / "build" / module.name).symlink_to(module)
        script = "{ type: LuaScript, script: scripts/tests/PlayTestMover.lua"
        scenes = root / "res/scenes"

        (scenes / "close.yaml").write_text(
            f"scene:\n  objects:\n    - name: PlayTestMover\n      components:\n        - {script}, closeAtTick: 25 }}\n")
        code, report = play("--play", "400", scene="scenes/close.yaml", cwd=root / "build")
        require(code == 0 and "result: OK, 25 of 400 ticks (the game closed itself), 0 errors" in report, report)

        clock = ("--config", "../res/conf/clock_demo.yaml", "--play", "400")
        code, normal = play(*clock, cwd=root / "build")
        require(code == 0 and "tween 3 done at tick " in normal, normal)
        demo = scenes / "tests/ClockDemo.yaml"
        line = 'script: "scripts/tests/ClockDemo.lua"\n'
        original = demo.read_text()
        require(line in original, "ClockDemo.yaml no longer attaches ClockDemo.lua")
        demo.write_text(original.replace(line, line + "          speed: FASTEST\n"))
        require(play(*clock, cwd=root / "build")[1] == normal, "the speed setting changed what the same ticks do")
        demo.write_text(original.replace(line, line + "          pauseAtTick: 90\n"))
        code, report = play(*clock, cwd=root / "build")
        require(code == 0 and "result: OK, 90 of 400 ticks (the game paused itself), 0 errors" in report, report)

        (scenes / "name.yaml").write_text(
            f"scene:\n  objects:\n    - name: Mover\n      components:\n        - {script} }}\n")
        code, report = play("--play", "10", scene="scenes/name.yaml", cwd=root / "build")
        require(code == 1 and "defines no global table named 'Mover'" in report, report)


def test_game_in_its_own_folder() -> None:
    with tempfile.TemporaryDirectory(prefix="imhotep-play-test-") as temporary:
        folder = Path(temporary) / "my game"
        shutil.copytree(resources.parent / "examples/game-folder", folder)
        before = {path: path.read_bytes() for path in folder.rglob("*") if path.is_file()}
        code, report = play("--game", str(folder), "--play", "60")
        require(code == 0 and report.endswith("result: OK, 60 of 60 ticks, 0 errors, 0 warnings\n"), report)
        require(play("--game", os.path.relpath(folder, build), "--play", "60")[1] == report, "a relative folder plays differently")

        # Its own script goes before the engine's of the same name, which still loads without the folder.
        own = folder / "scripts/tests/PlayTestMover.lua"
        own.parent.mkdir()
        own.write_text("PlayTestMover = {}\nfunction PlayTestMover:ready()\n"
                       "    log_info(GameManager.conf:findResource('shaders/Stripes.shader'))\n"
                       "    log_info(GameManager.conf:findResource('shaders/Basic.shader'))\nend\n")
        code, report = play("--game", str(folder), "--play", "5", scene="scenes/tests/Play.yaml")
        found = folder.resolve().as_posix() + "/shaders/Stripes.shader"
        require(code == 0 and found in report and "../res/shaders/Basic.shader" in report, report)
        require("pairs() order" in play("--play", "5", scene="scenes/tests/Play.yaml")[1], "the engine's own script is gone")
        shutil.rmtree(own.parent)
        require({path: path.read_bytes() for path in folder.rglob("*") if path.is_file()} == before,
                "playing changed the game's folder")

        (folder / "shaders/Stripes.shader").unlink()
        code, report = play("--game", str(folder), "--play", "5")
        require(code == 1 and "object 'Spinner'" in report and found in report, report)
        (folder / "conf/settings.yaml").unlink()
        code, report = play("--game", str(folder), "--play", "5")
        require(code == 2 and report == "", report)


def test_data_tables_are_checked_at_the_start() -> None:
    with tempfile.TemporaryDirectory(prefix="imhotep-play-test-") as temporary:
        folder = Path(temporary) / "tables game"
        shutil.copytree(resources.parent / "examples/data-tables", folder)
        code, report = play("--game", str(folder), "--play", "60")
        require(code == 0 and "result: OK, 60 of 60 ticks" in report, report)

        things = folder / "tables/things.yaml"
        right = things.read_text()
        require("    paint: orange\n" in right, "things.yaml no longer has the row this test breaks")
        things.write_text(right.replace("    paint: orange\n", "    paint: ornge\n").replace("    seconds: 3\n", ""))
        code, report = play("--game", str(folder), "--play", "60")
        require(code == 1 and "the game did not start" in report, report)
        require("things, crate, paint: paints has no 'ornge'. Did you mean 'orange'?" in report, report)
        require("things, walker, seconds: is missing" in report, report)


def test_bad_arguments() -> None:
    for arguments in (["--play"], ["--play", "0"], ["--play", "216001"], ["--play", "ten"], ["--play", "5", "--play-seed", "-1"],
                      ["--play-seed", "3"], ["--play", "5", "--smoke-test"],
                      ["--play", "5", "--log-level", "off"]):
        code, output = play(*arguments)
        require(code == 2 and output == "", f"{arguments} was accepted")


def main() -> int:
    for test in (test_bad_arguments, test_clean_run_repeats, test_vaporqube_repeats,
                 test_script_error_is_located_and_contained, test_load_failures_are_reported,
                 test_scenes_made_for_one_case, test_game_in_its_own_folder,
                 test_data_tables_are_checked_at_the_start):
        test()
    print("Play run tests passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())

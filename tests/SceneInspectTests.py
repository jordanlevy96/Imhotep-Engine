import pathlib
import json
import subprocess
import sys
import tempfile

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1] / "tools/mcp"))
from project_files import contained_path, list_resources


helper = pathlib.Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory(prefix="imhotep-mcp-test-") as temporary:
    root = pathlib.Path(temporary)
    (root / "res/scenes").mkdir(parents=True)
    valid = root / "res/scenes/valid.yaml"
    valid.write_text("name: Test\nscene:\n  objects: []\n", encoding="utf-8")
    malformed = root / "res/scenes/bad.yaml"
    malformed.write_text("scene: [\n", encoding="utf-8")

    def run(path):
        return subprocess.run([str(helper), str(root), path], text=True, capture_output=True)

    result = run("res/scenes/valid.yaml")
    assert result.returncode == 0, result.stderr
    assert "objects: []" in result.stdout
    assert result.stderr == ""
    assert run("res/scenes/missing.yaml").returncode != 0
    assert run("res/scenes/bad.yaml").returncode != 0
    assert run("../../etc/passwd").returncode != 0
    assert contained_path(root, "res/scenes/valid.yaml") == valid.resolve()
    try:
        contained_path(root, "../../etc/passwd")
    except ValueError:
        pass
    else:
        raise AssertionError("traversal should be rejected")
    resources = root / "res"
    (resources / "models").mkdir()
    (resources / "models/cube.obj").write_text("v 0 0 0\n", encoding="utf-8")
    try:
        (root / "escape.yaml").symlink_to("/etc/passwd")
    except OSError:
        pass
    else:
        assert run("escape.yaml").returncode != 0
        (resources / "escape.yaml").symlink_to("/etc/passwd")
        (resources / "models/escape.obj").symlink_to("/etc/passwd")
    listed = json.loads(list_resources(resources))
    assert "models/cube.obj" in listed["resources"]
    assert "escape.yaml" not in listed["resources"]
    assert "models/escape.obj" not in listed["resources"]


# --check: every problem in one pass, each with its file and line.
resources = pathlib.Path(__file__).resolve().parents[1] / "res"


def check(root, scene):
    return subprocess.run([str(helper), "--check", str(root), scene], text=True, capture_output=True)


for scene in sorted(resources.rglob("*.yaml")):
    name = scene.relative_to(resources).as_posix()
    if "scenes" not in scene.parts or name == "scenes/tests/Broken.yaml":
        continue
    result = check(resources, name)
    assert result.returncode == 0 and result.stdout == f"{name}: OK\n", result.stdout + result.stderr

result = check(resources, "scenes/tests/Broken.yaml")
assert result.returncode == 1 and result.stderr == "", result
found = result.stdout.splitlines()
for expected in ("scenes/tests/Broken.yaml:9: Light: 'shader'", "scenes/tests/Broken.yaml:17: Block: Lighting 'light'",
                 "scenes/tests/Broken.yaml:21: Marker: Unknown component type 'RenderComponet'",
                 "scenes/tests/Broken.yaml:28: Mover: ", "scripts/tests/SyntaxError.lua:6: SyntaxError: Lua syntax error: 'then'"):
    assert any(line.startswith(expected) for line in found), (expected, found)
assert found[-1] == "scenes/tests/Broken.yaml: 5 problems" and len(found) == 6, found

with tempfile.TemporaryDirectory(prefix="imhotep-check-test-") as temporary:
    root = pathlib.Path(temporary)
    (root / "shaders/effects").mkdir(parents=True)
    (root / "shaders/effects/Dim.shader").write_text("uniform float amount = 0.5; // { min = 0, max = 1 }\n", encoding="utf-8")
    (root / "shaders/effects/Sum.shader").write_text("\nuniform float amount = 1.0 + 1.0; // { }\n", encoding="utf-8")
    for text, expected in (
        ("scene:\n  objects:\n    - name: a\n    - transform: {}\n", "s.yaml:4: Every object needs a name"),
        ("scene:\n  objects:\n    - name: a\n    - name: a\n", "s.yaml:4: Authored object names must be"),
        ("scene:\n  objects:\n    - name: a\n      components:\n        - shader: x\n", "s.yaml:5: Component entries"),
        ("scene:\n  objects:\n    - name: a\n      transform: { pos: { x: left } }\n", "s.yaml:4: "),
        ("scene:\n  objects: [\n", "s.yaml:3: "),
        ("name: empty\n", "s.yaml:1: Scene must contain"),
        ("scripts: [gone.lua]\nscene: { objects: [] }\n", "s.yaml:1: 'scripts' entries"),
        ("environment:\n  sun:\n    colour: 1\nscene: { objects: [] }\n", "s.yaml:3: 'sun' has no field 'colour'"),
        ("scene:\n  objects:\n    - name: a\n      components:\n        - type: RenderComponent\n", "s.yaml:5: a: RenderComponent requires a 'shader'"),
        ("effects:\n  - effect: Dimm\nscene: { objects: [] }\n", "s.yaml:2: There is no effect 'Dimm'"),
        ("effects:\n  - effect: Dim\n    amount: 1\n    amuont: 1\nscene: { objects: [] }\n",
         "s.yaml:4: 'Dim' has no setting 'amuont', only amount."),
        ("effects:\n  - effect: Dim\n    amount: much\nscene: { objects: [] }\n", "s.yaml:3: 'Dim.amount' must be a number"),
        ("effects:\n  - effect: Sum\nscene: { objects: [] }\n", "s.yaml:2: Sum.shader line 2: write a setting as"),
    ):
        (root / "s.yaml").write_text(text, encoding="utf-8")
        result = check(root, "s.yaml")
        assert result.returncode == 1 and result.stdout.startswith(expected), (expected, result.stdout, result.stderr)
    (root / "s.yaml").write_text("scene:\n  objects:\n    - name: a\n      components:\n"
                                 "        - { type: PythonScript, script: some_module }\n", encoding="utf-8")
    assert check(root, "s.yaml").stdout == "s.yaml: OK\n", "a Python module name is not a Lua file"
    assert check(root, "missing.yaml").returncode == 2
    assert check(root, "../s.yaml").returncode == 2

    # A game with its own folder: its files, and the rest from the resource root.
    game = root / "game"
    for folder in ("conf", "scenes", "shaders"):
        (game / folder).mkdir(parents=True)
    (game / "conf/settings.yaml").write_text("", encoding="utf-8")
    (game / "shaders/Own.shader").write_text("", encoding="utf-8")
    (game / "scenes/Main.yaml").write_text(
        "effects:\n  - effect: Dim\nscene:\n  objects:\n    - name: a\n      components:\n"
        "        - {type: LuaScript, script: a.lua, shader: Own.shader}\n"
        "        - {type: LuaScript, script: a.lua, shader: Missing.shader}\n", encoding="utf-8")
    (root / "a.lua").write_text("a = {}\n", encoding="utf-8")
    result = subprocess.run([str(helper), "--check", str(root), "scenes/Main.yaml", str(game)], text=True, capture_output=True)
    assert result.returncode == 1 and result.stdout.splitlines()[0].startswith("scenes/Main.yaml:8: a: 'shader'"), result.stdout
    assert "Missing.shader" in result.stdout and result.stdout.endswith(": 1 problem\n"), result.stdout
    (game / "tables").mkdir()
    (game / "tables/tools.yaml").write_text("columns:\n  weight: number\nrows:\n  - name: saw\n    weight: light\n", encoding="utf-8")
    result = subprocess.run([str(helper), "--check", str(root), "scenes/Main.yaml", str(game)], text=True, capture_output=True)
    assert "tables/tools.yaml:5: tools, saw, weight: must be a number, not 'light'\n" in result.stdout, result.stdout
    assert check(root, "scenes/Main.yaml").returncode == 2, "the game's scene was found without its folder"

print("scene inspection boundary and scene check tests passed")

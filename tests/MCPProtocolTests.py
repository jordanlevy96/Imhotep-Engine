import asyncio
import json
import pathlib
import subprocess
import tempfile
import sys

from mcp import ClientSession
from mcp.client.stdio import StdioServerParameters, stdio_client


repository = pathlib.Path(__file__).resolve().parents[1]
helper = pathlib.Path(sys.argv[1]).resolve()
server = repository / "tools/mcp/imhotep_server.py"


async def main():
    with tempfile.TemporaryDirectory(prefix="imhotep-mcp-protocol-") as temp:
        project = pathlib.Path(temp)
        resources = project / "res"
        (resources / "scenes").mkdir(parents=True)
        (resources / "models").mkdir()
        (resources / "models/cube.obj").write_text("v 0 0 0\n", encoding="utf-8")
        (resources / "shaders").mkdir()
        (resources / "shaders/Basic.shader").write_text("// fixture\n", encoding="utf-8")
        (resources / "shaders/effects").mkdir()
        for effect in ("Dim", "Lines"):
            (resources / f"shaders/effects/{effect}.shader").write_text(
                "uniform float amount = 0.5; // { min = 0, max = 1 }\n", encoding="utf-8")
        (resources / "shaders/effects/presets").mkdir()
        (resources / "shaders/effects/presets/Two.yaml").write_text(
            "name: Two at once\neffects:\n  - effect: Dim\n    amount: 0.75\n  - effect: Lines\n", encoding="utf-8")
        (resources / "scenes/valid.yaml").write_text(
            "name: ProtocolTest\nmetadata: {keep: yes}\nscene:\n  objects:\n"
            "    - name: light\n      extra: preserve\n      transform:\n"
            "        pos: {x: 1, y: 2, z: 3, extension: keep}\n"
            "      components: [{type: FutureComponent, value: keep}]\n",
            encoding="utf-8",
        )
        (resources / "scenes/bad.yaml").write_text("scene: [\n", encoding="utf-8")
        saved_bytes = (resources / "scenes/valid.yaml").read_bytes()
        try:
            (resources / "outside.yaml").symlink_to("/etc/passwd")
        except OSError:
            pass

        stderr = tempfile.TemporaryFile(mode="w+t")
        params = StdioServerParameters(
            command=sys.executable,
            args=[
                str(server), "--project-root", str(project),
                    "--resource-root", str(resources), "--scene-helper", str(helper),
                    "--session-module-dir", str(helper.parent),
            ],
        )
        async with stdio_client(params, errlog=stderr) as (read, write):
            async with ClientSession(read, write) as client:
                initialized = await client.initialize()
                assert initialized.protocolVersion
                tools = await client.list_tools()
                tool_map = {tool.name: tool for tool in tools.tools}
                assert set(tool_map) == {
                    "inspect_scene", "check_scene", "list_resources", "open_edit_session", "inspect_edit_session",
                    "set_scene_position", "set_scene_rotation", "undo_scene_position", "close_edit_session",
                    "undo_scene_edit", "redo_scene_edit", "create_edit_session", "add_scene_object",
                    "delete_scene_object", "rename_scene_object", "set_scene_component", "remove_scene_component",
                    "save_edit_session",
                    "add_scene_effect", "use_scene_effect_preset", "set_scene_effect", "move_scene_effect", "remove_scene_effect",
                }
                assert tool_map["inspect_scene"].annotations.readOnlyHint is True
                assert tool_map["inspect_edit_session"].annotations.readOnlyHint is True
                assert tool_map["set_scene_position"].annotations.readOnlyHint is False
                assert tool_map["undo_scene_position"].annotations.readOnlyHint is False
                assert tool_map["undo_scene_edit"].annotations.readOnlyHint is False
                assert tool_map["redo_scene_edit"].annotations.readOnlyHint is False
                assert tool_map["close_edit_session"].annotations.destructiveHint is True
                assert tool_map["save_edit_session"].annotations.destructiveHint is True
                for name in ("add_scene_object", "delete_scene_object", "rename_scene_object", "set_scene_component",
                             "remove_scene_component"):
                    assert tool_map[name].annotations.readOnlyHint is False, name

                valid = await client.call_tool("inspect_scene", {"scene_path": "res/scenes/valid.yaml"})
                assert not valid.isError
                assert "ProtocolTest" in valid.content[0].text

                listing = await client.call_tool("list_resources", {})
                assert not listing.isError
                resources_result = json.loads(listing.content[0].text)
                assert "models/cube.obj" in resources_result["resources"]
                assert "scenes/valid.yaml" in resources_result["resources"]
                assert "outside.yaml" not in resources_result["resources"]

                for path in ("res/scenes/missing.yaml", "res/scenes/bad.yaml", "../../etc/passwd"):
                    invalid = await client.call_tool("inspect_scene", {"scene_path": path})
                    assert invalid.isError, path
                malformed = await client.call_tool("inspect_scene", {})
                assert malformed.isError
                wrong_type = await client.call_tool("inspect_scene", {"scene_path": 7})
                assert wrong_type.isError
                for path in ("res/scenes/missing.yaml", "res/scenes/bad.yaml", "../../etc/passwd"):
                    rejected_open = await client.call_tool("open_edit_session", {"scene_path": path})
                    assert rejected_open.isError, path

                opened = await client.call_tool("open_edit_session", {"scene_path": "res/scenes/valid.yaml"})
                assert not opened.isError
                opened_data = json.loads(opened.content[0].text)
                session_id = opened_data["session_id"]
                assert opened_data["revision"] == 1
                light_handle = next(item["handle"] for item in opened_data["objects"] if item["name"] == "light")

                state = await client.call_tool("inspect_edit_session", {"session_id": session_id})
                state_data = json.loads(state.content[0].text)
                assert state_data["revision"] == 1 and "extension: keep" in state_data["scene_yaml"]

                edited = await client.call_tool("set_scene_position", {
                    "session_id": session_id, "object_handle": light_handle,
                    "expected_revision": 1, "x": 4, "y": 5, "z": 6,
                })
                assert not edited.isError
                assert json.loads(edited.content[0].text)["revision"] == 2
                stale = await client.call_tool("set_scene_position", {
                    "session_id": session_id, "object_handle": light_handle,
                    "expected_revision": 1, "x": 7, "y": 8, "z": 9,
                })
                assert stale.isError

                state = await client.call_tool("inspect_edit_session", {"session_id": session_id})
                state_data = json.loads(state.content[0].text)
                assert state_data["revision"] == 2 and "x: 4" in state_data["scene_yaml"]
                assert "FutureComponent" in state_data["scene_yaml"]

                undone = await client.call_tool("undo_scene_position", {
                    "session_id": session_id, "object_handle": light_handle, "expected_revision": 2,
                })
                assert not undone.isError and json.loads(undone.content[0].text)["revision"] == 3
                restored = await client.call_tool("inspect_edit_session", {"session_id": session_id})
                restored_data = json.loads(restored.content[0].text)
                assert "x: 1" in restored_data["scene_yaml"] and "extension: keep" in restored_data["scene_yaml"]

                malformed_edit = await client.call_tool("set_scene_position", {
                    "session_id": session_id, "object_handle": light_handle, "expected_revision": True,
                    "x": 1, "y": 2, "z": 3,
                })
                assert malformed_edit.isError

                # Simultaneous writes using one revision serialize: exactly one commits.
                concurrent_calls = await asyncio.gather(*[
                    client.call_tool("set_scene_position", {
                        "session_id": session_id, "object_handle": light_handle,
                        "expected_revision": 3, "x": value, "y": 2, "z": 3,
                    }) for value in (20, 30)
                ])
                assert sum(not call.isError for call in concurrent_calls) == 1
                state = await client.call_tool("inspect_edit_session", {"session_id": session_id})
                assert json.loads(state.content[0].text)["revision"] == 4

                opened_foreign = await client.call_tool("open_edit_session", {"scene_path": "res/scenes/valid.yaml"})
                foreign_data = json.loads(opened_foreign.content[0].text)
                foreign = await client.call_tool("set_scene_position", {
                    "session_id": foreign_data["session_id"], "object_handle": light_handle,
                    "expected_revision": 1, "x": 9, "y": 9, "z": 9,
                })
                assert foreign.isError
                assert not (await client.call_tool("close_edit_session", {"session_id": foreign_data["session_id"]})).isError

                # Multi-step undo and redo in a fresh session.
                history = json.loads((await client.call_tool(
                    "open_edit_session", {"scene_path": "res/scenes/valid.yaml"})).content[0].text)
                history_id = history["session_id"]
                history_light = next(item["handle"] for item in history["objects"] if item["name"] == "light")
                empty_undo = await client.call_tool("undo_scene_edit", {"session_id": history_id, "expected_revision": 1})
                assert empty_undo.isError
                revision = 1
                for x in (10, 20):
                    moved = await client.call_tool("set_scene_position", {
                        "session_id": history_id, "object_handle": history_light,
                        "expected_revision": revision, "x": x, "y": 2, "z": 3,
                    })
                    assert not moved.isError
                    revision = json.loads(moved.content[0].text)["revision"]
                stale_undo = await client.call_tool("undo_scene_edit", {"session_id": history_id, "expected_revision": 1})
                assert stale_undo.isError
                for expected_x, expected_depths in (("x: 10", (1, 1)), ("x: 1", (0, 2))):
                    step = await client.call_tool("undo_scene_edit", {
                        "session_id": history_id, "expected_revision": revision})
                    assert not step.isError
                    step_data = json.loads(step.content[0].text)
                    assert (step_data["undo_depth"], step_data["redo_depth"]) == expected_depths
                    assert {item["handle"] for item in step_data["objects"]} == {
                        item["handle"] for item in history["objects"]}
                    revision = step_data["revision"]
                    shown = json.loads((await client.call_tool(
                        "inspect_edit_session", {"session_id": history_id})).content[0].text)
                    assert expected_x in shown["scene_yaml"] and "extension: keep" in shown["scene_yaml"]
                redone = await client.call_tool("redo_scene_edit", {"session_id": history_id, "expected_revision": revision})
                assert not redone.isError
                redone_data = json.loads(redone.content[0].text)
                assert (redone_data["undo_depth"], redone_data["redo_depth"]) == (1, 1)
                shown = json.loads((await client.call_tool(
                    "inspect_edit_session", {"session_id": history_id})).content[0].text)
                assert "x: 10" in shown["scene_yaml"]
                malformed_undo = await client.call_tool("undo_scene_edit", {
                    "session_id": history_id, "expected_revision": True})
                assert malformed_undo.isError
                assert not (await client.call_tool("close_edit_session", {"session_id": history_id})).isError

                # Authoring: build a new scene, edit components, undo a delete, then save.
                async def call(tool, **arguments):
                    result = await client.call_tool(tool, arguments)
                    assert not result.isError, (tool, result.content[0].text)
                    return json.loads(result.content[0].text)

                def handle_of(state, name):
                    return next(item["handle"] for item in state["objects"] if item["name"] == name)

                created = await call("create_edit_session", scene_name="Authored")
                authored_id = created["session_id"]
                assert created["objects"] == [] and created["scene_path"] is None and created["dirty"]
                assert (await client.call_tool("create_edit_session", {"scene_name": "bad name"})).isError
                state = await call("add_scene_object", session_id=authored_id,
                                   expected_revision=created["revision"], name="lamp")
                state = await call("add_scene_object", session_id=authored_id,
                                   expected_revision=state["revision"], name="crate")
                duplicate = await client.call_tool("add_scene_object", {
                    "session_id": authored_id, "expected_revision": state["revision"], "name": "crate"})
                assert duplicate.isError
                crate = handle_of(state, "crate")
                missing_model = await client.call_tool("set_scene_component", {
                    "session_id": authored_id, "object_handle": crate, "expected_revision": state["revision"],
                    "component_type": "RenderComponent", "fields": {"shader": "Basic.shader", "model": "nope.obj"}})
                assert missing_model.isError
                state = await call("set_scene_component", session_id=authored_id, object_handle=crate,
                                   expected_revision=state["revision"], component_type="Lighting",
                                   fields={"shader": "Basic.shader", "model": "cube.obj", "light": "lamp"})
                state = await call("set_scene_component", session_id=authored_id, object_handle=crate,
                                   expected_revision=state["revision"], component_type="Lighting",
                                   fields={"model": "./cube.obj"})
                shown = await call("inspect_edit_session", session_id=authored_id)
                assert "type: Lighting" in shown["scene_yaml"] and "light: lamp" in shown["scene_yaml"]
                stale_component = await client.call_tool("remove_scene_component", {
                    "session_id": authored_id, "object_handle": crate, "expected_revision": 1,
                    "component_type": "Lighting"})
                assert stale_component.isError
                lamp_in_use = await client.call_tool("delete_scene_object", {
                    "session_id": authored_id, "object_handle": handle_of(state, "lamp"),
                    "expected_revision": state["revision"]})
                assert lamp_in_use.isError
                state = await call("rename_scene_object", session_id=authored_id, object_handle=handle_of(state, "lamp"),
                                   expected_revision=state["revision"], new_name="street_lamp")
                shown = await call("inspect_edit_session", session_id=authored_id)
                assert "light: street_lamp" in shown["scene_yaml"]
                taken = await client.call_tool("rename_scene_object", {
                    "session_id": authored_id, "object_handle": handle_of(state, "street_lamp"),
                    "expected_revision": state["revision"], "new_name": "crate"})
                assert taken.isError and "already exists" in taken.content[0].text
                state = await call("undo_scene_edit", session_id=authored_id, expected_revision=state["revision"])
                state = await call("set_scene_rotation", session_id=authored_id, object_handle=crate,
                                   expected_revision=state["revision"], x=0, y=45, z=-10.5)
                shown = await call("inspect_edit_session", session_id=authored_id)
                assert "y: 45" in shown["scene_yaml"] and "z: -10.5" in shown["scene_yaml"]
                assert (await client.call_tool("set_scene_rotation", {
                    "session_id": authored_id, "object_handle": crate, "expected_revision": state["revision"] - 1,
                    "x": 1, "y": 0, "z": 0})).isError
                state = await call("undo_scene_edit", session_id=authored_id, expected_revision=state["revision"])
                state = await call("remove_scene_component", session_id=authored_id, object_handle=crate,
                                   expected_revision=state["revision"], component_type="Lighting")
                before_delete = (await call("inspect_edit_session", session_id=authored_id))["scene_yaml"]
                state = await call("delete_scene_object", session_id=authored_id,
                                   object_handle=handle_of(state, "lamp"), expected_revision=state["revision"])
                assert [item["name"] for item in state["objects"]] == ["crate"]
                state = await call("undo_scene_edit", session_id=authored_id, expected_revision=state["revision"])
                assert (await call("inspect_edit_session", session_id=authored_id))["scene_yaml"] == before_delete

                # Screen effects: add, tune, reorder, remove, with mistakes refused.
                async def effect_edit(tool, **arguments):
                    return await call(tool, session_id=authored_id, expected_revision=state["revision"], **arguments)

                without_effects = before_delete
                state = await effect_edit("add_scene_effect", effect="Dim")
                state = await effect_edit("add_scene_effect", effect="Lines")
                state = await effect_edit("set_scene_effect", index=0, fields={"amount": 0.25, "enabled": False})
                state = await effect_edit("move_scene_effect", index=0, to_index=1)
                assert state["effects"] == [{"index": 0, "effect": "Lines", "enabled": True},
                                            {"index": 1, "effect": "Dim", "enabled": False}]
                state = await effect_edit("use_scene_effect_preset", preset="Two")
                assert [entry["effect"] for entry in state["effects"]] == ["Lines", "Dim", "Dim", "Lines"]
                state = await effect_edit("use_scene_effect_preset", preset="Two", replace=True)
                assert [entry["effect"] for entry in state["effects"]] == ["Dim", "Lines"]
                for undone in range(2):
                    state = await call("undo_scene_edit", session_id=authored_id, expected_revision=state["revision"])
                for tool, arguments in (("add_scene_effect", {"effect": "Missing"}),
                                        ("use_scene_effect_preset", {"preset": "Missing"}),
                                        ("use_scene_effect_preset", {"preset": "../../../scenes/valid"}),
                                        ("set_scene_effect", {"index": 1, "fields": {"amuont": 1}}),
                                        ("set_scene_effect", {"index": 7, "fields": {"amount": 1}}),
                                        ("remove_scene_effect", {"index": -1})):
                    refused = await client.call_tool(tool, {
                        "session_id": authored_id, "expected_revision": state["revision"], **arguments})
                    assert refused.isError, tool
                assert "amount: 0.25" in (await call("inspect_edit_session", session_id=authored_id))["scene_yaml"]
                state = await effect_edit("remove_scene_effect", index=0)
                state = await effect_edit("remove_scene_effect", index=0)
                assert (await call("inspect_edit_session", session_id=authored_id))["scene_yaml"] == without_effects

                # Save: a new scene needs a path; other existing files need overwrite; escapes are refused.
                assert (await client.call_tool("save_edit_session", {
                    "session_id": authored_id, "expected_revision": state["revision"]})).isError
                for bad_path in ("../outside.yaml", "res/missing-dir/a.yaml", "res/scenes/a.txt"):
                    assert (await client.call_tool("save_edit_session", {
                        "session_id": authored_id, "expected_revision": state["revision"],
                        "scene_path": bad_path})).isError, bad_path
                assert (await client.call_tool("save_edit_session", {
                    "session_id": authored_id, "expected_revision": state["revision"],
                    "scene_path": "res/scenes/valid.yaml"})).isError
                assert (resources / "scenes/valid.yaml").read_bytes() == saved_bytes
                state = await call("save_edit_session", session_id=authored_id, expected_revision=state["revision"],
                                   scene_path="res/scenes/authored.yaml")
                assert state["scene_path"] == "res/scenes/authored.yaml" and not state["dirty"]
                assert state["undo_depth"] > 0
                saved = await client.call_tool("inspect_scene", {"scene_path": "res/scenes/authored.yaml"})
                assert not saved.isError and "crate" in saved.content[0].text
                state = await call("add_scene_object", session_id=authored_id,
                                   expected_revision=state["revision"], name="barrel")
                state = await call("save_edit_session", session_id=authored_id, expected_revision=state["revision"])
                assert "barrel" in (resources / "scenes/authored.yaml").read_text(encoding="utf-8")
                assert not (await client.call_tool("close_edit_session", {"session_id": authored_id})).isError

                assert (resources / "scenes/valid.yaml").read_bytes() == saved_bytes
                assert not (await client.call_tool("close_edit_session", {"session_id": session_id})).isError
                assert (await client.call_tool("inspect_edit_session", {"session_id": session_id})).isError

        # Session identifiers are process-local and cannot be resumed after server restart.
        restart_params = StdioServerParameters(
            command=sys.executable,
            args=[str(server), "--project-root", str(project), "--resource-root", str(resources),
                  "--scene-helper", str(helper), "--session-module-dir", str(helper.parent)],
        )
        async with stdio_client(restart_params, errlog=stderr) as (read, write):
            async with ClientSession(read, write) as restarted_client:
                await restarted_client.initialize()
                expired = await restarted_client.call_tool("inspect_edit_session", {"session_id": session_id})
                assert expired.isError
        assert (resources / "scenes/valid.yaml").read_bytes() == saved_bytes

        await check_game_root(project, resources, stderr)

        # The SDK could only complete initialization and all requests if stdout contained
        # valid MCP framing exclusively; diagnostic output is captured separately.
        stderr.close()
        print(f"MCP protocol tests passed (negotiated {initialized.protocolVersion})")


async def check_game_root(project, resources, stderr):
    """A game in its own folder: its scenes are read and saved there, with the files of both folders."""
    with tempfile.TemporaryDirectory(prefix="imhotep-mcp-game-") as temp:
        game = pathlib.Path(temp)
        for folder in ("conf", "scenes", "shaders"):
            (game / folder).mkdir()
        (game / "shaders/Own.shader").write_text("// fixture\n", encoding="utf-8")
        arguments = [str(server), "--project-root", str(project), "--resource-root", str(resources),
                     "--scene-helper", str(helper), "--session-module-dir", str(helper.parent), "--game-root", str(game)]
        refused = subprocess.run([sys.executable, *arguments], capture_output=True, text=True, stdin=subprocess.DEVNULL, timeout=30)
        assert refused.returncode == 2 and "conf/settings.yaml" in refused.stderr, refused.stderr
        (game / "conf/settings.yaml").write_text("", encoding="utf-8")
        async with stdio_client(StdioServerParameters(command=sys.executable, args=arguments), errlog=stderr) as (read, write):
            async with ClientSession(read, write) as client:
                await client.initialize()

                async def call(tool, **values):
                    result = await client.call_tool(tool, values)
                    assert not result.isError, result.content[0].text
                    return result.content[0].text

                listed = json.loads(await call("list_resources"))["resources"]
                assert "shaders/Own.shader" in listed and "shaders/Basic.shader" in listed, listed
                state = json.loads(await call("create_edit_session", scene_name="Main"))
                session = {"session_id": state["session_id"]}
                state = json.loads(await call("add_scene_object", **session, expected_revision=state["revision"], name="Thing"))
                state = json.loads(await call("set_scene_component", **session, expected_revision=state["revision"],
                                              object_handle=state["objects"][0]["handle"], component_type="RenderComponent",
                                              fields={"shader": "Own.shader", "model": "cube.obj"}))
                state = json.loads(await call("add_scene_effect", **session, expected_revision=state["revision"], effect="Dim"))
                state = json.loads(await call("save_edit_session", **session, expected_revision=state["revision"],
                                              scene_path="scenes/Main.yaml"))
                assert state["scene_path"] == "scenes/Main.yaml" and (game / "scenes/Main.yaml").is_file(), state
                assert (await call("check_scene", scene_path="scenes/Main.yaml")) == "scenes/Main.yaml: OK\n"
                assert (await call("check_scene", scene_path="scenes/valid.yaml")).startswith("scenes/valid.yaml:")
                assert "Own.shader" in await call("inspect_scene", scene_path="scenes/Main.yaml")
                assert (await client.call_tool("inspect_scene", {"scene_path": "../" + game.name + "x.yaml"})).isError


asyncio.run(main())

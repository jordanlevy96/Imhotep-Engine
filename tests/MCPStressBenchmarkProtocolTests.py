"""Exercise run_stress_benchmark over stdio MCP with the official SDK.

Usage: MCPStressBenchmarkProtocolTests.py <imhotep-scene-inspect> <imhotep-stress-bench>
"""

import asyncio
import json
import pathlib
import sys
import tempfile

from mcp import ClientSession
from mcp.client.stdio import StdioServerParameters, stdio_client


repository = pathlib.Path(__file__).resolve().parents[1]
scene_helper = pathlib.Path(sys.argv[1]).resolve()
stress_bench = pathlib.Path(sys.argv[2]).resolve()
server = repository / "tools/mcp/imhotep_server.py"


async def main():
    with tempfile.TemporaryDirectory(prefix="imhotep-mcp-stress-") as temporary:
        project = pathlib.Path(temporary)
        resources = project / "res"
        resources.mkdir()
        before = sorted(path.name for path in project.rglob("*"))

        stderr = tempfile.TemporaryFile(mode="w+t")
        params = StdioServerParameters(
            command=sys.executable,
            args=[
                str(server), "--project-root", str(project), "--resource-root", str(resources),
                "--scene-helper", str(scene_helper), "--read-only", "--stress-bench", str(stress_bench),
            ],
        )
        async with stdio_client(params, errlog=stderr) as (read, write):
            async with ClientSession(read, write) as client:
                await client.initialize()
                tools = {tool.name: tool for tool in (await client.list_tools()).tools}
                assert set(tools) == {"inspect_scene", "check_scene", "list_resources", "run_stress_benchmark"}, set(tools)
                assert tools["run_stress_benchmark"].annotations.readOnlyHint is True

                result = await client.call_tool("run_stress_benchmark", {"entities": 2000, "ticks": 10})
                assert not result.isError, result.content
                report = json.loads(result.content[0].text)
                assert report["scene"]["entities"] == 2000
                assert [system["name"] for system in report["systems"]] == [
                    "ScriptSystem", "TweenSystem", "HierarchySystem"]
                assert all(system["samples"] == 10 for system in report["systems"])
                assert report["config"]["render"] is False
                assert "render" in tools["run_stress_benchmark"].inputSchema["properties"]

                for bad in ({"entities": 0}, {"entities": 200_001}, {"ticks": 1.5},
                            {"scripted_percent": 101}, {"entities": "many"}, {"render": 3}):
                    rejected = await client.call_tool("run_stress_benchmark", bad)
                    assert rejected.isError, bad

        assert sorted(path.name for path in project.rglob("*")) == before, "benchmark must not write files"
        stderr.seek(0)
        assert "Traceback" not in stderr.read()
        stderr.close()
        print("Stress benchmark MCP protocol tests passed")


asyncio.run(main())

"""Exercise the shared scene command protocol through stdio."""
import json
import math
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
EXE = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else ROOT / "build/debug/virtualSandbox.exe"


def main():
    requests = []
    next_id = 1

    def request(method, **params):
        nonlocal next_id
        identifier = next_id
        next_id += 1
        requests.append(dict(jsonrpc="2.0", id=identifier, method=method, params=params))
        return identifier

    def call(name, **arguments):
        return request("tools/call", name=name, arguments=arguments)

    def edit(*ops):
        return call("scene_command", ops=ops)

    request("initialize", protocolVersion="2024-11-05", capabilities={},
            clientInfo={"name": "scene-test", "version": "1"})
    requests.append(dict(jsonrpc="2.0", method="notifications/initialized"))
    catalog = request("tools/list")
    no_scene = call("get_state", include_scene=True)
    loaded = call("load_experiment", path="experiments/ecs_scene/scene.vsb.toml")
    default = call("get_state")
    before = call("get_state", include_scene=True)
    edited = edit(
        dict(op="create", id="sat_1", name="Satellite", parent="hero_cube",
             pos=[2, 0, 0], scale=[0.4, 0.4, 0.4], mesh="cube", color=[0.2, 0.8, 0.9, 1]),
        dict(op="set_transform", id="pedestal", rot=[0, 45, 0]),
    )
    after = call("get_state", include_scene=True)
    invalid = edit(dict(op="set_metadata", id="pedestal", name="Broken"),
                   dict(op="reparent", id="pedestal", parent="sat_1"))
    invalid_mesh = edit(dict(op="set_mesh", id="sat_1", mesh="missing.glb"))
    rollback = call("get_state", include_scene=True)
    capture = call("step_and_capture", frames=3, out="build/m7_mcp_after.png")
    undo = edit(dict(op="undo"))
    undone = call("get_state", include_scene=True)
    redo = edit(dict(op="redo"))
    redone = call("get_state", include_scene=True)
    saved = edit(dict(op="save", path="build/m7_saved.vsb.toml"))
    saved_state = call("get_state", include_scene=True)
    reopened = call("load_experiment", path="build/m7_saved.vsb.toml")
    reloaded_state = call("get_state", include_scene=True)

    report_path = ROOT / "build/m7_mcp.json"
    process = subprocess.run(
        [str(EXE), "--mcp", "--headless", "--report", str(report_path)], cwd=ROOT,
        input="".join(json.dumps(row) + "\n" for row in requests),
        encoding="utf-8", capture_output=True, timeout=60,
    )
    assert process.returncode == 0, (process.returncode, process.stdout, process.stderr)
    messages = [json.loads(line) for line in process.stdout.splitlines()]
    assert len(messages) == next_id - 1
    replies = {}
    for message in messages:
        assert message["jsonrpc"] == "2.0" and "error" not in message, message
        assert message["id"] not in replies, message
        replies[message["id"]] = message["result"]
    assert set(replies) == set(range(1, next_id))
    tools = replies[catalog]["tools"]
    assert len(tools) == 15 and {"get_neural_metrics", "scene_command", "get_render_graph"} <= {tool["name"] for tool in tools}, tools

    def result(identifier, error=False):
        reply = replies[identifier]
        value = json.loads(reply["content"][0]["text"])
        assert reply["isError"] == error, value
        return value

    def state(identifier):
        data = result(identifier)["scene"]
        return data, {entity["id"]: entity for entity in data["entities"]}

    assert "scene" not in result(no_scene) and "scene" not in result(default)
    assert result(loaded)["status"] == "ok" and result(loaded)["shader_errors"] == []
    assert not state(before)[0]["dirty"] and state(before)[0]["undo_depth"] == 0
    assert result(edited)["created"] == ["sat_1"] and result(edited)["undo_depth"] == 1
    after_scene, entities = state(after)
    expected = (1.98 * math.cos(math.radians(80)), 0.75, -1.98 * math.sin(math.radians(80)))
    assert entities["sat_1"]["parent"] == "hero_cube"
    assert all(math.isclose(v, e, abs_tol=1e-5) for v, e in zip(entities["sat_1"]["world_pos"], expected))
    assert "cycle" in result(invalid, error=True)["message"]
    assert result(invalid_mesh, error=True)["status"] == "error"
    assert state(rollback)[0] == after_scene
    assert result(capture)["validation_errors"] == []
    png = ROOT / "build/m7_mcp_after.png"
    assert png.stat().st_size > 8 and png.read_bytes().startswith(b"\x89PNG\r\n\x1a\n")
    assert result(undo)["redo_depth"] == 1 and result(redo)["undo_depth"] == 1
    assert state(undone)[1] == state(before)[1]
    assert state(redone)[1] == entities
    assert not result(saved)["dirty"] and not state(saved_state)[0]["dirty"]
    assert result(reopened)["status"] == "ok" and state(reloaded_state)[1] == entities
    report = json.loads(report_path.read_text(encoding="utf-8"))
    assert report["status"] == "ok" and report["shader_errors"] == report["validation_errors"] == []
    print(f"MCP scene: exit=0, JSON-RPC={len(messages)}, tools={len(tools)}, PNG={png.stat().st_size} bytes")


if __name__ == "__main__":
    main()

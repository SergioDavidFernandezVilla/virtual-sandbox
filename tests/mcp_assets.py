"""Verify asset reflection and forced reload through the stdio MCP transport."""
import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
EXE = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else ROOT / "build/debug/virtualSandbox.exe"


def call(identifier, name, **arguments):
    return {"jsonrpc": "2.0", "id": identifier, "method": "tools/call",
            "params": {"name": name, "arguments": arguments}}


def result(reply):
    assert not reply["isError"], reply
    return json.loads(reply["content"][0]["text"])


def main():
    requests = [
        {"jsonrpc": "2.0", "id": 1, "method": "initialize"},
        {"jsonrpc": "2.0", "method": "notifications/initialized"},
        {"jsonrpc": "2.0", "id": 2, "method": "tools/list"},
        call(3, "load_experiment", path="experiments/hdri_data/experiment.toml"),
        call(4, "get_state"),
        call(5, "set_params", **{"pass": "raytrace_hdri", "values": {"env_intensity": 1.1, "roughness": 0.4}}),
        call(6, "reload_experiment", reload_assets=True),
        call(7, "get_state"),
        call(8, "step_and_capture", frames=3, out="build/m5_mcp.png"),
    ]
    process = subprocess.run(
        [str(EXE), "--mcp", "--headless"], cwd=ROOT,
        input="".join(json.dumps(request) + "\n" for request in requests),
        text=True, capture_output=True, timeout=30,
    )
    assert process.returncode == 0 and not process.stderr, (process.returncode, process.stderr)
    replies = {}
    for line in process.stdout.splitlines():
        reply = json.loads(line)
        assert reply["jsonrpc"] == "2.0" and reply["id"] not in replies, reply
        replies[reply["id"]] = reply["result"]
    assert set(replies) == set(range(1, 9)), replies
    assert len(replies[2]["tools"]) == 15 and {"get_neural_metrics", "get_render_graph"} <= set(t["name"] for t in replies[2]["tools"]), replies[2]
    for identifier in (3, 6):
        value = result(replies[identifier])
        assert value["status"] == "ok" and not value["shader_errors"], value
    state = result(replies[4])
    expected_textures = {
        "albedo": {"name": "albedo", "size": [64, 64], "format": "rgba8_srgb", "mipmaps": 7},
        "env_map": {"name": "env_map", "size": [64, 32], "format": "rgba16f", "mipmaps": 7},
    }
    assert {entry["name"]: entry for entry in state["textures"]} == expected_textures, state
    assert state["buffers"] == [
        {"name": "spheres", "count": 5, "stride": 32, "source": "assets/spheres.bin"}
    ], state
    assert result(replies[5]) == {"applied": ["env_intensity", "roughness"], "invalid": {}}
    reloaded = result(replies[7])
    assert reloaded["textures"] == state["textures"] and reloaded["buffers"] == state["buffers"]
    params = {entry["name"]: entry["value"] for entry in reloaded["passes"][0]["params"]}
    assert abs(params["env_intensity"] - 1.1) < 1e-6 and abs(params["roughness"] - 0.4) < 1e-6, params
    capture = result(replies[8])
    assert capture["status"] == "ok" and capture["frame"] == 3 and not capture["validation_errors"], capture
    png = ROOT / capture["out"]
    assert png.read_bytes().startswith(b"\x89PNG\r\n\x1a\n")
    print(f"MCP assets: exit=0, JSON-RPC={len(replies)}, tools={len(replies[2]['tools'])}, PNG={png.stat().st_size} bytes")
    print(json.dumps({"textures": state["textures"], "buffers": state["buffers"]}, separators=(",", ":")))


if __name__ == "__main__":
    main()

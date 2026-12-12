"""Verify render progress and cancellation across two native MCP connections."""

import json
import os
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import tempfile
import time
from contextlib import closing

import mcp_attach as attach


class Client:
    def __init__(self, connection):
        self.socket = connection
        connection.settimeout(10)
        self.input = connection.makefile("rb")
        self.next_id = 1
        self.send(attach.INIT)
        assert self.receive()["id"] == 1
        self.send(attach.INITIALIZED)

    def close(self):
        self.input.close()
        self.socket.close()

    def send(self, message):
        self.socket.sendall(message.encode("utf-8") + b"\n")

    def request(self, tool, **args):
        self.next_id += 1
        self.send(attach.tool(self.next_id, tool, **args))
        return self.next_id

    def receive(self):
        line = self.input.readline()
        assert line, "MCP closed before sending a response"
        return json.loads(line)

    def call(self, tool, *, error=False, **args):
        identifier = self.request(tool, **args)
        response = self.receive()
        assert response["id"] == identifier and "result" in response, response
        payload = response["result"]
        assert payload["isError"] is error, payload
        return json.loads(payload["content"][0]["text"])


def wait_state(client, frame):
    limit = time.monotonic() + 7
    while time.monotonic() < limit:
        current = client.call("get_state", sections=["params"], passes=["sdf_march"])["frame"]
        if current > frame:
            return current
    raise AssertionError(f"Client B did not observe progress after frame {frame}")


def exercise(first, second, artifact):
    first.call("set_session_context", session_id="jobs-A", model_id="test-model", task_id="cooperative-render")
    second.call("set_session_context", session_id="jobs-B")
    loaded = first.call("load_experiment", path="experiments/hello_sdf/experiment.toml")
    assert loaded["shader_errors"] == []
    total = 100_000
    accepted = first.call("start_render_job", frames=total, out=str(artifact))
    assert accepted["state"] == "queued" and accepted["completed_frames"] == 0, accepted
    job = accepted["job_id"]
    start = time.monotonic_ns()
    limit = time.monotonic() + 7
    while True:
        before = second.call("get_job", job_id=job)
        if before["completed_frames"] > 0:
            break
        assert time.monotonic() < limit
    assert before["state"] == "running" and 0 < before["completed_frames"] < total, before
    state = second.call("get_state", sections=["params"])
    after = second.call("get_job", job_id=job)
    while after["completed_frames"] <= before["completed_frames"]:
        assert time.monotonic() < limit
        after = second.call("get_job", job_id=job)
    assert 0 < state["frame"] < total and after["state"] == "running", (state, after)
    busy = second.call("load_experiment", path="experiments/mrt_smoke/experiment.toml", error=True)
    assert busy["code"] == "job_busy" and busy["job_id"] == job, busy
    cancelled = second.call("cancel_job", job_id=job)
    assert cancelled["state"] == "cancelled" and after["completed_frames"] <= cancelled["completed_frames"] < total
    assert first.call("get_job", job_id=job) == cancelled
    assert not artifact.exists(), "A cancelled job must not create a partial capture"
    print(f"B get_job {before['completed_frames']} -> get_state frame {state['frame']} -> "
          f"get_job {after['completed_frames']} -> cancel {cancelled['completed_frames']}/{total}; "
          f"{(time.monotonic_ns() - start)/1e6:.1f} ms", flush=True)

    small = first.call("start_render_job", frames=3, reset_sim=True, out=str(artifact))
    deadline = time.monotonic() + 7
    while True:
        finished = first.call("get_job", job_id=small["job_id"])
        if finished["state"] == "completed":
            assert finished["result"]["validation_errors"] == [] and artifact.read_bytes().startswith(b"\x89PNG")
            break
        assert time.monotonic() < deadline and finished["state"] in ("queued", "running"), finished

    legacy = first.request("step_and_capture", frames=1000)
    progress = wait_state(second, finished["result"]["frame"])
    assert progress < finished["result"]["frame"] + 1000, progress
    response = first.receive()
    assert response["id"] == legacy and not response["result"]["isError"], response
    baseline = first.call("get_state", sections=["params"], passes=["sdf_march"], revision=True)
    sweep = first.call("start_render_job", sweep=[
        {"pass": "sdf_march", "values": {"speed": 0.5}, "frames": 2},
        {"pass": "sdf_march", "values": {"speed": 2.0}, "frames": 2},
    ])
    deadline = time.monotonic() + 7
    while True:
        result = first.call("get_job", job_id=sweep["job_id"])
        if result["state"] == "completed":
            assert result["completed_frames"] == 4, result
            break
        assert time.monotonic() < deadline and result["state"] in ("queued", "running"), result
    changes = first.call("get_state", sections=["params"], passes=["sdf_march"],
                         since_revision=baseline["revision"])
    assert changes["diff"]["params"] == {"sdf_march": {"speed": 2.0}}, changes

    first.call("load_experiment", path="experiments/ecs_scene/scene.vsb.toml")
    baseline = first.call("get_state", sections=["scene"], revision=True)
    first.call("scene_command", ops=[{"op": "create", "id": "new-node", "name": "New"},
                                     {"op": "delete", "id": "satellite"}])
    changes = first.call("get_state", sections=["scene"], since_revision=baseline["revision"])
    assert {entity["id"] for entity in changes["diff"]["scene"]["upsert"]} == {"new-node"}, changes
    assert changes["diff"]["scene"]["removed"] == ["satellite"], changes
    fixture = attach.ROOT / "experiments" / "render_2d_smoke"
    scene = artifact.parent / "graph scene.vsb.toml"
    shutil.copyfile(fixture / "scene.vsb.toml", scene)
    shutil.copyfile(fixture / "field.comp", artifact.parent / "field.comp")
    first.call("load_experiment", path=str(scene))
    compact = second.call("get_render_graph")
    assert compact["plan"] == "initial_frame" and "barrier_details" not in compact, compact
    assert [p["name"] for p in compact["passes"]] == ["write_field", "draw_2d"], compact
    assert compact["barriers"] == {"image": 4, "buffer": 0, "transitions": 4}, compact
    assert compact["resources"] == [["@instances:draw_2d", "buffer", "external"],
                                    ["field", "image", "transient"], ["final", "image", "transient"]], compact
    print("get_render_graph compact:", json.dumps(compact, separators=(",", ":")), flush=True)
    details = second.call("get_render_graph", offset=1, limit=1, barrier_offset=2, verbose=True)
    assert [p["name"] for p in details["passes"]] == ["draw_2d"] and details["next_resources"] == 2, details
    assert details["next_barrier_details"] == 3 and details["barrier_details"] == [
        {"resource": "field", "before": "draw_2d", "side": 0, "layout": ["general", "shader_read_only"],
         "src": {"access": ["storage_write"], "stages": ["compute"]},
         "dst": {"access": ["sampled_read"], "stages": ["fragment"]}}], details
    snapshot = first.call("get_state", include_scene=True)
    field = next(entity for entity in snapshot["scene"]["entities"] if entity["id"] == "heatmap")
    assert field["sprite2d"]["texture"] == "field" and field["sprite2d"]["color"] == [1, 1, 1, 1], field
    capture = first.call("step_and_capture", frames=4, reset_sim=True, out=str(artifact.parent / "2d.png"))
    assert capture["frame"] == 4 and not capture["validation_errors"], capture
    valid_scene = scene.read_text(encoding="utf-8")
    scene.write_text(valid_scene.replace(
        'shader = "field.comp"', 'shader = "field.comp"\ndepends_on = ["draw_2d"]'), encoding="utf-8")
    failed = first.call("reload_experiment", error=True)
    assert failed["shader_errors"][0]["code"] == "graph_cycle", failed
    assert second.call("get_render_graph") == compact, "Reload replaced the last valid graph"
    scene.write_text(valid_scene, encoding="utf-8")
    first.call("reload_experiment")

    metrics = second.call("get_session_metrics")
    assert metrics["mcp"]["calls"] >= 10 and metrics["gpu"]["frame_time"]["host"]["p95_ms"] > 0, metrics
    assert not metrics["write_error"] and metrics["dropped_events"] == 0, metrics
    return Path(metrics["jsonl_path"]), metrics["engine_session_id"]


def run():
    with socket.socket() as reservation:
        reservation.bind(("127.0.0.1", 0))
        attach.PORT = reservation.getsockname()[1]
    with tempfile.TemporaryDirectory(prefix="vsb jobs ") as tmp:
        options = {}
        isolated = False
        if os.name == "nt":
            process_ids = (attach.ctypes.c_ulong * 1)()
            isolated = attach.ctypes.windll.kernel32.GetConsoleProcessList(process_ids, 1) == 0
            if isolated:
                startup = subprocess.STARTUPINFO()
                startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
                startup.wShowWindow = subprocess.SW_HIDE
                options = {"creationflags": subprocess.CREATE_NEW_CONSOLE, "startupinfo": startup}
            else:
                options = {"creationflags": subprocess.CREATE_NEW_PROCESS_GROUP}
        with subprocess.Popen([str(attach.SERVER), "--headless", "--listen", f"127.0.0.1:{attach.PORT}",
                               "--width", "160", "--height", "90", "--telemetry-dir", tmp, "--quiet"],
                              cwd=attach.ROOT, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, **options) as process:
            try:
                attach.wait_listening(process)
                endpoint = ("127.0.0.1", attach.PORT)
                with closing(Client(socket.create_connection(endpoint))) as first, \
                     closing(Client(socket.create_connection(endpoint))) as second:
                    path, session = exercise(first, second, Path(tmp) / "job capture.png")
                attach.shutdown_listener(process, isolated)
                events = [json.loads(line) for line in path.read_text(encoding="utf-8").splitlines()]
                assert events[-1]["event"] == "session_end", events[-1]
                assert all(e["engine_session_id"] == session and e["schema_version"] == 1 for e in events)
                assert any(e["event"] == "mcp_call" and e["tool"] == "get_render_graph" and e["status"] == "ok"
                           for e in events)
                render2d = next(e for e in events if e["event"] == "render_batch" and
                                e["experiment"] == "render_2d_smoke" and e["completed_frames"] == 4)
                timings = render2d["gpu"]["passes_ms"]
                assert set(timings) == {"write_field", "draw_2d"} and all(ms > 0 for ms in timings.values()), timings
                print("render_2d_smoke JSONL passes_ms:", timings, flush=True)
                assert any(e["event"] == "render_batch" and e["state"] == "cancelled" and
                           0 < e["completed_frames"] < e["total_frames"] for e in events)
                contexts = {e["model"]["session_id"] for e in events if e["event"] == "mcp_call"}
                assert {"jobs-A", "jobs-B"} <= contexts, contexts
            finally:
                if process.poll() is None:
                    process.kill()
                    process.wait(timeout=5)
                diagnostic = process.stderr.read().decode(errors="replace")
                if diagnostic:
                    print(diagnostic, file=sys.stderr)


if __name__ == "__main__":
    run()

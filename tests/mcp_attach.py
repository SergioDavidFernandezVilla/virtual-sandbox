"""Exercise the native listener and attach bridge on loopback."""
import concurrent.futures
import ctypes
import json
import math
import os
from pathlib import Path
import signal
import socket
import subprocess
import sys
import time
from contextlib import contextmanager

ROOT = Path(__file__).resolve().parent.parent
SERVER = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else ROOT / "build/debug/virtualSandbox.exe"
PORT = 17777
ENV = os.environ.copy()


def request(identifier, method, params=None):
    message = {"jsonrpc": "2.0", "method": method}
    if identifier is not None:
        message["id"] = identifier
    if params is not None:
        message["params"] = params
    return json.dumps(message)


def tool(identifier, name, **arguments):
    return request(identifier, "tools/call", {"name": name, "arguments": arguments})


INIT = request(1, "initialize", {
    "protocolVersion": "2024-11-05",
    "capabilities": {},
    "clientInfo": {"name": "attach-test", "version": "1"},
})
INITIALIZED = request(None, "notifications/initialized")
PING = request(2, "ping")


def attach_args(port=PORT, *flags):
    return [str(SERVER), "--mcp-attach", f"127.0.0.1:{port}", *flags]


def replies(stdout):
    result = {}
    for line in stdout.splitlines():
        value = json.loads(line)
        assert value["jsonrpc"] == "2.0", line
        assert value["id"] not in result, line
        assert "result" in value and "error" not in value, line
        result[value["id"]] = value["result"]
    return result


def session(*messages, port=PORT, flags=()):
    result = subprocess.run(
        attach_args(port, *flags), cwd=ROOT, env=ENV, text=True,
        input="\n".join(messages) + "\n", capture_output=True, timeout=20,
    )
    assert result.returncode == 0, result.stderr
    return replies(result.stdout), result.stderr.strip()


def payload(message):
    assert not message.get("isError"), message
    return json.loads(message["content"][0]["text"])


def wait_listening(process):
    deadline = time.monotonic() + 10
    while time.monotonic() < deadline and process.poll() is None:
        try:
            with socket.create_connection(("127.0.0.1", PORT), timeout=0.2):
                return
        except OSError:
            time.sleep(0.05)
    raise RuntimeError("listener did not start")


def shutdown_listener(process, isolated):
    if os.name != "nt":
        process.send_signal(signal.SIGTERM)
    elif not isolated:
        process.send_signal(signal.CTRL_BREAK_EVENT)
    else:
        # Deliver CTRL+BREAK in the listener's dedicated console.
        helper = """
import ctypes, sys, time
kernel = ctypes.WinDLL("kernel32", use_last_error=True)
kernel.FreeConsole()
assert kernel.AttachConsole(int(sys.argv[1])), ctypes.get_last_error()
Handler = ctypes.WINFUNCTYPE(ctypes.c_int, ctypes.c_ulong)
ignore = Handler(lambda _: 1)
assert kernel.SetConsoleCtrlHandler(ignore, True), ctypes.get_last_error()
assert kernel.GenerateConsoleCtrlEvent(1, 0), ctypes.get_last_error()
time.sleep(0.25)
"""
        subprocess.run([sys.executable, "-c", helper, str(process.pid)], check=True, timeout=5)
    assert process.wait(timeout=10) == 0, "listener did not exit cleanly"


@contextmanager
def listener():
    options = {}
    isolated = False
    if os.name == "nt":
        process_ids = (ctypes.c_ulong * 1)()
        isolated = ctypes.windll.kernel32.GetConsoleProcessList(process_ids, 1) == 0
        if isolated:
            info = subprocess.STARTUPINFO()
            info.dwFlags |= subprocess.STARTF_USESHOWWINDOW
            info.wShowWindow = subprocess.SW_HIDE
            options = {"creationflags": subprocess.CREATE_NEW_CONSOLE, "startupinfo": info}
        else:
            options = {"creationflags": subprocess.CREATE_NEW_PROCESS_GROUP}
    with subprocess.Popen(
        [str(SERVER), "--headless", "--listen", f"127.0.0.1:{PORT}"], cwd=ROOT, env=ENV,
        stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True,
        **options,
    ) as process:
        try:
            wait_listening(process)
            yield
            shutdown_listener(process, isolated)
            print("listener exit=0")
        finally:
            if process.poll() is None:
                process.kill()
                process.wait(timeout=5)
            diagnostics = process.stderr.read()
            if diagnostics:
                print(diagnostics, file=sys.stderr, end="")


def persistence():
    first, diagnostics = session(
        INIT, INITIALIZED, request(2, "tools/list"),
        tool(3, "load_experiment", path="experiments/gltf_viewer/experiment.toml"),
        tool(4, "set_camera", pos=[3.2, 2.0, 4.1]),
        tool(5, "step_and_capture", frames=3, out="build/m4b_attach.png"),
    )
    assert set(first) == {1, 2, 3, 4, 5} and not diagnostics
    assert len(first[2]["tools"]) == 15 and {"get_neural_metrics", "get_render_graph"} <= set(t["name"] for t in first[2]["tools"])
    loaded = payload(first[3])
    assert loaded["status"] == "ok" and not loaded["shader_errors"]
    camera = payload(first[4])
    capture = payload(first[5])
    assert capture["status"] == "ok" and capture["frame"] == 4 and not capture["validation_errors"]
    png = ROOT / capture["out"]
    with png.open("rb") as contents:
        assert contents.read(8) == b"\x89PNG\r\n\x1a\n"
    second, diagnostics = session(INIT, tool(2, "get_state"))
    assert set(second) == {1, 2} and not diagnostics
    state = payload(second[2])
    assert state["experiment"] == "gltf_viewer" and state["camera"] == camera and state["frame"] == 4
    assert all(math.isclose(actual, expected, abs_tol=1e-6)
               for actual, expected in zip(camera["pos"], [3.2, 2.0, 4.1], strict=True))
    print(f"persistence exits=0/0 jsonrpc=5/2 bytes={png.stat().st_size} frame={state['frame']}")


def concurrency():
    with subprocess.Popen(
        attach_args(), cwd=ROOT, env=ENV, text=True,
        stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
    ) as idle:
        try:
            idle.stdin.write(INIT + "\n")
            idle.stdin.flush()
            with concurrent.futures.ThreadPoolExecutor(max_workers=1) as runner:
                pending = runner.submit(idle.stdout.readline)
                try:
                    assert set(replies(pending.result(timeout=5))) == {1}
                except BaseException:
                    idle.kill()
                    raise
            start = time.monotonic()
            second, diagnostics = session(INIT, PING)
            elapsed = (time.monotonic() - start) * 1000
            assert set(second) == {1, 2} and second[2] == {} and not diagnostics and elapsed < 2000
            assert idle.poll() is None
            tail, diagnostics = idle.communicate(timeout=5)
            assert idle.returncode == 0 and not tail and not diagnostics
            print(f"concurrency idle+active exits=0/0 jsonrpc=1/2 second_client_ms={elapsed:.1f}")
        finally:
            if idle.poll() is None:
                idle.kill()


def fallback():
    response, diagnostics = session(INIT, PING, port=17778, flags=("--fallback-headless",))
    assert set(response) == {1, 2} and response[2] == {}
    assert diagnostics == "[vsb] no listener at 127.0.0.1:17778, falling back to --mcp --headless"
    print("fallback exit=0 jsonrpc=2 stderr=fallback-only")


if __name__ == "__main__":
    with listener():
        persistence()
        concurrency()
    fallback()

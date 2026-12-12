"""Interactive Windows smoke test. Requires a visible desktop at 100% scaling."""
import ctypes as c
from ctypes import wintypes as w
from pbr_smoke import validation_env, validation_log
import hashlib
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time

from mcp_jobs import Client
from render_smoke import pixels

user = c.WinDLL("user32", use_last_error=True)
callback = c.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
user.EnumWindows.argtypes = (callback, w.LPARAM)
user.GetWindowThreadProcessId.argtypes = (w.HWND, c.POINTER(w.DWORD))
user.GetWindowTextW.argtypes = (w.HWND, w.LPWSTR, c.c_int)
user.IsWindowVisible.argtypes = (w.HWND,)
user.PostMessageW.argtypes = (w.HWND, w.UINT, w.WPARAM, w.LPARAM)
user.GetCursorPos.argtypes = (c.POINTER(w.POINT),)
user.ClientToScreen.argtypes = (w.HWND, c.POINTER(w.POINT))
user.SetCursorPos.argtypes = (c.c_int, c.c_int)

# Default workspace, 1280 x 720 client at 96 DPI.
PLAY, PAUSE, STEP, STOP = (592, 11), (624, 11), (656, 11), (688, 11)
VIEW, INSPECTOR, RESET_LAYOUT = (84, 12), (111, 79), (111, 238)


def find_window(process):
    deadline = time.monotonic() + 10
    while time.monotonic() < deadline and process.poll() is None:
        windows = []

        @callback
        def collect(hwnd, _):
            owner = w.DWORD()
            user.GetWindowThreadProcessId(hwnd, c.byref(owner))
            if owner.value == process.pid and user.IsWindowVisible(hwnd):
                title = c.create_unicode_buffer(100)
                user.GetWindowTextW(hwnd, title, len(title))
                if title.value == "virtualSandbox":
                    windows.append(hwnd)
            return True

        user.EnumWindows(collect, 0)
        if windows:
            return windows[0]
        time.sleep(0.05)
    raise RuntimeError("SDL editor did not open")



def exercise(hwnd, client, fixture, folder):
    assert user.GetDpiForWindow(hwnd) == 96, "Run with 100% scaling"
    call = client.call
    def state():
        return call("get_state", include_scene=True)

    def wait(predicate):
        deadline = time.monotonic() + 7
        while True:
            value = state()
            if predicate(value):
                return value
            assert time.monotonic() < deadline, value
            time.sleep(.08)

    def mouse(x, y, click=True):
        pt = w.POINT(x, y)
        assert user.ClientToScreen(hwnd, c.byref(pt))
        for message in ([512, 513, 514] if click else [512]):
            assert user.SetCursorPos(pt.x, pt.y)
            assert user.PostMessageW(hwnd, message, int(message == 513), x | (y << 16))
            time.sleep(.1)

    def drag(x, y, dx, dy):
        mouse(x, y, False)
        assert user.PostMessageW(hwnd, 513, 1, x | (y << 16))
        time.sleep(.1)
        for offset in (0.4, 0.75, 1.0):
            px, py = x + round(dx * offset), y + round(dy * offset)
            pt = w.POINT(px, py)
            assert user.ClientToScreen(hwnd, c.byref(pt))
            assert user.SetCursorPos(pt.x, pt.y)
            assert user.PostMessageW(hwnd, 512, 1, px | (py << 16))
            time.sleep(.1)
        assert user.PostMessageW(hwnd, 514, 0, (x + dx) | ((y + dy) << 16))
        time.sleep(.12)

    def duplicate():
        for key, down in [(17, True), (68, True), (68, False), (17, False)]:
            flags = 1 | (user.MapVirtualKeyW(key, 0) << 16)
            assert user.PostMessageW(hwnd, 256 if down else 257, key, flags if down else flags | 0xc0000000)
        time.sleep(.25)

    def reject():
        for tool, args in [
            ("scene_command", dict(ops=[dict(op="undo")])),
            ("reload_experiment", {}),
            ("load_experiment", dict(path=str(fixture))),
            ("set_params", {"pass":"draw_mesh","values":{"roughness":.3}}),
            ("set_camera", dict(pos=[1,2,3],target=[0,0,0])),
            ("step_and_capture", dict(frames=1, out=str(folder/"blocked.png"))),
            ("start_render_job", dict(frames=1, out=str(folder/"blocked.png"))),
        ]:
            response = call(tool, error=True, **args)
            assert response["code"] == "play_active", (tool, response)
        assert not (folder/"blocked.png").exists()

    def cycle(scene=False):
        before = state()
        mouse(*PLAY)
        wait(lambda s: s["frame"] >= 3)
        reject()
        mouse(*PAUSE)
        time.sleep(.25)
        frame = state()["frame"]
        reject()
        assert state()["frame"] == frame
        if before["experiment"] == "gltf_viewer":
            drag(300, 350, 50, 20)
            moved = state()
            assert moved["camera"] != before["camera"] and moved["frame"] == frame
        if scene:
            mouse(571 if scene == "3d" else 531,309)
            mouse(500,250,False)
            assert user.GetForegroundWindow() == hwnd, "Editor lost keyboard focus"
            time.sleep(.15)
            duplicate()
            current = state()["scene"]
            ids = {e["id"]: e["parent"] for e in current["entities"]}
            assert current["dirty"] and current["undo_depth"] == 1, current
            if scene == "3d":
                assert ids["hero_cube_copy"] == "pedestal" and ids["satellite_copy"] == "hero_cube_copy"
            else:
                assert "green_circle_copy" in ids
                drag(551, 309, 20, 0)
                changed = state()["scene"]
                assert changed["undo_depth"] == 2, changed
                copy = next(e for e in changed["entities"] if e["id"] == "green_circle_copy")
                assert abs(copy["world_pos"][0] + 20) < 1 and abs(copy["world_pos"][1]) < 1, copy
        mouse(*STEP)
        wait(lambda s: s["frame"] == frame+1)
        time.sleep(.25)
        assert state()["frame"] == frame+1
        mouse(*STOP)
        after = wait(lambda s: s["frame"] == 0)
        for key in ["camera", "passes", "scene"]:
            assert after.get(key) == before.get(key), key
        assert not call("get_gpu_timings")["validation_errors"]
        print(before["experiment"], "Edit -> Play -> Pause", frame, "-> Step", frame+1,
              "-> Stop", after["frame"], "dirty", after.get("scene",{}).get("dirty"), flush=True)

    initial = wait(lambda s: s["resolution"] != [1280,720])
    assert initial["frame"] == 0 and not initial["scene"]["dirty"]
    original = fixture.read_bytes()
    cycle(True)
    call("scene_command", ops=[
        dict(op="create", id="pivot", name="Pivot", rot=[0,0,90], scale=[2,2,1]),
        dict(op="reparent", id="green_circle", parent="pivot", keep_world=True)])
    call("scene_command", ops=[dict(op="set_metadata", id="ring", name="Second")])
    call("scene_command", ops=[dict(op="undo")])
    assert state()["scene"]["dirty"] and state()["scene"]["redo_depth"] == 1
    cycle(True)
    call("scene_command", ops=[dict(op="redo")])
    for _ in range(2):
        call("scene_command", ops=[dict(op="undo")])
    assert not state()["scene"]["dirty"] and fixture.read_bytes() == original
    busy = call("start_render_job", frames=100000, out=str(folder/"job.png"))
    mouse(*PLAY)
    assert call("get_job",job_id=busy["job_id"])["state"] == "running"
    call("cancel_job",job_id=busy["job_id"])
    capture = call("step_and_capture", frames=4, reset_sim=True, out=str(folder/"editor.png"))
    assert not capture["validation_errors"]
    for name in ("hello_sdf","mrt_smoke","gpu_sim","gltf_viewer"):
        call("load_experiment",path=f"experiments/{name}/experiment.toml")
        if name == "gltf_viewer":
            call("set_params", **{"pass":"draw_mesh","values":{"roughness":.75}})
        cycle()
    call("load_experiment", path="experiments/ecs_scene/scene.vsb.toml")
    cycle("3d")


def main():
    root = Path(__file__).resolve().parents[1]
    exe = Path(sys.argv[1]).resolve()
    fixture = root/"experiments/render_2d_smoke/scene.vsb.toml"
    env = validation_env()
    with socket.socket() as lease:
        lease.bind(("127.0.0.1",0))
        address = lease.getsockname()
    with tempfile.TemporaryDirectory(prefix="vsb playback ") as tmp:
        folder = Path(tmp)
        with (folder/"loader.log").open("w") as log, subprocess.Popen([
            exe, "--run", fixture, "--listen", f"127.0.0.1:{address[1]}", "--config-dir", folder,
            "--width","1280","--height","720","--quiet"], stdout=log, stderr=log, cwd=root,
            env=env, creationflags=subprocess.CREATE_NO_WINDOW) as app:
            cursor = w.POINT()
            user.GetCursorPos(c.byref(cursor))
            try:
                hwnd = find_window(app)
                # SDL routes keyboard events only to a foreground window.
                if user.GetForegroundWindow() != hwnd:
                    user.ShowWindow(hwnd, 6)
                    time.sleep(.12)
                    user.ShowWindow(hwnd, 9)
                    user.SetForegroundWindow(hwnd)
                time.sleep(1)
                with socket.create_connection(address, timeout=5) as sock:
                    client = Client(sock)
                    try:
                        exercise(hwnd,client,fixture,folder)
                    finally:
                        client.close()
                user.PostMessageW(hwnd,0x10,0,0)
                assert app.wait(timeout=8) == 0
            finally:
                user.SetCursorPos(cursor.x,cursor.y)
                if app.poll() is None:
                    app.kill()
                    app.wait()
        validation_log(folder/"loader.log")
        assert any("Insert instance layer" in line and "VK_LAYER_KHRONOS_validation" in line
                   for line in (folder/"loader.log").read_text().splitlines())
        width, height, expected = pixels(folder/"editor.png")
        subprocess.run([exe,"--headless","--run",fixture,"--frames","4","--width",str(width),
                        "--height",str(height),"--out",folder/"headless.png","--quiet",
                        "--report",folder/"headless.json"],cwd=root,env=env,check=True,timeout=30)
        assert pixels(folder/"headless.png") == (width,height,expected)
        digest = hashlib.sha256(b"".join(expected)).hexdigest()
        assert digest == hashlib.sha256(b"".join(pixels(folder/"headless.png")[2])).hexdigest()
        print("SHA-256 RGBA",digest)
        print(f"Validated window, identical frame 4 RGBA at {width}x{height}")

if __name__ == "__main__":
    main()

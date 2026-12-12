"""Run a PBR editor smoke test on the Windows desktop at 100% scaling."""
import ctypes as c
from ctypes import wintypes as w
import hashlib
import json
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import tempfile
import time

from editor_play import find_window, user, PLAY, STOP, VIEW, INSPECTOR, RESET_LAYOUT
from mcp_jobs import Client
from pbr_smoke import ROOT, SHOWCASE, render, validation_env, validation_log
from render_smoke import pixels


def exercise(hwnd, client, output):
    call = client.call

    def state():
        return call("get_state", include_scene=True)

    def event(x, y, message, buttons=0):
        point = w.POINT(x, y)
        assert user.ClientToScreen(hwnd, c.byref(point))
        assert user.SetCursorPos(point.x, point.y)
        assert user.PostMessageW(hwnd, message, buttons, x | (y << 16))
        time.sleep(0.14)

    def click(x, y):
        event(x, y, 512)
        event(x, y, 513, 1)
        event(x, y, 514)

    def drag(x, y, dx):
        event(x, y, 512)
        event(x, y, 513, 1)
        for offset in (8, dx // 2, dx):
            event(x + offset, y, 512, 1)
        event(x + dx, y, 514)

    def capture(name):
        path = output / f"{name}.png"
        subprocess.run(["powershell.exe", "-NoProfile", "-File", "tests/editor_capture.ps1", str(hwnd), path],
                       cwd=ROOT, check=True, creationflags=subprocess.CREATE_NO_WINDOW)
        return pixels(path)

    def shot(name):
        event(650, 27, 512)
        time.sleep(.26)
        w_, h_, rows = capture(name)
        assert not call("get_gpu_timings")["validation_errors"]
        assert (w_, h_) == (1280, 720)
        return hashlib.sha256(b"".join(row[465*4:785*4] for row in rows[228:470])).hexdigest()

    def select(row):
        click(339, 65)
        time.sleep(.28)
        for _ in range(5):
            click(310, 94 + 19 * row)
            time.sleep(.24)
            # The combo background is opaque over the scene when the popup is open.
            rows = capture("selector")[2]
            if tuple(rows[143][394*4:394*4+3]) != (41, 45, 51):
                return
        raise AssertionError("View target popup did not close")

    def final(name):
        path = output / f"{name}.png"
        result = call("step_and_capture", frames=4, reset_sim=True, out=str(path))
        assert result["frame"] == 4 and not result["validation_errors"], result
        return pixels(path)

    def window_resize(dx, dy):
        rect = w.RECT()
        assert user.GetWindowRect(hwnd, c.byref(rect))
        assert user.SetWindowPos(hwnd, 0, 0, 0, rect.right - rect.left + dx, rect.bottom - rect.top + dy, 6)
        time.sleep(.65)

    assert user.GetDpiForWindow(hwnd) == 96
    assert state()["experiment"] == "PBR Showcase"
    distinct = {"final": shot("view-final")}
    for name, row in (("shadow_map", 1), ("hdr_scene", 2), ("bloom", 6)):
        select(row)
        distinct[name] = shot(f"view-{name}")
        assert len(set(distinct.values())) == len(distinct), distinct
        window_resize(41, 37)
        window_resize(-41, -37)
        assert shot(f"resized-{name}") == distinct[name], name

    # Compare DrawImage readback while an intermediate image is selected.
    intermediate = final("readback-while-bloom")
    select(0)
    baseline = final("readback-final")
    assert baseline == intermediate
    click(431, 65)  # XZ grid
    click(475, 65)  # HUD
    assert final("readback-overlays-off") == baseline
    click(431, 65)
    click(475, 65)

    click(88, 235)  # Polished copper in the default Outliner.
    shot("inspector-before")
    old = state()["scene"]
    drag(1130, 450, 75)  # Roughness in the PBR Material grid.
    changed = state()["scene"]
    assert changed["dirty"] and changed["undo_depth"] == old["undo_depth"] + 1, changed
    modified = final("readback-roughness")
    assert modified != baseline
    call("scene_command", ops=[{"op": "undo"}])
    assert final("readback-undone") == baseline and not state()["scene"]["dirty"]
    call("scene_command", ops=[{"op": "redo"}])
    assert final("readback-redone") == modified

    click(*PLAY)
    time.sleep(.5)
    assert state()["frame"] > 2
    blocked = call("scene_command", error=True, ops=[{"op": "undo"}])
    assert blocked["code"] == "play_active", blocked
    drag(1110, 450, 45)
    assert state()["scene"]["dirty"] and state()["scene"]["undo_depth"] == 1
    click(*STOP)
    time.sleep(.4)
    assert state()["scene"] == changed and final("readback-after-stop") == modified
    call("scene_command", ops=[{"op": "undo"}])

    click(*VIEW)
    click(*INSPECTOR)
    shot("hidden-inspector")
    assert state()["resolution"][0] > baseline[0]
    click(*VIEW)
    click(*RESET_LAYOUT)  # View -> Reset Layout
    time.sleep(.7)
    assert tuple(state()["resolution"]) == baseline[:2]
    click(1122, 590)  # List
    shot("assets-list")
    click(1086, 590)  # Grid
    for _ in range(2):
        click(100, 590)  # Experiments scope, with PNG and HDR thumbnails.
        time.sleep(.4)
        click(32, 590)  # Project scope.
    click(100, 590)
    time.sleep(.9)
    click(88, 235)
    shot("pbr-grid-selected")
    click(22, 92)
    shot("pbr-environment-camera")
    rows = pixels(output / "pbr-grid-selected.png")[2]
    thumbnail = {bytes(row[4*x:4*x+3]) for row in rows[611:644] for x in range(249, 280)}
    assert len(thumbnail) > 10, "The Assets tray did not draw the image thumbnail"
    assert not state()["scene"]["dirty"]

    # A drag on a session field is one undo step and does not dirty the scene.
    def session_drag(y, key):
        before = state()
        drag(1070, y, 32)
        edited = state()
        assert edited[key] != before[key], key
        assert edited["scene"]["undo_depth"] == before["scene"]["undo_depth"] + 1
        assert not edited["scene"]["dirty"]
        call("scene_command", ops=[{"op": "undo"}])
        assert state()[key] == before[key]

    session_drag(260, "camera")
    click(960, 394)  # bloom_horizontal
    session_drag(420, "passes")
    camera = state()["camera"]
    click(866, 104)  # Orientation +Y
    aligned = state()["camera"]
    assert aligned["target"] == camera["target"] and aligned["fov"] == camera["fov"]
    assert aligned["pos"][1] > aligned["target"][1]
    assert all(aligned["pos"][i] == aligned["target"][i] for i in (0, 2))
    click(1060, 343)  # Reset Camera
    assert state()["camera"] == camera
    assert final("readback-restored") == baseline

    window_resize(-700, -320)
    click(*VIEW)
    click(*RESET_LAYOUT)
    time.sleep(.7)
    assert capture("compact")[:2] == (580, 400)
    assert min(state()["resolution"]) >= 16
    assert not call("get_gpu_timings")["validation_errors"]
    return baseline


def main():
    exe, output = map(lambda name: Path(name).resolve(), sys.argv[1:3])
    output.mkdir(parents=True, exist_ok=True)
    with socket.socket() as lease:
        lease.bind(("127.0.0.1", 0))
        address = lease.getsockname()
    with tempfile.TemporaryDirectory(prefix="vsb pbr window ", dir=output) as tmp:
        folder = Path(tmp)
        project = folder / "Showcase"
        shutil.copytree(SHOWCASE, project)
        (project / "project.vsb.toml").write_text(
            '[project]\nname="PBR Showcase"\nengine_version="0.6.0"\ndefault_experiment="scene.vsb.toml"\n',
            encoding="utf-8")
        images = project / "experiments"
        images.mkdir()
        shutil.copyfile(ROOT / "experiments/hdri_data/assets/albedo.png", images / "albedo.png")
        shutil.copyfile(ROOT / "experiments/hdri_data/assets/studio.hdr", images / "studio.hdr")
        with (output / "editor.log").open("w", encoding="utf-8") as log, subprocess.Popen([
            exe, "--project", project, "--listen", f"127.0.0.1:{address[1]}", "--config-dir", folder,
            "--width", "1280", "--height", "720", "--quiet", "--report", output / "editor.json",
        ], cwd=ROOT, env=validation_env(), stdout=log, stderr=log, creationflags=subprocess.CREATE_NO_WINDOW) as app:
            cursor = w.POINT()
            user.GetCursorPos(c.byref(cursor))
            try:
                hwnd = find_window(app)
                if user.GetForegroundWindow() != hwnd:
                    user.ShowWindow(hwnd, 6)
                    time.sleep(.12)
                    user.ShowWindow(hwnd, 9)
                    user.SetForegroundWindow(hwnd)
                time.sleep(1)
                with socket.create_connection(address, timeout=10) as connection:
                    client = Client(connection)
                    try:
                        baseline = exercise(hwnd, client, output)
                    finally:
                        client.close()
                user.PostMessageW(hwnd, 0x10, 0, 0)
                assert app.wait(timeout=10) == 0
            finally:
                user.SetCursorPos(cursor.x, cursor.y)
                if app.poll() is None:
                    app.kill()
                    app.wait()
        validation_log(output / "editor.log")
        report = json.loads((output / "editor.json").read_text(encoding="utf-8"))
        assert report["status"] == "ok" and not report["validation_errors"] and not report["shader_errors"], report
        width, height, rows = baseline
        assert rows == render(exe, output, "pbr-headless-match", project / "scene.vsb.toml", (width, height))
        print(f"PBR window/headless RGBA at {width}x{height}: {hashlib.sha256(b''.join(rows)).hexdigest()}")
        print(f"Window capture: {output / 'pbr-grid-selected.png'}")


if __name__ == "__main__":
    main()

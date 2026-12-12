"""Windows integration test for the editor views, components and job control at 96 DPI."""
import ctypes as c
from ctypes import wintypes as w
import json
from pbr_smoke import validation_env, validation_log
import hashlib
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import tempfile
import time

from editor_play import user, find_window, PLAY, STOP
from editor_interactions import interactions
from mcp_jobs import Client
from render_smoke import pixels

root = Path(__file__).resolve().parents[1]
evidence = root / "build/visibility"
evidence.mkdir(parents=True,exist_ok=True)


def exercise(hwnd, client, fixture, folder):
    call = client.call

    def mouse(x, y):
        pt = w.POINT(x, y)
        assert user.ClientToScreen(hwnd, c.byref(pt))
        for msg in [512,513,514]:
            assert user.SetCursorPos(pt.x,pt.y)
            assert user.PostMessageW(hwnd,msg,int(msg==513), x | y<<16)
            time.sleep(.15)

    def shot(name, x=570, y=310):
        time.sleep(.24)
        path = evidence / (name + ".png")
        subprocess.run(["powershell.exe", "-NoProfile", "-File", "tests/editor_capture.ps1",
                        str(hwnd),str(path)],cwd=root,check=True,creationflags=subprocess.CREATE_NO_WINDOW)
        width,height,rows = pixels(path)
        color = tuple(rows[y][4*x:4*x+4])
        print(name, width,height,color,flush=True)
        assert not call("get_gpu_timings")["validation_errors"]
        return color

    def load(path):
        assert not call("load_experiment",path=str(path))["shader_errors"]
        time.sleep(.4)

    def select(row):
        mouse(339,65)
        time.sleep(.25)
        for _ in range(3):
            mouse(320,94+19*row)
            if shot("selector",255,94)[:3] != (52,57,63):
                return
        raise AssertionError("Target combo did not close")

    def resize(delta):
        rect = w.RECT()
        assert user.GetWindowRect(hwnd,c.byref(rect))
        assert user.SetWindowPos(hwnd,0,0,0,rect.right-rect.left+delta,rect.bottom-rect.top+delta,6)
        time.sleep(.75)

    def cycle():
        mouse(*PLAY)
        time.sleep(.55)
        assert call("get_state")["frame"] > 2
        mouse(*STOP)
        time.sleep(.25)
        assert call("get_state")["frame"] == 0
        assert not call("get_gpu_timings")["validation_errors"]

    def scene():
        return call("get_state",include_scene=True)["scene"]

    def circle():
        return next(e for e in scene()["entities"] if e["id"] == "green_circle")

    assert shot("final") == (128,191,128,255)
    select(1)
    assert shot("hdr") == (170,0,0,255)
    cycle()
    resize(40)
    resize(-40)
    assert not call("reload_experiment")["shader_errors"]
    assert shot("hdr-reload") == (170,0,0,255)
    select(2)
    assert shot("ldr") == (0,191,128,255)
    cycle()
    load(fixture)
    assert shot("2d-final",666,332) == (255,128,0,255)
    select(1)
    assert shot("field",666,332) == (255,0,0,255)
    cycle()
    resize(42)
    resize(-42)
    assert not call("reload_experiment")["shader_errors"]
    assert shot("field-reload",666,332) == (255,0,0,255)
    # Readback remains final even when the selected image is the compute output.
    for label in ("intermediate","editor"):
        if label == "editor":
            select(0)
        reply = call("step_and_capture", frames=4, reset_sim=True, out=str(evidence/(label+".png")))
        assert reply["frame"] == 4 and not reply["validation_errors"]
    assert pixels(evidence/"intermediate.png") == pixels(evidence/"editor.png")
    mouse(531,309)
    original = circle()
    mouse(1261,254)
    assert "sprite2d" not in circle() and scene()["undo_depth"] == 1
    mouse(869,65)
    assert circle() == original and not scene()["dirty"]
    mouse(1261,254)
    mouse(987,115)
    shot("add-popup")
    mouse(1020,154)
    shot("added")
    assert circle()["sprite2d"]["kind"] == "quad" and scene()["undo_depth"] == 2
    mouse(869,65)
    assert "sprite2d" not in circle()
    mouse(869,65)
    assert circle() == original and not scene()["dirty"]
    print("Remove, add and undo restored the full circle component",flush=True)
    mouse(*PLAY)
    time.sleep(.4)
    mouse(1261,254)
    assert "sprite2d" not in circle()
    mouse(*STOP)
    time.sleep(.3)
    assert circle() == original and not scene()["dirty"]
    mouse(1200,708)
    time.sleep(.7)
    job = call("start_render_job",frames=100000,out=str(folder/"cancelled.png"))["job_id"]
    shot("job")
    mouse(32,590)
    info = call("get_job",job_id=job)
    print(info,flush=True)
    assert info["state"] == "cancelled" and 0 < info["completed_frames"] < info["total_frames"]
    assert not (folder/"cancelled.png").exists()
    for _ in range(4):
        mouse(340,559)
        if shot("profiler",335,559)[0] > 32:
            break
    shutil.copyfile(evidence/"editor.png",fixture.parent/"00 new texture.png")
    time.sleep(1.2)
    for _ in range(5):
        mouse(48,559)
        shot("assets")
        rows = pixels(evidence/"assets.png")[2]
        if rows[548][48*4] > 90 and any(max(row[940:1630:4]) > 140 for row in rows[622:640]):
            break
    else:
        raise AssertionError("Asset list did not appear")
    mouse(265,630)
    mouse(365,589)
    time.sleep(.3)
    shot("assigned")
    print("Assigned", circle()["sprite2d"]["texture_file"], flush=True)
    assert circle()["sprite2d"]["texture_file"] == "00 new texture.png"
    assert not call("step_and_capture",frames=3,reset_sim=True,out=str(folder/"assigned.png"))["validation_errors"]
    call("scene_command",ops=[{"op":"undo"}])
    assert circle()==original
    call("scene_command",ops=[{"op":"redo"}])
    print("Assigned", circle()["sprite2d"]["texture_file"], flush=True)
    assert circle()["sprite2d"]["texture_file"] == "00 new texture.png"
    cycle()
    # Open a new scene from the refreshed project listing while the texture edit is dirty.
    shutil.copyfile(fixture,fixture.parent/"00 another.vsb.toml")
    time.sleep(1.1)
    mouse(265,630)
    mouse(361,589)
    shot("unsaved")
    denied = call("load_experiment", path=str(fixture), error=True)
    assert "dialog" in denied["message"], denied
    assert user.PostMessageW(hwnd,256,27,0x10001)
    assert user.PostMessageW(hwnd,257,27,0xc0010001)
    time.sleep(.4)
    assert scene()["dirty"]
    call("scene_command",ops=[{"op":"undo"}])
    load(root/"experiments/gpu_sim/experiment.toml")
    select(1)
    cycle()
    resize(48)
    assert not call("reload_experiment")["shader_errors"]
    resize(-48)
    shot("trail")
    # Use a scalar storage image and exercise a live shader update.
    scalar = folder/"scalar"
    shutil.copytree(fixture.parent, scalar)
    source = scalar/"field.comp"
    manifest = scalar/"scene.vsb.toml"
    source.write_text(source.read_text().replace("0, rgba8","0, r32f").replace("vec4(value,", "vec4(0.375,"))
    manifest.write_text(manifest.read_text().replace('format = "rgba8"', 'format = "r32f"'))
    load(manifest)
    select(1)
    assert shot("r32f",600,350) == (96,96,96,255)
    cycle()
    good = source.read_text()
    source.write_text("#version 450\ninvalid shader")
    time.sleep(.65)
    assert call("get_state").get("shader_errors")
    assert shot("failed-reload",600,350) == (96,96,96,255)
    source.write_text(good.replace("0.375","0.625"))
    time.sleep(1.1)
    assert shot("r32f-hot",600,350) == (159,159,159,255)
    manifest.write_text(manifest.read_text().replace("field","scalar").replace("scalar.comp","field.comp"))
    time.sleep(.9)
    assert not call("reload_experiment")["shader_errors"]
    assert shot("fallback",600,350) != (159,159,159,255)
    load(root/"experiments/ecs_scene/scene.vsb.toml")
    select(1)
    shot("depth")
    cycle()
    load(fixture)
    (fixture.parent/"00 another.vsb.toml").unlink()
    time.sleep(1)
    interactions(hwnd, mouse, shot, call, scene, circle, fixture, evidence, root)


def main():
    root = Path(__file__).resolve().parents[1]
    exe = Path(sys.argv[1]).resolve()
    env = validation_env()
    with socket.socket() as lease:
        lease.bind(("127.0.0.1",0))
        address = lease.getsockname()
    with tempfile.TemporaryDirectory(prefix="vsb playback ") as tmp:
        folder = Path(tmp)
        project = folder/"My Project"
        shutil.copytree(root/"experiments/mrt_smoke",project)
        shutil.copyfile(root/"experiments/gltf_viewer/cube.gltf",project/"cube.gltf")
        pipeline = project/"experiment.toml"
        pipeline.write_text(pipeline.read_text().replace("../gltf_viewer/",""))
        shutil.copytree(root/"experiments/render_2d_smoke",project,dirs_exist_ok=True)
        (project/"project.vsb.toml").write_text(
            '[project]\nname="Visible"\nengine_version="0.6.0"\ndefault_experiment="experiment.toml"\n')
        fixture = project/"scene.vsb.toml"
        with (evidence/"loader.log").open("w") as log, subprocess.Popen([
            exe, "--project", project, "--listen", f"127.0.0.1:{address[1]}", "--config-dir", folder,
            "--width","1280","--height","720","--quiet","--report",evidence/"report.json","--telemetry-dir",folder/"metrics"], stdout=log, stderr=log, cwd=root,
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
        validation_log(evidence/"loader.log")
        assert any("Insert instance layer" in line and "VK_LAYER_KHRONOS_validation" in line
                   for line in (evidence/"loader.log").read_text().splitlines())

        width,height,expected = pixels(evidence/"editor.png")
        subprocess.run([exe,"--headless","--run",fixture,"--frames","4","--width",str(width),
            "--height",str(height),"--out",evidence/"headless.png","--quiet","--report",evidence/"headless.json"],
            cwd=root,env=env,check=True,timeout=30)
        assert pixels(evidence/"headless.png")== (width,height,expected)
        digest = hashlib.sha256(b"".join(expected)).hexdigest()
        assert digest == hashlib.sha256(b"".join(pixels(evidence/"headless.png")[2])).hexdigest()
        print("SHA-256 RGBA",digest)
        print(f"Frame 4 identical across final, intermediate readback and headless at {width}x{height}")
        assert json.loads((evidence/"report.json").read_text())["validation_errors"] == []
        for line in next((folder/"metrics").glob("*.jsonl")).read_text().splitlines():
            json.loads(line)

if __name__ == "__main__":
    main()

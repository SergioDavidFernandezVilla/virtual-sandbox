"""Windows, 96 DPI. Requires an interactive desktop."""
import ctypes as c
from ctypes import wintypes as w
import json
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time

from editor_play import user, find_window, PLAY, PAUSE, STEP, STOP
from mcp_jobs import Client
from neural_smoke import fixture, SOURCE
from pbr_smoke import ROOT, validation_env, validation_log
from render_smoke import pixels

OUT = ROOT / "build/phase4-neural"


def exercise(hwnd, call, manifest):
    def mouse(x,y,click=True):
        point = w.POINT(x,y)
        assert user.ClientToScreen(hwnd,c.byref(point))
        for msg in ([512,513,514] if click else [512]):
            assert user.SetCursorPos(point.x,point.y)
            assert user.PostMessageW(hwnd,msg,int(msg==513),x | (y<<16))
            time.sleep(.14)

    def wait(test, name="get_state"):
        deadline = time.monotonic()+15
        while True:
            value = call(name)
            if test(value): return value
            assert time.monotonic()<deadline, value
            time.sleep(.1)

    def shot(name,gray=False):
        mouse(651,27,False)
        time.sleep(.4)
        file = OUT/(name+".png")
        subprocess.run(["powershell.exe","-NoProfile","-File","tests/editor_capture.ps1",str(hwnd),file],
                       cwd=ROOT,check=True,creationflags=subprocess.CREATE_NO_WINDOW)
        width,height,rows = pixels(file)
        assert (width,height)==(1280,720)
        colors = [bytes(row[x:x+3]) for row in rows[150:450:16] for x in range(340*4,820*4,64)]
        assert len(set(colors)) > 8
        assert (sum(p[0]==p[1]==p[2] for p in colors)>len(colors)*.95)==gray, name
        assert not call("get_gpu_timings")["validation_errors"]

    def resize(delta):
        rect = w.RECT()
        assert user.GetWindowRect(hwnd,c.byref(rect))
        assert user.SetWindowPos(hwnd,0,0,0,rect.right-rect.left+delta,rect.bottom-rect.top+delta,6)
        time.sleep(.8)

    def view(row):
        mouse(339,65)
        time.sleep(.26)
        mouse(315,94+19*row)

    def metrics():
        result = call("get_neural_metrics")
        assert result["nan_inf_count"]==0
        return result

    def cycle(capture=False):
        initial = metrics()
        before = call("get_state",include_scene=True)
        assert initial["step"]==0 and initial["grad_norm"]==0
        mouse(*PLAY)
        live = wait(lambda m:m["step"]>10,"get_neural_metrics")
        assert call("reload_experiment",error=True)["code"]=="play_active"
        wait(lambda m:m["step"]>max(live["step"],256 if capture else 25),"get_neural_metrics")
        if capture:
            mouse(954,278)
            mouse(1200,708)
            time.sleep(.7)
            for _ in range(4):
                mouse(340,559)
                shot("editor-trained")
                rows = pixels(OUT/"editor-trained.png")[2]
                # Profiler displays VRAM and step rows across the first 100 px.
                if sum(row[x*4]>90 for row in rows[578:614] for x in range(10,100)) > 140:
                    break
            else:
                raise AssertionError("Profiler is not visible")
            view(1)
            shot("editor-field",True)
        mouse(*PAUSE)
        time.sleep(.3)
        paused = metrics()
        assert paused["loss"] < initial["loss"]*.25 and paused["step"]>live["step"]
        assert call("step_and_capture",error=True,frames=1)["code"]=="play_active"
        assert metrics()==paused
        mouse(*STEP)
        stepped = wait(lambda m:m["step"]==paused["step"]+1,"get_neural_metrics")
        assert metrics()==stepped
        if capture:
            resize(32)
            resize(-32)
            shot("paused-field",True)
        mouse(*STOP)
        wait(lambda s:s["frame"]==0)
        assert metrics()==initial,(metrics(),initial)
        after = call("get_state",include_scene=True)
        for key in ("passes","scene","camera"):
            assert after.get(key)==before.get(key)
        if capture:
            resize(40)
            resize(-40)
            shot("stopped-field",True)
            view(0)
            shot("stopped-final")
        print(json.dumps(dict(edit=initial,play=live,paused=paused,step=stepped,stop=metrics())),flush=True)

    wait(lambda s:s["resolution"]!=[1280,720])
    mouse(425,66)
    mouse(469,66)
    # Reflected learning rate uses a single CommandBus preview per drag.
    mouse(954,229)
    prior = call("get_state")["passes"]
    for msg,x in ((512,1090),(513,1090),(512,1099),(512,1108),(512,1126),(514,1126)):
        point = w.POINT(x,253)
        assert user.ClientToScreen(hwnd,c.byref(point))
        assert user.SetCursorPos(point.x,point.y)
        assert user.PostMessageW(hwnd,msg,int(msg!=514 and (msg==513 or x!=1090)),x | (253<<16))
        time.sleep(.14)

    shot("assets-grid")
    assert call("get_state")["passes"] != prior
    mouse(51,12)
    mouse(85,38)
    assert call("get_state")["passes"] == prior
    print("Grouped parameter Undo OK",flush=True)
    cycle(True)
    assert not call("load_experiment",path=str(manifest))["shader_errors"]
    time.sleep(.8)
    for _ in range(3):
        cycle()
        assert metrics()["min"]==0 and metrics()["max"]<1e-4
    print("Exact reset of 520 model words and 1000 moment words after three cycles",flush=True)
    header = manifest.parents[2]/"shaders/lib/neural_mlp.slang"
    valid = header.read_text()
    previous = metrics()
    header.write_text(valid+"\ninvalid syntax;\n")
    failed = wait(lambda s:s.get("shader_errors"))
    assert failed["shader_errors"][0]["fallback_active"] and metrics()==previous
    header.write_text(valid)
    wait(lambda s:not s.get("shader_errors"))
    assert metrics()==previous
    assert not call("get_gpu_timings")["validation_errors"]
    print("Transitive Slang hot reload, fallback and recovery OK",flush=True)


def main(exe):
    OUT.mkdir(parents=True,exist_ok=True)
    with socket.socket() as lease:
        lease.bind(("127.0.0.1",0))
        address = lease.getsockname()
    log = OUT/"window.log"
    with tempfile.TemporaryDirectory(prefix="editor neural ",dir=OUT) as temp:
        checked = fixture(temp,exe)
        command = [exe,"--run",SOURCE/"experiment.toml","--listen",f"127.0.0.1:{address[1]}",
                   "--config-dir",temp,"--width","1280","--height","720","--quiet",
                   "--telemetry-dir",OUT/"window-telemetry"]
        with log.open("w") as stream, subprocess.Popen(command,cwd=ROOT,env=validation_env(),
                stdout=stream,stderr=stream,creationflags=subprocess.CREATE_NO_WINDOW) as app:
            cursor = w.POINT()
            user.GetCursorPos(c.byref(cursor))
            try:
                hwnd = find_window(app)
                assert user.GetDpiForWindow(hwnd)==96
                if user.GetForegroundWindow() != hwnd:
                    user.ShowWindow(hwnd,6)
                    time.sleep(.12)
                    user.ShowWindow(hwnd,9)
                    user.SetForegroundWindow(hwnd)
                time.sleep(1.5)
                assert user.GetForegroundWindow() == hwnd
                with socket.create_connection(address,timeout=6) as sock:
                    client = Client(sock)
                    try:
                        exercise(hwnd,client.call,checked)
                    finally:
                        client.close()
                user.PostMessageW(hwnd,0x10,0,0)
                assert app.wait(timeout=10)==0
            finally:
                user.SetCursorPos(cursor.x,cursor.y)
                if app.poll() is None: app.kill()
    validation_log(log)
    telemetry = max((OUT/"window-telemetry").glob("*.jsonl"), key=lambda p:p.stat().st_mtime_ns)
    events = [e for e in map(json.loads,telemetry.read_text().splitlines())
              if e["event"]=="render_batch" and "neural" in e["gpu"]]
    resets = [e["gpu"]["vram"]["used_bytes"] for e in events if e["gpu"]["neural"]["step"]==0]
    print("VRAM at step zero",resets,"bytes",flush=True)
    print("Clean SyncVal",OUT/"editor-trained.png")


if __name__ == "__main__":
    main(Path(sys.argv[1]).resolve())

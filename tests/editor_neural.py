"""Exercise neural training with deterministic editor input."""
import json
from pathlib import Path
import sys
import tempfile

from neural_smoke import fixture, SOURCE
from pbr_smoke import ROOT
from rml_driver import run, wait
from render_smoke import pixels


def exercise(win, client, assets, out, neural):
    call = client.call

    def state():
        return call("get_state", include_scene=True)

    def shot(name, gray):
        path = out / (name + ".png")
        win.shot(path)
        x, y, w, h = win.node("viewport-image")["rect"]
        rows = pixels(path)[2]
        colors = {bytes(row[i*4:i*4+3]) for row in rows[y:y+h:5] for i in range(x, x+w, 5)}
        assert len(colors) > 8
        assert (sum(r == g == b for r, g, b in colors) > len(colors)*.95) == gray, name

    def resize(delta):
        win.resize(1280 + delta, 720 + delta)
        wait(lambda: win.node("status-bar")["rect"], lambda r: r[2] == 1280 + delta)

    def metrics():
        result = call("get_neural_metrics")
        assert result["nan_inf_count"]==0 and result["has_nan_inf"] is False
        return result

    def converged():
        # Debug under DOM inspection can take more than 20 seconds for 1024 steps.
        memory = []
        def ready(m):
            if m["step"] >= 256:
                memory.append(win.dom()["vram"])
            return (m["step"] >= 1024 and m["mean_eikonal_err"] < .05
                    and abs(m["mean_grad_norm"] - 1) < .05)
        wait(metrics, ready, timeout=75)
        if memory and all(memory):
            print("Neural Play VRAM bytes from step 256", min(memory), max(memory), flush=True)
            assert max(memory) - min(memory) <= 16 * 1024 * 1024

    def cycle(capture=False):
        initial = metrics()
        before = call("get_state",include_scene=True)
        assert initial["step"]==0 and initial["grad_norm"]==0
        win.click("btn-play")
        live = wait(metrics, lambda m: m["step"] > 10)
        assert call("reload_experiment", error=True)["code"] == "play_active"
        wait(metrics, lambda m: m["step"] > max(live["step"], 256 if capture else 25))
        if capture:
            assert not win.dom()["viewport"]["overlays"]
            wait(lambda: win.node("loss-sparkline")["text"], lambda s: int(s.split()[-2]) > 12)
            converged()
            panel = win.node("profiler-metrics")
            assert panel["visible"] and all(label in panel["text"] for label in
                                            ("Total", "Data MSE", "Eikonal", "Mean |grad|", "Error"))
            shot("editor-trained", False)
            win.target("field")
            shot("editor-field", True)
        win.click("btn-pause")
        wait(lambda: win.node("playback-status")["text"], lambda t: t == "Paused")
        paused = metrics()
        assert paused["loss"] < initial["loss"]*.25 and paused["step"]>live["step"]
        assert call("step_and_capture",error=True,frames=1)["code"]=="play_active"
        assert metrics()==paused
        win.click("btn-step")
        stepped = wait(metrics, lambda m: m["step"] == paused["step"] + 1)
        assert metrics()==stepped
        if capture:
            resize(32)
            resize(0)
            shot("paused-field",True)
        win.click("btn-stop")
        wait(state, lambda s:s["frame"]==0)
        assert metrics()==initial,(metrics(),initial)
        after = call("get_state",include_scene=True)
        for key in ("passes","scene","camera"):
            assert after.get(key)==before.get(key)
        if capture:
            resize(40)
            resize(0)
            shot("stopped-field",True)
            win.target("final")
            shot("stopped-final", False)
        print(json.dumps(dict(edit=initial,play=live,paused=paused,step=stepped,stop=metrics())),flush=True)

    wait(state, lambda s: s["resolution"] != [1280, 720])
    prior = state()["passes"]
    win.drag("param-optimizer-learning_rate", 25)
    assert state()["passes"] != prior and win.dom()["undo"] == 1
    win.key(ord("Z"), ctrl=True)
    assert state()["passes"] == prior
    win.drag("split-bottom", 0, -152)
    win.click("tab-profiler")
    wait(state, lambda s: s["resolution"] == win.node("viewport-image")["rect"][2:])
    cycle(True)
    result = call("set_params", **{"pass":"render", "values":{"view_mode":1}})
    assert not result["invalid"], result
    win.click("btn-play")
    converged()
    shot("editor-error",False)
    x,y,w,h = win.node("viewport-image")["rect"]
    rows = pixels(out / "editor-error.png")[2]
    # The map blanks the extrapolated margins and highlights the medial singularity.
    margin = rows[y+h//2][4*(x+8):4*(x+8)+3]
    assert w > h and all(abs(v-t) <= 2 for v,t in zip(margin,(15,19,26)))
    assert any(row[4*col] > 220 and row[4*col+1] < 120
               for row in rows[y:y+h:4] for col in range(x,x+w,4))
    win.click("btn-stop")
    wait(metrics, lambda m: m["step"]==0)
    assert not call("load_experiment",path=str(manifest))["shader_errors"]
    wait(win.dom, lambda d: Path(d["path"]) == manifest)
    for _ in range(3):
        cycle()
        assert metrics()["min"]==0 and metrics()["max"]<1e-4
    print("Exact reset of 520 model words and 1000 moment words after three cycles",flush=True)
    header = manifest.parents[2]/"shaders/lib/neural_mlp.slang"
    valid = header.read_text()
    previous = metrics()
    header.write_text(valid+"\ninvalid syntax;\n")
    failed = wait(state, lambda s:s.get("shader_errors"))
    assert failed["shader_errors"][0]["fallback_active"] and metrics()==previous
    header.write_text(valid)
    wait(state, lambda s:not s.get("shader_errors"))
    assert metrics()==previous
    assert not call("get_gpu_timings")["validation_errors"]
    print("Transitive Slang hot reload, fallback and recovery OK",flush=True)


if __name__ == "__main__":
    exe = Path(sys.argv[1]).resolve()
    out = ROOT / "build/neural-window" / exe.parent.name
    out.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory(dir=out) as temp:
        manifest = fixture(temp, exe)
        run(exe, out, "neural_sdf_train", SOURCE / "experiment.toml", exercise)

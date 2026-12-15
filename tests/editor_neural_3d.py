"""Exercise XYZ settings in Edit and the profiler during real Play sessions."""
from pathlib import Path
import shutil
import sys
import tempfile
import time

from neural_3d_smoke import ROOT, setup, train
from rml_driver import run, wait


def exercise(win, client, assets, out, neural):
    def metrics():
        m = client.call("get_neural_metrics")
        assert not m["nan_inf_count"] and not m["has_nan_inf"]
        return m

    win.drag("split-bottom", 0, -152)
    win.click("tab-profiler")
    for mode, k in ((1, 1), (2, 4), (0, 8)):
        for name, values in (("objective", {"steps_per_frame": k, "view_mode": mode}),
                             ("field", {"slice_axis": 1, "slice_pos": 0.0}),
                             ("optimizer", {"learning_rate": .00003})):
            result = client.call("set_params", **{"pass": name, "values": values})
            assert not result["invalid"], result
        wait(metrics, lambda m: m["step"] == 0)
        win.click("btn-play")
        wait(metrics, lambda m: m["step"] >= 32*k, timeout=120)
        wait(lambda: win.node("loss-sparkline")["text"], lambda s: int(s.split()[-2]) > 12)
        panel = win.node("profiler-metrics")
        assert panel["visible"] and all(label in panel["text"] for label in
                                        ("Total", "Data MSE", "Eikonal", "Mean |grad|", "Error"))
        win.click("btn-pause")
        wait(lambda: win.node("playback-status")["text"], lambda t: t == "Paused")
        m = metrics()
        assert m["step"] % k == 0 and m["mean_eikonal_err"] < .05, m
        assert not win.dom()["viewport"]["overlays"]
        win.shot(out / f"view-{mode}.png")
        print(mode, k, m, flush=True)
        win.click("btn-step")
        wait(metrics, lambda new: new["step"] == m["step"] + k)
        win.click("btn-stop")
        wait(metrics, lambda m: m["step"] == 0)
    assert not client.call("get_gpu_timings")["validation_errors"]



def surface(win, client, assets, out, neural):
    from pbr_smoke import render
    from render_smoke import pixels
    from editor_rmlui_panels import ctrl
    import tomllib

    def view():
        return win.dom()["viewport"]

    def entity():
        scene = client.call("get_state", include_scene=True)["scene"]
        return next(e["neural_sdf"] for e in scene["entities"] if e["id"] == "torus")

    def press(point, delta=None, escape=False):
        # Dispatch one ordered gesture per acknowledged inspection batch.
        end = tuple(a+b for a, b in zip(point, delta or (0, 0)))
        events = [dict(type=t, x=point[0], y=point[1]) for t in ("move", "down")]
        if delta:
            events.append(dict(type="move", x=end[0], y=end[1]))
        if escape:
            win.send(*events)
            assert view()["transform"] != before and view()["active"] >= 0
            win.send(dict(type="key", name="Escape"), dict(type="up", x=end[0], y=end[1]))
        else:
            win.send(*events, dict(type="up", x=end[0], y=end[1]))

    x,y,w,h = win.node("viewport-image")["rect"]
    assert (w,h) == (816,454) and view()["overlays"]
    press((x+374,y+188))
    assert win.dom()["selected"] != "torus"
    press((x+304,y+181))
    assert win.dom()["selected"] == "torus", win.dom()["selected"]
    # Let the status bar's moving average settle after pipeline compilation.
    time.sleep(3)
    win.shot(out / "selected-window.png")
    overlay = win.crop(out / "edit.png")
    # The two-pixel outline has a fixed UNORM color distinct from the grid.
    outline = bytes((255, 184, 71))
    edge = {(col, row) for row in range(h) for col in range(w)
            if overlay[row][4*col:4*col+3] == outline}
    assert len(edge) > 1500
    assert any(345 < col < 410 and 152 < row < 230 for col, row in edge)
    assert any(250 < col < 278 and 150 < row < 215 for col, row in edge)
    expected = render(exe, out, "reference", scene_file, (w,h))
    # Visible copper left of the hole, clear of the outline and handles.
    assert all(overlay[i][296*4:320*4] == expected[i][296*4:320*4] for i in range(170,205))
    assert any(overlay[i][:140*4] != expected[i][:140*4] for i in range(120,208))
    capture = out / "clean.png"
    client.call("step_and_capture", frames=4, reset_sim=True, out=str(capture))
    assert pixels(capture)[2] == expected
    win.click("viewport-overlays")
    assert win.crop(out / "hidden.png") == expected
    win.click("viewport-overlays")
    win.click("tab-profiler")
    win.click("btn-play")
    wait(view, lambda v: not v["overlays"])
    time.sleep(3)
    win.shot(out / "play-window.png")
    assert win.crop(out / "play.png") == expected
    win.click("btn-stop")
    wait(view, lambda v: v["overlays"])
    win.click("entity-torus")
    before = view()["transform"]
    for mode, key in enumerate("WER", 1):
        win.key(ord(key))
        wait(view, lambda v: v["tool"] == mode)
        if mode == 2:
            win.shot(out / "rotate.png")
        # Use the projected tips published by the viewport at the actual display scale.
        tx, ty = view()["points"][1]
        if mode == 2:
            tx, ty = view()["points"][2]
        point = x+round(tx), y+round(ty)
        delta = (24, 8) if mode != 2 else (14, 5)
        press(point, delta)
        after = view()["transform"]
        print("Drag", mode, before, after, flush=True)
        assert after[mode-1] != before[mode-1] and win.dom()["undo"] == 1
        ctrl(win, "Z")
        assert view()["transform"] == before and win.dom()["undo"] == 0
        ctrl(win, "Y")
        assert view()["transform"] == after and win.dom()["undo"] == 1
        ctrl(win, "Z")
        press(point, delta, True)
        assert view()["transform"] == before and win.dom()["redo"] == 1 and not win.dom()["dirty"]

    win.key(ord("W"))
    win.click("section-Transform")
    print("Inspector", win.node("neural-shadow"), win.node("pbr-roughness"), flush=True)
    win.drag("pbr-roughness", -28)
    assert entity()["roughness"] < .25
    client.call("scene_command", ops=[dict(op="set_transform", id="dielectric", pos=[.65,1.4,0.0])])
    win.shot(out / "polished.png")
    if win.center("neural-shadow")[1] >= 542:
        win.point("wheel",win.center("inspector-scroll"), delta=-6)
        wait(lambda: win.center("neural-shadow")[1], lambda y: y<542)
    win.click("neural-shadow")
    assert not entity()["cast_shadows"]
    ctrl(win, "Z")
    assert entity()["cast_shadows"]
    ctrl(win, "Y")
    assert not entity()["cast_shadows"]
    ctrl(win, "S")
    saved = tomllib.loads(scene_file.read_text())
    ring = next(e for e in saved["entity"] if e["id"] == "torus")
    assert not ring["neural_sdf"]["cast_shadows"] and ring["material"]["roughness"] < .25
    samples = []
    for _ in range(3):
        win.click("menu-file")
        win.click("file-hub")
        wait(lambda: win.dom()["hub"], bool)
        win.click("hub-search")
        ctrl(win, "A")
        for key in "PBR":
            win.key(ord(key))
        entry = next(k for k, v in win.dom()["elements"].items()
                     if k.startswith("entry-") and "neural_pbr_showcase" in v["text"])
        win.click(entry)
        win.ready()
        win.click("entity-torus")
        revision = win.dom()["revision"]
        win.click("menu-view")
        win.click("reload-ui")
        wait(lambda: win.dom()["revision"], lambda r: r > revision)
        win.ready()
        assert entity()["cast_shadows"]
        samples.append(win.dom()["vram"])
    win.click("entity-torus")
    wait(win.dom, lambda state: state["selected"] == "torus")
    win.drag("split-left", 40)
    wait(view, lambda v: v["extent"][0] < w)
    win.resize(1000, 640)
    wait(lambda: win.node("status-bar")["rect"], lambda r: r[2] == 1000)
    win.ready()
    win.resize(1280, 720)
    wait(lambda: win.node("status-bar")["rect"], lambda r: r[2] == 1280)
    win.ready()
    assert win.dom()["selected"] == "torus"
    print("Neural VRAM bytes", samples, flush=True)
    assert min(samples) > 0 and max(samples)-min(samples) < 16*1024*1024
    assert not client.call("get_gpu_timings")["validation_errors"]


if __name__ == "__main__":
    exe = Path(sys.argv[1]).resolve()
    if "--surface-only" not in sys.argv:
        output = ROOT / "build/neural-3d-window" / exe.parent.name
        output.mkdir(exist_ok=True, parents=True)
        with tempfile.TemporaryDirectory(dir=output) as temp:
            folder = setup(Path(temp))
            trained, *_ = train(exe, folder, "trained", 24576, 8)
            shutil.copyfile(trained, folder / "initial.vsbnn")
            run(exe, output, "neural_sdf_3d_train", folder / "experiment.toml", exercise)
    output = ROOT / "build/neural-pbr-window" / exe.parent.name
    output.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory(dir=output) as temp:
        for name in ("neural_pbr_showcase", "pbr_showcase"):
            shutil.copytree(ROOT / "experiments" / name, Path(temp) / name)
        scene_file = Path(temp) / "neural_pbr_showcase/scene.vsb.toml"
        run(exe, output, "neural_pbr_showcase", scene_file, surface)

"""Exercise the default editor and standalone headless executable."""
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

from rml_driver import run, wait
from pbr_smoke import ROOT, gray_png, validation_env, validation_log


def exercise(window, client, assets, output, neural):
    call = client.call
    state = lambda: call("get_state", include_scene=True)
    metrics = lambda: call("get_neural_metrics")
    window.verify_layout()
    initial = wait(state, lambda s: s["resolution"] != [1280, 720])
    assert window.node("playback-status")["text"] == "Edit"
    if not neural:
        window.shot(output / "pbr_showcase-rmlui.png")
    initial_metrics = metrics() if neural else None
    window.click("btn-play")
    wait(lambda: window.node("playback-status")["text"], lambda mode: mode == "Play")
    assert call("reload_experiment", error=True)["code"] == "play_active"
    if neural:
        live = wait(metrics, lambda m: m["step"] >= 256 and m["loss"] < initial_metrics["loss"] * .25)
        assert live["nan_inf_count"] == 0
        window.shot(output / "neural_sdf_train-rmlui-play.png")
    window.click("btn-pause")
    wait(lambda: window.node("playback-status")["text"], lambda mode: mode == "Paused")
    paused = metrics() if neural else state()
    time.sleep(.2)
    window.click("btn-step")
    if neural:
        stepped = wait(metrics, lambda m: m["step"] == paused["step"] + 1)
        assert metrics() == stepped
    else:
        stepped = wait(state, lambda s: s["frame"] == paused["frame"] + 1)
        assert state()["frame"] == stepped["frame"]
    window.click("btn-stop")
    wait(lambda: window.node("playback-status")["text"], lambda mode: mode == "Edit")
    after = wait(state, lambda s: s["frame"] == 0)
    for key in ("passes", "camera", "scene"):
        assert after.get(key) == initial.get(key), key
    if neural:
        assert metrics() == initial_metrics

    camera = state()["camera"]
    window.drag("panel-outliner", 30, 15)
    window.wheel("panel-outliner")
    assert state()["camera"] == camera, "panel drag or wheel reached camera"
    window.drag("viewport-image", 30, 15)
    orbited = wait(state, lambda s: s["camera"]["pos"] != camera["pos"])["camera"]
    window.drag("viewport-image", 18, 11, middle=True)
    panned = wait(state, lambda s: s["camera"]["target"] != orbited["target"])["camera"]
    window.wheel("viewport-image")
    wait(state, lambda s: s["camera"]["pos"] != panned["pos"])
    window.click("view-target")
    window.key(40)
    window.key(13)
    changed_target = wait(window.dom, lambda d: d["target"] != "final")["target"]
    window.click("view-target")
    window.key(38)
    window.key(13)
    wait(window.dom, lambda d: d["target"] == "final")

    before = window.node("viewport-host")["rect"]
    window.drag("split-left", 70)
    wait(lambda: window.node("viewport-host")["rect"], lambda r: r[2] < before[2])
    window.drag("split-bottom", 0, -42)
    wait(lambda: window.node("viewport-host")["rect"], lambda r: r[3] < before[3])
    window.resize(860, 540)
    wait(lambda: window.node("status-bar")["rect"], lambda r: r[2] == 860)
    wait(state, lambda s: s["resolution"] != initial["resolution"])
    window.verify_layout()
    window.resize(1280, 720)
    wait(lambda: window.node("status-bar")["rect"], lambda r: r[2] == 1280)

    rml, rcss = assets / "editor.rml", assets / "editor.rcss"
    original = rml.read_text(encoding="utf-8")
    css = rcss.read_text(encoding="utf-8")
    revision = window.dom()["revision"]
    (assets / "reload-probe.png").write_bytes(gray_png(150))
    rml.write_text(original.replace(">Outliner<", ">Outliner refreshed<").replace(
        '</section>\n    <footer', '<img src="reload-probe.png" style="width: 12dp; height: 12dp;"/></section>\n    <footer'),
        encoding="utf-8")
    rcss.write_text(css.replace("#2a303b", "#2b303d"), encoding="utf-8")

    def reload_ui():
        window.click("menu-view")
        wait(lambda: window.node("reload-ui"), lambda node: node["visible"])
        window.click("reload-ui")

    reload_ui()
    wait(window.dom, lambda d: d["revision"] == revision + 1)
    assert "Outliner refreshed" in window.node("panel-outliner")["text"]
    window.verify_layout()
    rml.write_text(original.replace('id="btn-play"', 'id="missing-play"'), encoding="utf-8")
    reload_ui()
    wait(lambda: window.node("ui-notice")["text"], lambda text: "Reload UI failed" in text)
    assert window.dom()["revision"] == revision + 1
    assert "Outliner refreshed" in window.node("panel-outliner")["text"]
    rml.write_text(original, encoding="utf-8")
    rcss.write_text(css, encoding="utf-8")
    reload_ui()
    wait(window.dom, lambda d: d["revision"] == revision + 2)
    assert not call("get_gpu_timings")["validation_errors"]
    print(f"{'Neural' if neural else 'PBR'}: playback, target {changed_target}, camera, splitters, resize, reload OK",
          flush=True)


def main(exe, output):
    output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="headless without RmlUi ", dir=output) as folder:
        folder = Path(folder)
        isolated = Path(shutil.copy2(exe, folder))
        inspection, report = folder / "inspection.json", folder / "report.json"
        env = dict(validation_env(), VSB_RML_INSPECT=str(inspection), VSB_RML_ASSETS=str(folder / "missing assets"))
        log = output / "headless-no-rmlui.log"
        with log.open("w", encoding="utf-8") as stream:
            subprocess.run([isolated, "--ui=rmlui", "--headless", "--frames", "2", "--report", report, "--quiet"],
                           cwd=folder, env=env, stdout=stream, stderr=stream, check=True, timeout=30)
        assert not inspection.exists()
        assert not json.loads(report.read_text(encoding="utf-8"))["validation_errors"]
        validation_log(log)
    run(exe, output, "pbr_showcase", ROOT / "experiments/pbr_showcase/scene.vsb.toml", exercise)
    run(exe, output, "neural_sdf_train", ROOT / "experiments/neural_sdf_train/experiment.toml", exercise)


if __name__ == "__main__":
    main(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve() if len(sys.argv) > 2 else ROOT / "build/phase5a-evidence" / Path(sys.argv[1]).resolve().parent.name)

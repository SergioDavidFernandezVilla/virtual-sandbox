"""Exercise XYZ settings in Edit and the profiler during real Play sessions."""
from pathlib import Path
import shutil
import sys
import tempfile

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


if __name__ == "__main__":
    exe = Path(sys.argv[1]).resolve()
    output = ROOT / "build/neural-3d-window" / exe.parent.name
    output.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory(dir=output) as temp:
        folder = setup(Path(temp))
        trained, *_ = train(exe, folder, "trained", 24576, 8)
        shutil.copyfile(trained, folder / "initial.vsbnn")
        run(exe, output, "neural_sdf_3d_train", folder / "experiment.toml", exercise)

"""Real GPU training, step equivalence, precision and independent surface measurements."""
from pathlib import Path
import hashlib
import json
import shutil
import subprocess
import sys
import tempfile

from neural_gpu import check
from pbr_smoke import ROOT, validation_env, validation_log

SOURCE = ROOT / "experiments/neural_sdf_3d_train"
CUBE = ROOT / "experiments/gltf_viewer/cube.gltf"


def setup(root):
    folder = root / "experiments" / SOURCE.name
    shutil.copytree(SOURCE, folder)
    shutil.copytree(ROOT / "shaders/lib", root / "shaders/lib")
    return folder


def train(exe, folder, name, steps, k, weight=.04, mesh=False, model=None, dtype="fp32"):
    manifest = folder / "experiment.toml"
    text = (SOURCE / manifest.name).read_text().replace("steps_per_frame = 1", f"steps_per_frame = {k}")
    text = text.replace("lambda_eikonal = 0.04", f"lambda_eikonal = {weight}")
    if mesh:
        shutil.copyfile(CUBE, folder / "closed cube.gltf")
        text = text.replace('target = "csg"', 'target = "gltf"\nmesh = "closed cube.gltf"')
    if model:
        text = text.replace("initial.vsbnn", model.name).replace("learning_rate = 0.003", "learning_rate = 0.0")
    manifest.write_text(text)
    output = folder / (name + ".vsbnn")
    log = folder / (name + ".log")
    report = folder / (name + ".json")
    telemetry = folder / name
    cmd = [exe, "--run", manifest, "--headless", "--width", "64", "--height", "64", "--quiet",
           "--frames", str(steps//k), "--telemetry-dir", telemetry, "--report", report,
           "--save-model", output, "--model-dtype", dtype]
    with log.open("w") as stream:
        subprocess.run(cmd, env=validation_env(), stdout=stream, stderr=stream, check=True, timeout=240)
    validation_log(log)
    result = json.loads(report.read_text())
    assert result["status"] == "ok" and not result["validation_errors"] and not result["shader_errors"]
    row, = [json.loads(line) for line in next(telemetry.glob("*.jsonl")).read_text().splitlines()
            if json.loads(line)["event"] == "render_batch"]
    m = row["gpu"]["neural"]
    assert m["steps"] == m["step"] == steps and not m["nan_inf_count"] and not m["has_nan_inf"], m
    ref = [exe.with_name("virtualSandbox_3d_reference.exe"), "audit", output]
    if mesh:
        ref.append(CUBE)
    mae, err = map(float, subprocess.check_output(ref, text=True).split())
    print(name, hashlib.sha256(output.read_bytes()).hexdigest(), "surface", mae, "independent E", err,
          json.dumps(m), flush=True)
    return output, m, mae, err


def smoke(exe, root, mode):
    if mode in ("data", "combined"):
        return check(exe, mode, root, SOURCE)
    folder = setup(root)
    if mode in ("steps", "full"):
        runs = [train(exe, folder, f"k{k}", 1024, k) for k in (1, 4, 8)]
        for path, m, *_ in runs[1:]:
            assert path.read_bytes() == runs[0][0].read_bytes() and m == runs[0][1]
    if mode == "steps":
        return
    steps = 24576 if mode == "full" else 1024
    fp, m, mae, err = train(exe, folder, "trained", steps, 8)
    same, restored, *_ = train(exe, folder, "reload", 1, 1, model=fp)
    assert same.read_bytes() == fp.read_bytes()
    for key in ("data_loss", "mean_eikonal_err", "min", "max"):
        assert m[key] == restored[key]
    half, _, hmae, herr = train(exe, folder, "half", 1, 1, model=fp, dtype="fp16")
    again, quantized, *_ = train(exe, folder, "halfReload", 1, 1, model=half, dtype="fp16")
    assert again.read_bytes() == half.read_bytes() and half.stat().st_size < fp.stat().st_size
    assert hmae-mae < .001 and herr-err < .005 and quantized["mean_eikonal_err"]-m["mean_eikonal_err"] < .005
    if mode == "full":
        control = train(exe, folder, "control", steps, 8, 0.0)
        assert mae < .01 and err < .05 and abs(m["mean_grad_norm"]-1) < .05
        assert m["mean_eikonal_err"] < min(.05, control[1]["mean_eikonal_err"])
        assert err < control[3]
        cube = train(exe, folder, "cube", steps, 8, mesh=True)
        assert cube[2] < .01 and cube[1]["loss"] < cube[1]["loss_initial"]
        assert cube[1]["mean_eikonal_err"] < .05 and cube[3] < .05


if __name__ == "__main__":
    executable = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(prefix="Neural 3D ", dir=executable.parent) as temp:
        smoke(executable, Path(temp), sys.argv[2] if len(sys.argv)>2 else "full")

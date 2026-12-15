"""Measure the same 1024 training steps after 256 warmup steps on each backend."""
import csv
import json
from pathlib import Path
import shutil
import statistics
import subprocess
import sys
import tempfile

from editor_benchmark import environment, IMAGE, WINDOW

ROOT = Path(__file__).resolve().parents[1]


def capture(exe, folder, backend, k, out):
    manifest = folder / "experiment.toml"
    text = (ROOT / "experiments" / folder.name / manifest.name).read_text()
    manifest.write_text(text.replace("steps_per_frame = 1", f"steps_per_frame = {k}"))
    window = backend == "rmlui"
    w, h = WINDOW if window else IMAGE
    prefix = out / f"{backend}-{k}"
    raw, report = prefix.with_suffix(".csv"), prefix.with_suffix(".json")
    env = dict(environment(), VSB_FRAME_CSV=str(raw))
    if window:
        env["VSB_BENCH_PLAY"] = "1"
    frames = 1280//k + (72 if window else 0)
    args = [exe, "--quiet", "--no-hot-reload", "--run", manifest, "--config-dir", folder / backend,
            "--report", report, "--width", str(w), "--height", str(h), "--frames", str(frames)]
    if not window:
        args.append("--headless")
    subprocess.run(args, check=True, env=env, timeout=180)
    result = json.loads(report.read_text())
    assert result["status"] == "ok" and not result["validation_errors"] and not result["shader_errors"]
    with raw.open() as f:
        rows = [{key: float(v) for key,v in row.items()} for row in csv.DictReader(f)]
    rows = [r for r in rows if r["play"] == window and 256 < r["step"] <= 1280]
    assert [r["step"] for r in rows] == list(range(256+k,1281,k))
    assert all((r["w"], r["h"]) == IMAGE and r["updates"] == int(window) for r in rows)
    gpu = [r["gpu"] for r in rows]
    mem = [r["vram"]/2**20 for r in rows if r["vram"]]
    fps = 1000/statistics.mean(r["cpu"] for r in rows)
    print(backend, k, round(fps*k,2), round(fps,2), round(statistics.median(gpu),3),
          round(statistics.quantiles(gpu,n=100,method="inclusive")[94],3),
          (mem[0], max(mem), mem[-1]) if mem else None, sum(r["updates"]>1 for r in rows), flush=True)


if __name__ == "__main__":
    exe = Path(sys.argv[1]).resolve()
    out = ROOT / "build/bench-3d" / exe.parent.name
    out.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory(dir=out) as temp:
        folder = Path(temp) / "experiments/neural_sdf_3d_train"
        shutil.copytree(ROOT / "experiments" / folder.name, folder)
        shutil.copytree(ROOT / "shaders/lib", Path(temp) / "shaders/lib")
        for backend in ("headless", "rmlui"):
            for k in (1,4,8):
                capture(exe, folder, backend, k, out)

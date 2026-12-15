"""Measure real redrawn frames in Edit, Play and headless on the current Vulkan adapter."""
import csv
import json
import math
from pathlib import Path
import statistics
import subprocess
import sys
import tempfile

from editor_benchmark import environment, WINDOW, IMAGE

ROOT = Path(__file__).resolve().parents[1]
SCENE = ROOT / "experiments/neural_pbr_showcase/scene.vsb.toml"


def capture(exe, out, config, mode):
    report = out / (mode + ".json")
    trace = out / (mode + ".csv")
    env = dict(environment(), VSB_FRAME_CSV=str(trace), VSB_BENCH_REDRAW="1")
    for key in ("VSB_BENCH_PLAY", "VSB_BENCH_SELECTION", "VSB_SURFACE_FP32"):
        env.pop(key, None)
    if mode == "play":
        env["VSB_BENCH_PLAY"] = "1"
    elif mode == "selected":
        env["VSB_BENCH_SELECTION"] = "torus"
    command = [exe, "--quiet", "--run", SCENE, "--width", "1280", "--height", "720", "--frames", "180" if mode == "play" else "120",
               "--no-hot-reload", "--config-dir", config, "--report", report]
    if mode == "headless":
        command.append("--headless")
    subprocess.run(command, check=True, timeout=180, env=env)
    result = json.loads(report.read_text())
    assert result["status"] == "ok" and not result["validation_errors"] and not result["shader_errors"]
    with trace.open() as f:
        rows = [{k: float(v) for k, v in row.items()} for row in csv.DictReader(f)][90 if mode == "play" else 30:]
    assert len(rows) == 90
    for row in rows:
        assert row["executed"] and row["play"] == (mode == "play")
        assert row["selected"] == (mode == "selected")
        assert min(row["neural_shadow"], row["neural_forward"]) > 0
        assert (row["w"], row["h"]) == (WINDOW if mode == "headless" else IMAGE)
        if mode != "headless":
            assert (row["width"], row["height"]) == WINDOW
        row["rest"] = row["gpu"] - row["neural_shadow"] - row["neural_forward"] - row["overlay"]
    print(mode, result["gpu"], "FPS", round(1000/statistics.mean(r["cpu"] for r in rows), 2))
    for name in ("gpu", "neural_shadow", "neural_forward", "overlay", "rest"):
        values = [r[name] for r in rows]
        print(name, "ms p50/p95", round(statistics.median(values), 3),
              round(statistics.quantiles(values, n=100, method="inclusive")[94], 3))
    print("VRAM MiB", [r["vram"]/2**20 for r in rows if r["vram"]])
    print("double updates", sum(r["updates"] > 1 for r in rows), flush=True)
    assert all(r["updates"] == int(mode != "headless") for r in rows)


def compare(reference, candidate):
    sys.path.insert(0, str(ROOT / "tests"))
    from render_smoke import pixels
    a, b = pixels(reference), pixels(candidate)
    assert a[:2] == b[:2] == WINDOW
    errors = [abs(x - y) for row, other in zip(a[2], b[2])
              for i, (x, y) in enumerate(zip(row, other)) if i % 4 != 3]
    mse = sum(x * x for x in errors) / len(errors)
    print("RGB PSNR (dB)", 10 * math.log10(255 ** 2 / mse) if mse else math.inf,
          "MAE", [statistics.mean(errors[i::3]) for i in range(3)])


if __name__ == "__main__":
    if sys.argv[1] == "--compare":
        compare(Path(sys.argv[2]), Path(sys.argv[3]))
        sys.exit(0)
    executable = Path(sys.argv[1]).resolve()
    output = ROOT / "build/bench-neural-pbr" / executable.parent.name
    output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output) as temp:
        for backend in ("headless", "editor", "selected", "play"):
            capture(executable, output, Path(temp), backend)

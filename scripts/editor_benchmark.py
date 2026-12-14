"""Compare the RmlUi editor and headless rendering with frame-level samples."""

import csv
import json
import os
from pathlib import Path
import subprocess
import tempfile

WINDOW = (1280, 720)
IMAGE = (816, 454)
SCENES = {"pbr_showcase": "scene.vsb.toml", "neural_sdf_train": "experiment.toml"}
STAGES = ("panels", "refresh", "layout", "update", "second", "geometry", "record")


def environment():
    env = os.environ.copy()
    for key in ("VK_LAYER_ENABLES", "VK_LAYER_DISABLES", "VK_LAYER_SETTINGS_PATH", "VK_INSTANCE_LAYERS",
                "VK_LOADER_DEBUG", "VK_LOADER_LAYERS_ENABLE", "VK_LOADER_LAYERS_DISABLE", "VSB_RML_INSPECT",
                "VSB_RML_INPUT", "VSB_BENCH_PLAY", "VSB_FRAME_CSV", "VSB_RML_ASSETS", "VK_LAYER_VALIDATE_SYNC", "VK_VALIDATION_VALIDATE_SYNC",
                "VK_KHRONOS_VALIDATION_VALIDATE_SYNC"):
        env.pop(key, None)
    env["SDL_WINDOWS_RAW_KEYBOARD"] = "0"
    return env


def command(exe, backend, scene, frames, config, report):
    width, height = IMAGE if backend == "headless" else WINDOW
    mode = ["--headless"] if backend == "headless" else []
    return [exe.as_posix(), *mode, "--run", f"experiments/{scene}/{SCENES[scene]}",
            "--quiet", "--no-hot-reload", "--config-dir", str(config), "--report", str(report),
            "--width", str(width), "--height", str(height), "--frames", str(frames)]


def capture(args, backend, scene, prefix):
    neural = scene == "neural_sdf_train"
    playing = neural and backend != "headless"
    count = args.warmup + args.gpu_samples + (360 if playing else 60)
    if count > 8192:
        raise ValueError("Capture exceeds the engine sample capacity")
    report = prefix.with_suffix(".json")
    raw = prefix.with_suffix(".csv")
    raw.unlink(missing_ok=True)
    with tempfile.TemporaryDirectory(dir=prefix.parent) as config:
        argv = command(args.exe, backend, scene, count, config, report)
        env = dict(environment(), VSB_FRAME_CSV=str(raw))
        if playing:
            env["VSB_BENCH_PLAY"] = "1"
        subprocess.run(argv, env=env, timeout=90, check=True)
    result = json.loads(report.read_text(encoding="utf8"))
    if result["status"] != "ok" or result["frames_rendered"] != count or result["resolution"] != list(IMAGE):
        raise RuntimeError(result)
    with raw.open(newline="") as stream:
        rows = [{k: float(v) for k, v in row.items()} for row in csv.DictReader(stream)]
    if len(rows) != count:
        raise RuntimeError(f"Incomplete trace {raw}")
    # Align neural samples by simulation step. PBR has a fixed setup allowance for viewport resize.
    start = next((i for i, row in enumerate(rows) if row["play"]), count) if playing else 60
    if neural and not playing:
        start = 0
    rows = rows[start:start + args.warmup + args.gpu_samples]
    if len(rows) != args.warmup + args.gpu_samples:
        raise RuntimeError(f"Insufficient frames after Play in {raw}")
    expected = (0, 0, -1) if backend == "headless" else (*WINDOW, 2)  # VK_PRESENT_MODE_FIFO_KHR
    for row in rows:
        if ((row["width"], row["height"], row["mode"]) != expected or (row["w"], row["h"]) != IMAGE
                or row["play"] != playing or row["gpu"] <= 0 or row["cpu"] <= 0):
            raise RuntimeError(f"Unexpected frame in {raw}: {row}")
    if neural and any(row["step"] != index for index, row in enumerate(rows, 1)):
        raise RuntimeError(f"Unexpected training step in {raw}")
    if backend == "rmlui" and any(row["updates"] < 1 for row in rows):
        raise RuntimeError(f"Missing RmlUi instrumentation in {raw}")
    if backend == "rmlui" and any(row["updates"] != 1 for row in rows[args.warmup:]):
        raise RuntimeError(f"Unexpected steady-state DOM updates in {raw}")
    return rows[args.warmup:]


def summarize(rows, stats):
    result = {"fps": len(rows) * 1000 / sum(row["cpu"] for row in rows),
              "graph_frames": int(sum(row["executed"] for row in rows)),
              "double_updates": sum(row["updates"] > 1 for row in rows)}
    for key in ("cpu", "draw", "gpu", "slot", "acquire", "submit", "present", "wait", *STAGES):
        result[key] = stats([row[key] for row in rows])
    result["wait_fraction"] = sum(row["wait"] for row in rows) / sum(row["cpu"] for row in rows)
    result["ui_scopes"] = stats([sum(row[key] for key in STAGES) for row in rows])
    for key in ("rss", "vram", "graph"):
        values = [row[key] for row in rows if row[key]]
        result[key] = stats(values) if values else None
    return result


def tables(results):
    def pair(key):
        value = data[key]
        return f"{value['p50']:.3f}/{value['p95']:.3f}" if value else "—"

    def memory(key):
        return str(round(data[key]["median"] / 2**20)) if data[key] else "—"

    frames = ["| Scene | Mode | FPS | CPU ms | GPU ms | VRAM MiB | RSS MiB |", "|---|---|---:|---:|---:|---:|---:|"]
    waits = ["| Scene | Mode | Graph frames | Graph ms | Acquire ms | Present ms | Wait ms | Wait / CPU |",
             "|---|---|---:|---:|---:|---:|---:|---:|"]
    ui = ["| Scene | Panels | DOM | Layout | Update | Update 2 | Geometry | Vulkan | Sum | Double updates |",
          "|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|"]
    for scene, modes in results.items():
        for mode, data in modes.items():
            prefix = f"| {scene} | {mode} |"
            frames.append(f"{prefix} {data['fps']:.1f} | {pair('cpu')} | {pair('gpu')} | "
                          f"{memory('vram')} | {memory('rss')} |")
            waits.append(f"{prefix} {data['graph_frames']} | {pair('graph')} | {pair('acquire')} | "
                         f"{pair('present')} | {pair('wait')} | {data['wait_fraction']:.1%} |")
            if mode == "rmlui":
                ui.append(f"| {scene} | " + " | ".join(map(pair, STAGES)) +
                          f" | {pair('ui_scopes')} | {data['double_updates']} |")
    return "\n\n".join("\n".join(table) for table in (frames, waits, ui)) + "\n"


def benchmark_editor(args, output, stats):
    folder = output / args.exe.parent.name
    folder.mkdir(exist_ok=True)
    results = {}
    for scene in SCENES:
        rows = {key: [] for key in ("rmlui", "headless")}
        for repeat in range(args.repeats):
            for backend in (reversed(rows) if repeat % 2 else rows):
                prefix = folder / f"{scene}-{backend}-{repeat}"
                measured = capture(args, backend, scene, prefix)
                rows[backend].extend(measured)
                print(prefix, summarize(measured, stats)["fps"], flush=True)
        results[scene] = {key: summarize(values, stats) for key, values in rows.items()}
    summary = dict(exe=args.exe.as_posix(), warmup=args.warmup, samples=args.gpu_samples,
                   repeats=args.repeats, results=results)
    (folder / "summary.json").write_text(json.dumps(summary, indent=2), encoding="utf8")
    (folder / "tables.md").write_text(tables(results), encoding="utf8")
    print(tables(results))

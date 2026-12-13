"""Compare windowed editors and headless rendering with frame-level samples."""

import csv
import ctypes
from ctypes import wintypes
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

WINDOW = (1280, 720)
IMAGE = (816, 454)
SCENES = {"pbr_showcase": "scene.vsb.toml", "neural_sdf_train": "experiment.toml"}
STAGES = ("panels", "refresh", "layout", "update", "second", "geometry", "record")


def environment():
    env = os.environ.copy()
    for key in ("VK_LAYER_ENABLES", "VK_LAYER_DISABLES", "VK_LAYER_SETTINGS_PATH", "VK_INSTANCE_LAYERS",
                "VK_LOADER_DEBUG", "VK_LOADER_LAYERS_ENABLE", "VK_LOADER_LAYERS_DISABLE", "VSB_RML_INSPECT",
                "VSB_FRAME_CSV", "VSB_RML_ASSETS", "VK_LAYER_VALIDATE_SYNC", "VK_VALIDATION_VALIDATE_SYNC",
                "VK_KHRONOS_VALIDATION_VALIDATE_SYNC"):
        env.pop(key, None)
    env["SDL_WINDOWS_RAW_KEYBOARD"] = "0"
    return env


def play(process, backend):
    # Use the same 96 DPI Win32 controls as the window regression suite.
    from editor_play import find_window, user, PLAY
    hwnd = find_window(process)
    if user.GetDpiForWindow(hwnd) != 96:
        raise RuntimeError("Expected a 96 DPI desktop")
    # Wait for SDL to pump messages after loading, then let the viewport settle.
    user.SendMessageTimeoutW.argtypes = (wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM,
                                         wintypes.UINT, wintypes.UINT, ctypes.c_void_p)
    time.sleep(.4)
    if not user.SendMessageTimeoutW(hwnd, 0, 0, 0, 0, 30000, None):
        raise RuntimeError("Editor did not respond")
    time.sleep(.8)
    x, y = PLAY if backend == "imgui" else (529, 25)
    point = wintypes.POINT(x, y)
    old = wintypes.POINT()
    user.GetCursorPos(ctypes.byref(old))
    try:
        if not user.ClientToScreen(hwnd, ctypes.byref(point)):
            raise RuntimeError("Could not locate Play")
        for msg in (512, 513, 514):
            user.SetCursorPos(point.x, point.y)
            if not user.PostMessageW(hwnd, msg, int(msg == 513), x | (y << 16)):
                raise RuntimeError("Could not click Play")
            time.sleep(.12)
    finally:
        user.SetCursorPos(old.x, old.y)


def command(exe, backend, scene, frames, config, report):
    width, height = IMAGE if backend == "headless" else WINDOW
    mode = "--headless" if backend == "headless" else f"--ui={backend}"
    return [exe.as_posix(), mode, "--run", f"experiments/{scene}/{SCENES[scene]}",
            "--quiet", "--no-hot-reload", "--config-dir", str(config), "--report", str(report),
            "--width", str(width), "--height", str(height), "--frames", str(frames)]


def layout(exe, folder):
    # Generate a native ImGui layout and change only the two fixed dock dimensions.
    with tempfile.TemporaryDirectory(dir=folder) as config:
        args = command(exe, "imgui", "pbr_showcase", 40, config, folder / "layout.json")
        subprocess.run(args, env=environment(), check=True, timeout=60)
        ini = (Path(config) / "standalone_layout.ini").read_text(encoding="utf8")
        return ini.replace("SizeRef=348,568", "SizeRef=229,568").replace("SizeRef=1280,150", "SizeRef=1280,152")


def capture(args, backend, scene, prefix, ini):
    neural = scene == "neural_sdf_train"
    playing = neural and backend != "headless"
    count = args.warmup + args.gpu_samples + (360 if playing else 60)
    if count > 8192:
        raise ValueError("Capture exceeds the engine sample capacity")
    report = prefix.with_suffix(".json")
    raw = prefix.with_suffix(".csv")
    raw.unlink(missing_ok=True)
    with tempfile.TemporaryDirectory(dir=prefix.parent) as config:
        if backend == "imgui":
            (Path(config) / "standalone_layout.ini").write_text(ini, encoding="utf8")
        argv = command(args.exe, backend, scene, count, config, report)
        with subprocess.Popen(argv, env=dict(environment(), VSB_FRAME_CSV=str(raw))) as process:
            try:
                if playing:
                    play(process, backend)
                if process.wait(timeout=90):
                    raise RuntimeError(f"Failed run {prefix}")
            finally:
                if process.poll() is None:
                    process.kill()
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


def compare(args, output, stats):
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tests"))
    folder = output / args.exe.parent.name
    folder.mkdir(exist_ok=True)
    ini = layout(args.exe, folder)
    results = {}
    for scene in SCENES:
        rows = {key: [] for key in ("imgui", "rmlui", "headless")}
        for repeat in range(args.repeats):
            for backend in (reversed(rows) if repeat % 2 else rows):
                prefix = folder / f"{scene}-{backend}-{repeat}"
                measured = capture(args, backend, scene, prefix, ini)
                rows[backend].extend(measured)
                print(prefix, summarize(measured, stats)["fps"], flush=True)
        results[scene] = {key: summarize(values, stats) for key, values in rows.items()}
    summary = dict(exe=args.exe.as_posix(), warmup=args.warmup, samples=args.gpu_samples,
                   repeats=args.repeats, results=results)
    (folder / "summary.json").write_text(json.dumps(summary, indent=2), encoding="utf8")
    (folder / "tables.md").write_text(tables(results), encoding="utf8")
    print(tables(results))

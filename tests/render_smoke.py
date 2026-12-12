"""Run the headless demos with Vulkan validation and check MRT and 2D pixels."""

import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zlib


def paeth(left, above, diagonal):
    estimate = left + above - diagonal
    return min((left, above, diagonal), key=lambda value: abs(estimate - value))


def pixels(path):
    with path.open("rb") as image:
        assert image.read(8) == b"\x89PNG\r\n\x1a\n", "Invalid PNG signature"
        blocks = []
        while True:
            length, kind = struct.unpack(">I4s", image.read(8))
            data = image.read(length)
            crc = struct.unpack(">I", image.read(4))[0]
            assert zlib.crc32(data, zlib.crc32(kind)) == crc, f"Invalid {kind!r} CRC"
            if kind == b"IHDR":
                width, height, depth, color, compression, filtering, interlace = struct.unpack(">IIBBBBB", data)
                assert (depth, color, compression, filtering, interlace) == (8, 6, 0, 0, 0)
            elif kind == b"IDAT":
                blocks.append(data)
            elif kind == b"IEND":
                break
    raw = zlib.decompress(b"".join(blocks))
    stride = width * 4
    assert len(raw) == height * (stride + 1)
    above = bytearray(stride)
    rows = []
    for start in range(0, len(raw), stride + 1):
        method = raw[start]
        row = bytearray(raw[start + 1:start + 1 + stride])
        assert method <= 4
        if method:
            for i in range(stride):
                left = row[i - 4] if i >= 4 else 0
                diagonal = above[i - 4] if i >= 4 else 0
                if method == 1:
                    predictor = left
                elif method == 2:
                    predictor = above[i]
                elif method == 3:
                    predictor = (left + above[i]) // 2
                else:
                    predictor = paeth(left, above[i], diagonal)
                row[i] = (row[i] + predictor) & 255
        rows.append(row)
        above = row
    return width, height, rows


def render(executable, root, output, name, frames, manifest=None):
    image = output / f"{name}.png"
    report_path = output / f"{name}.json"
    command = [str(executable), "--headless", "--frames", str(frames), "--width", "320", "--height", "180",
               "--out", image.name, "--report", report_path.name, "--quiet"]
    if name != "default":
        command += ["--run", str(manifest or root / "experiments" / name / "experiment.toml")]
    env = dict(os.environ, VK_LOADER_DEBUG="layer")
    completed = subprocess.run(command, cwd=output, capture_output=True, text=True, timeout=30, env=env)
    report = json.loads(report_path.read_text(encoding="utf-8")) if report_path.exists() else {}
    assert completed.returncode == 0, (name, completed.stderr, report)
    assert any("Insert instance layer" in line and "VK_LAYER_KHRONOS_validation" in line
               for line in completed.stderr.splitlines()), completed.stderr
    assert report["status"] == "ok" and report["frames_rendered"] == frames, report
    assert report["validation_errors"] == [] and report.get("shader_errors", []) == [], report
    width, height, rows = pixels(image)
    if name != "default":
        first = rows[0][:4]
        assert any(row[x:x + 4] != first for row in rows for x in range(0, width * 4, 4)), name
    if name == "mrt_smoke":
        center = tuple(rows[height // 2][width // 2 * 4:width // 2 * 4 + 4])
        assert all(abs(actual - expected) <= 1 for actual, expected in zip(center, (128, 191, 128, 255))), center
        assert rows[0][:4] == bytes((0, 0, 0, 255)), rows[0][:4]
        print(f"{name} center RGBA = {center}; passes = {[p['name'] for p in report['passes']]}")
    print(f"{name}: {frames} frames, valid PNG, no shader or validation errors", flush=True)
    return rows


def render_2d(executable, root, output):
    manifest = root / "experiments" / "render_2d_smoke" / "scene.vsb.toml"
    points = {
        "load_stamp": (2, 2, (0, 0, 128, 255)),
        "transparent": (10, 10, (0, 0, 0, 0)),
        "translucent_center": (15, 40, (128, 0, 0, 128)),
        "analytic_edge": (23, 40, (64, 0, 0, 64)),
        "blue_field": (45, 35, (0, 0, 255, 255)),
        "red_layer": (70, 90, (128, 0, 128, 255)),
        "overlap": (110, 90, (64, 128, 64, 255)),
        "green_layer": (141, 90, (0, 128, 128, 255)),
        "ring_hole": (225, 90, (255, 128, 0, 255)),
        "ring": (247, 90, (0, 255, 0, 255)),
        "line": (209, 130, (0, 255, 0, 255)),
        "textured_quad": (303, 40, (255, 0, 0, 255)),
    }

    def compare(rows, checks):
        measurements = {}
        for label, (x, y, expected) in checks.items():
            actual = tuple(rows[y][x * 4:x * 4 + 4])
            assert all(abs(a - e) <= 2 for a, e in zip(actual, expected)), (label, (x, y), actual, expected)
            measurements[label] = actual
        return measurements

    for frames in (1, 2, 3, 4):
        rows = render(executable, root, output, "render_2d_smoke", frames, manifest)
        expected = (255, 128, 0, 255) if frames % 2 == 0 else (0, 0, 255, 255)
        readings = compare(rows, dict(points, frame_marker=(260, 35, expected)))
        print(f"render_2d_smoke after frame {frames}: {readings}", flush=True)

    # CLEAR on the same 2D pass must replace the compute stamp before blending.
    clear_scene = output / "clear.vsb.toml"
    text = manifest.read_text(encoding="utf-8")
    clear_scene.write_text(text.replace('inputs = ["field"]', 'inputs = ["field"]\nclear_color = [0, 0, 0, 0]')
                           .replace('shader = "field.comp"', 'shader = "clear.comp"'), encoding="utf-8")
    (output / "clear.comp").write_bytes((manifest.parent / "field.comp").read_bytes())
    cleared = render(executable, root, output, "render_2d_clear", 3, clear_scene)
    compare(cleared, dict(points, load_stamp=(2, 2, (0, 0, 0, 0))))

    zoomed_scene = output / "zoomed.vsb.toml"
    zoomed_scene.write_text(text.replace('pos = [0, 0]\nzoom = 1.0', 'pos = [8, 4]\nzoom = 2.0')
                            .replace('shader = "field.comp"', 'shader = "clear.comp"'), encoding="utf-8")
    zoomed = render(executable, root, output, "render_2d_zoomed", 3, zoomed_scene)
    readings = compare(zoomed, {"zoomed_ring_center": (274, 98, (255, 128, 0, 255)),
                                "zoomed_ring_stroke": (274, 50, (0, 255, 0, 255))})
    print(f"render_2d_zoomed: {readings}", flush=True)


if __name__ == "__main__":
    executable = Path(sys.argv[1]).resolve()
    root = Path(__file__).resolve().parents[1]
    with tempfile.TemporaryDirectory(prefix="vsb render smoke ") as directory:
        for name, frames in [("default", 3), ("hello_sdf", 5), ("gpu_sim", 20), ("gltf_viewer", 3), ("mrt_smoke", 3),
                             ("hdri_data", 3), ("sdf_showcase", 3)]:
            render(executable, root, Path(directory), name, frames)
        render(executable, root, Path(directory), "ecs_showcase", 4, root / "experiments/ecs_scene/scene.vsb.toml")
        render_2d(executable, root, Path(directory))

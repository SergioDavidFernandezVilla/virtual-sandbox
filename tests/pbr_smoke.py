"""Render the forward PBR fixture and record repeatable pixel and SyncVal evidence."""
import base64
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import struct
import zlib

from render_smoke import pixels

ROOT = Path(__file__).resolve().parents[1]
SHOWCASE = ROOT / "experiments/pbr_showcase"
VALIDATION_SETTINGS = (
    "VK_LAYER_ENABLES", "VK_LAYER_DISABLES", "VK_LAYER_SETTINGS_PATH", "VK_INSTANCE_LAYERS",
    "VK_LOADER_LAYERS_ENABLE", "VK_LOADER_LAYERS_DISABLE", "VK_LAYER_VALIDATE_SYNC",
    "VK_VALIDATION_VALIDATE_SYNC", "VK_KHRONOS_VALIDATION_VALIDATE_SYNC",
)


def validation_env():
    env = dict(os.environ, VK_LOADER_DEBUG="layer", SDL_WINDOWS_RAW_KEYBOARD="0")
    for variable in VALIDATION_SETTINGS:
        env.pop(variable, None)
    return env


def validation_log(path):
    lines = path.read_text(encoding="utf-8", errors="replace")
    assert re.search(r'Insert instance layer.*VK_LAYER_KHRONOS_validation', lines), path
    assert not re.search(r"SYNC-HAZARD|VUID-|VALIDATION-SETTINGS|VK_LAYER_LUNARG_override|deprecated.*enables",
                         lines, re.IGNORECASE), path


def render(executable, destination, name, scene, size, frames=4, telemetry=False):
    image = destination / f"{name}.png"
    report = image.with_suffix(".json")
    log = image.with_suffix(".log")
    command = [executable, "--headless", "--frames", str(frames), "--width", str(size[0]), "--height", str(size[1]),
               "--report", report.name, "--out", image.name, "--quiet"]
    if scene:
        command += ["--run", scene]
    if telemetry:
        command += ["--telemetry-dir", "telemetry"]
    with log.open("w", encoding="utf-8") as output:
        subprocess.run(command, env=validation_env(), cwd=destination, stdout=output, stderr=output, check=True, timeout=45)
    validation_log(log)
    result = json.loads(report.read_text(encoding="utf-8"))
    assert result["status"] == "ok" and not result["validation_errors"] and not result.get("shader_errors"), result
    assert result["frames_rendered"] == frames
    rendered = pixels(image)
    assert rendered[:2] == size and (scene is None or any(row != rendered[2][0] for row in rendered[2][1:])), name
    return rendered[2]


def gray_png(gray):
    def chunk(tag, value):
        return struct.pack(">I", len(value)) + tag + value + struct.pack(">I", zlib.crc32(tag + value))
    return (bytes.fromhex("89504e470d0a1a0a") +
            chunk(b"IHDR", struct.pack(">IIBBBBB", 1, 1, 8, 6, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(bytes((0, gray, gray, gray, 255)))) + chunk(b"IEND", b""))


def variants(executable, destination, baseline):
    original = (SHOWCASE / "scene.vsb.toml").read_text(encoding="utf-8")
    with tempfile.TemporaryDirectory(prefix="vsb pbr ", dir=destination) as temp:
        fixtures = Path(temp)
        for source in SHOWCASE.iterdir():
            if source.is_file():
                shutil.copyfile(source, fixtures / source.name)
        def variant(name, content, size=(1280, 720)):
            scene = fixtures / f"{name}.vsb.toml"
            scene.write_text(content, encoding="utf-8")
            return render(executable, destination, name, scene, size)
        # Keep sun orientation and contribution constant when comparing shadows.
        lit = variant("receiver-without-shadow", original.replace("casts_shadow = true", "casts_shadow = false"))
        rough = variant("copper-as-rough-dielectric", original.replace("metallic = 1.0, roughness = 0.16",
                                                                       "metallic = 0.0, roughness = 0.72"))
        dark = variant("without-bloom", original.replace("bloom_intensity = 0.22", "bloom_intensity = 0.0"))
        shutil.copyfile(ROOT / "experiments/hdri_data/assets/studio.hdr", fixtures / "studio.hdr")
        hdr = variant("hdr-environment-odd", original.replace('mode = "procedural"', 'mode = "hdr"\nhdr = "studio.hdr"'),
                      (321, 179))
        small = variant("procedural-small", original, (17, 19))
        assert hdr and small
        sphere = fixtures / "sphere.gltf"
        model = json.loads(sphere.read_text(encoding="utf-8"))
        normal = {"index": 0}
        image_uri = "data:image/png;base64," + base64.b64encode(gray_png(128)).decode()
        model["images"] = [{"uri": image_uri}]
        model["samplers"] = [{"minFilter": 9987, "magFilter": 9729, "wrapS": 33648, "wrapT": 33071}]
        model["textures"] = [{"sampler": 0, "source": 0}]
        model["meshes"][0]["primitives"][0]["material"] = 0
        model["materials"] = [{"normalTexture": normal}]
        sphere.write_text(json.dumps(model), encoding="utf-8")
        # The showcase fixture has degenerate normal UVs and no TANGENT.
        neutral = variant("degenerate-normal-map", original)
        assert neutral == baseline, "Degenerate normal derivatives changed the surface"
        model["materials"] = [{"pbrMetallicRoughness": {"baseColorTexture": normal,
                               "metallicRoughnessTexture": normal}, "normalTexture": normal,
                               "occlusionTexture": normal, "emissiveTexture": normal}]
        sphere.write_text(json.dumps(model), encoding="utf-8")
        all_maps = variant("material-maps", original)
        assert all_maps != baseline, "Five material maps had no effect"


    def pixel(rows, x, y):
        return tuple(rows[y][x * 4:x * 4 + 4])

    def rgb(rows, x, y):
        return sum(pixel(rows, x, y)[:3])

    # Choose the strongest halo pixel in a ring outside the emissive silhouette.
    halo = max(((x, y) for y in range(402, 485) for x in range(494, 582)
                if (x - 537)**2 + (y - 445)**2 > 35**2),
               key=lambda point: rgb(baseline, *point) - rgb(dark, *point))
    receiver = (928, 445)
    copper = (505, 284)
    assert rgb(lit, *receiver) - rgb(baseline, *receiver) > 60
    assert rgb(baseline, *halo) - rgb(dark, *halo) > 10
    assert sum(abs(a - b) for a, b in zip(pixel(baseline, *copper), pixel(rough, *copper))) > 42
    return {
        "receiver": {"xy": receiver, "shadow": pixel(baseline, *receiver), "lit": pixel(lit, *receiver)},
        "surface": {"xy": copper, "polished_metal": pixel(baseline, *copper),
                    "rough_dielectric": pixel(rough, *copper)},
        "emissive_halo": {"xy": halo, "bloom_on": pixel(baseline, *halo), "bloom_off": pixel(dark, *halo)},
    }


def main():
    executable = Path(sys.argv[1]).resolve()
    destination = Path(sys.argv[2]).resolve()
    destination.mkdir(parents=True, exist_ok=True)
    scene = SHOWCASE / "scene.vsb.toml"
    baseline = render(executable, destination, "pbr_showcase", scene, (1280, 720), telemetry=True)
    retry = render(executable, destination, "pbr_repeat", scene, (1280, 720))
    assert baseline == retry, "PBR render is nondeterministic"
    measurements = variants(executable, destination, baseline)
    measurements["sha256_rgba"] = hashlib.sha256(b"".join(baseline)).hexdigest()
    scene_filenames = {"ecs_scene": "scene.vsb.toml", "render_2d_smoke": "scene.vsb.toml"}
    previous = ("ecs_scene", "gltf_viewer", "gpu_sim", "hdri_data", "hello_sdf", "mrt_smoke",
                "render_2d_smoke", "sdf_showcase")
    for name in (None, *previous):
        scene = ROOT / "experiments" / name / scene_filenames.get(name, "experiment.toml") if name else None
        render(executable, destination, name or "default", scene, (320, 180))
    telemetry = sorted((destination / "telemetry").glob("*.jsonl"), key=lambda path: path.stat().st_mtime)[-1]
    for line in telemetry.read_text(encoding="utf-8").splitlines():
        event = json.loads(line)
        # A render-batch event carries measured GPU times rather than setup spans.
        if '"passes_ms"' in line:
            measurements["telemetry"] = event
    assert "telemetry" in measurements
    for name in ("shadow_map", "pbr_hdr", "bloom", "tonemap"):
        assert f'"{name}"' in json.dumps(measurements["telemetry"])
    (destination / "measurements.json").write_text(json.dumps(measurements, indent=2), encoding="utf-8")
    print(json.dumps(measurements, indent=2))
    print("SyncVal clean in showcase, variants, baseline and all eight previous experiments")


if __name__ == "__main__":
    main()

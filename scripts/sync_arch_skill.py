"""Synchronize the directory map in the engine's architecture skill."""

import argparse
from collections import Counter
import os
from pathlib import Path
import re
import sys
from uuid import uuid4


ROOT = Path(__file__).resolve().parent.parent
SKILL = ROOT / ".agents/skills/vsb-architecture/SKILL.md"
MARKERS = re.compile(rb"^<!-- AUTO-ARCH:(START|END) -->\r?$", re.MULTILINE)
EXCLUDED = {
    ".git", "build", ".vsb_cache", ".vs", "out", "node_modules", "__pycache__",
    ".vsb", ".cache", ".idea", ".vscode", ".codex", ".cursor",
}
TEMP_PREFIX = ".sync-arch-"
DESCRIPTIONS = {
    ".": "Engine configuration, documentation, and license.",
    ".agents": "Agent instructions.",
    ".agents/skills": "Repository skills.",
    ".agents/skills/vsb-architecture": "Engine architecture map.",
    "assets": "Editor assets.",
    "assets/ui": "Declarative editor UI assets.",
    "assets/ui/rml": "Experimental editor shell and stylesheet.",
    "assets/ui/rml/fonts": "IBM Plex fonts and distribution license.",
    "cmake": "Pinned dependencies, embedded templates, and integration units.",
    "docs": "Architecture and benchmarks.",
    "experiments": "Manifests, shaders, and declarative resources.",
    "experiments/ecs_scene": "Hierarchical ECS scene, lighting, and graphics pipeline.",
    "experiments/gltf_viewer": "Scene and shaders for the glTF viewer.",
    "experiments/gpu_sim": "GPU particle simulation.",
    "experiments/hdri_data": "HDR texture and binary buffer example.",
    "experiments/hdri_data/assets": "HDR experiment textures and data.",
    "experiments/hello_sdf": "Minimal SDF ray marching example.",
    "experiments/neural_sdf_train": "GPU training, Adam, signed distance field and isolines.",
    "shaders": "Shared shader sources.",
    "shaders/lib": "Differentiable Slang neural network primitives.",
    "experiments/pbr_showcase": "Forward glTF PBR, directional shadows, IBL, bloom, and ACES.",
    "experiments/render_2d_smoke": "Compute heatmap and blended instanced SDF regression scene.",
    "experiments/sdf_showcase": "SDF scene with finishing effects and post-processing.",
    "scripts": "Repository automation.",
    "src": "Entry point and C++20 engine modules.",
    "src/control": "MCP protocol, local transports, and command queue.",
    "src/core": "CLI, reverse-Z camera, reports, and shared utilities.",
    "src/editor": "Project Hub, ImGui Workspace, RmlUi shell, and project operations.",
    "src/rhi": "Vulkan resources, frame synchronization, UI presentation and readback.",
    "src/scene": "ECS, hierarchy, TOML serialization, picking, and command history.",
    "src/sandbox": "Manifests, passes, reflection, simulation, and asset loading.",
    "tests": "Editor, scene, and MCP transport tests.",
}
SHADERS = {".comp", ".vert", ".frag", ".glsl", ".slang", ".hlsl", ".geom", ".tesc", ".tese"}


def file_counts(files):
    counts = Counter()
    for name in files:
        if name.startswith(TEMP_PREFIX) and name.endswith(".tmp"):
            continue
        suffix = Path(name).suffix.lower()
        if suffix in {".c", ".cpp", ".h", ".hpp"}:
            counts["cpp/hpp"] += 1
        elif suffix in SHADERS:
            counts["shaders"] += 1
        else:
            counts["other"] += 1
    return ", ".join(f"{counts[kind]} {kind}" for kind in ("cpp/hpp", "shaders", "other")
                     if counts[kind]) or "0 files"


def raise_scan_error(error):
    raise error


def directory_tree():
    for directory, children, files in os.walk(ROOT, onerror=raise_scan_error):
        path = Path(directory)
        children[:] = sorted(name for name in children if name not in EXCLUDED
                             and not name.startswith("cmake-build-")
                             and not (path / name).is_symlink()
                             and (path / name).resolve() == path / name)
        relative = path.relative_to(ROOT)
        label = path.name.translate({10: r"\n", 13: r"\r", 9: r"\t"}) if relative.parts else "."
        description = DESCRIPTIONS.get(relative.as_posix(), "TODO: describe this module")
        yield f"{'  ' * len(relative.parts)}{label}/ — {file_counts(files)} — {description}"


def updated_skill(original):
    markers = list(MARKERS.finditer(original))
    if [marker[1] for marker in markers] != [b"START", b"END"]:
        raise ValueError("Expected one ordered pair of AUTO-ARCH markers.")
    start, end = markers
    newline = b"\r\n" if start[0].endswith(b"\r") else b"\n"
    body = ["", "## Repository tree", "", *("    " + line for line in directory_tree()), ""]
    generated = newline.join(line.encode("utf-8") for line in body) + newline
    return original[:start.end() + 1] + generated + original[end.start():]


def write_skill(contents):
    path = SKILL.with_name(f"{TEMP_PREFIX}{uuid4().hex}.tmp")
    output = path.open("xb")
    try:
        with output:
            output.write(contents)
        path.replace(SKILL)
    finally:
        path.unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="Check the map without writing it.")
    args = parser.parse_args()
    try:
        original = SKILL.read_bytes()
        updated = updated_skill(original)
        if original == updated:
            return 0
        if args.check:
            print("The map is out of date. Run python scripts/sync_arch_skill.py.", file=sys.stderr)
            return 1
        write_skill(updated)
        return 0
    except (OSError, ValueError) as error:
        print(f"sync_arch_skill: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())

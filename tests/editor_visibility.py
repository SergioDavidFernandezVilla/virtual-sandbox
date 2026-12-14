"""Verify real viewport targets, 2D interactions and shader fallback."""
from pathlib import Path
import shutil
import sys
import tempfile

from editor_interactions import interactions
from pbr_smoke import ROOT, render
from render_smoke import pixels
from rml_driver import run, wait


def exercise(win, client, assets, out, neural):
    call = client.call

    def state():
        return call("get_state", include_scene=True)

    def scene():
        return state()["scene"]

    def circle():
        return next(e for e in scene()["entities"] if e["id"] == "green_circle")

    def stable():
        wait(state, lambda s: s["resolution"] == win.node("viewport-host")["rect"][2:])

    def load(path):
        assert not call("load_experiment", path=str(path))["shader_errors"]
        wait(win.dom, lambda d: Path(d["path"]) == path)
        stable()

    def shot(name, dx=0, dy=0):
        rows = win.crop(out / (name + ".png"))
        row = rows[len(rows)//2 + dy]
        start = (len(row)//8 + dx)*4
        color = tuple(row[start:start+4])
        print(name, color, flush=True)
        assert not call("get_gpu_timings")["validation_errors"]
        return color

    def cycle():
        win.click("btn-play")
        wait(state, lambda s: s["frame"] > 2)
        win.click("btn-stop")
        wait(state, lambda s: s["frame"] == 0)
        for w, h in [(1320, 760), (1280, 720)]:
            win.resize(w, h)
            wait(lambda: win.node("status-bar")["rect"][2], lambda width: width == w)
            stable()
        assert not call("reload_experiment")["shader_errors"]

    stable()
    assert shot("final") == (128, 191, 128, 255)
    win.target("hdr_color")
    assert shot("hdr") == (170, 0, 0, 255)
    cycle()
    assert shot("hdr-reload") == (170, 0, 0, 255)
    win.target("ldr_color")
    assert shot("ldr") == (0, 191, 128, 255)
    cycle()
    load(fixture)
    assert win.dom()["viewport"]["overlays"]
    win.click("viewport-overlays")
    assert shot("2d-final", 20, 10) == (255, 128, 0, 255)
    win.click("viewport-overlays")
    win.target("field")
    assert shot("field", 20, 10) == (255, 0, 0, 255)
    cycle()
    assert shot("field-reload", 20, 10) == (255, 0, 0, 255)
    for label in ("intermediate", "editor"):
        if label == "editor":
            win.target("final")
            assert win.dom()["viewport"]["overlays"]
        reply = call("step_and_capture", frames=4, reset_sim=True, out=str(out / (label + ".png")))
        assert reply["frame"] == 4 and not reply["validation_errors"]
    w, h, rows = pixels(out / "editor.png")
    assert pixels(out / "intermediate.png") == (w, h, rows)
    assert rows == render(exe, out, "reference", fixture, (w, h))
    job = call("start_render_job", frames=100000, out=str(fixture.parent / "cancelled.png"))["job_id"]
    wait(lambda: call("get_job", job_id=job), lambda j: j["completed_frames"] > 0)
    call("cancel_job", job_id=job)
    info = wait(lambda: call("get_job", job_id=job), lambda j: j["state"] == "cancelled")
    assert info["completed_frames"] < info["total_frames"] and not (fixture.parent / "cancelled.png").exists()
    interactions(win, call, scene, circle, fixture)
    for path in ["gpu_sim/experiment.toml", "ecs_scene/scene.vsb.toml"]:
        load(ROOT / "experiments" / path)
        win.target(win.dom()["targets"][1])
        cycle()
        shot(path.split("/")[0])
    scalar = fixture.parent.parent / "scalar"
    shutil.copytree(fixture.parent, scalar)
    source = scalar / "field.comp"
    manifest = scalar / "scene.vsb.toml"
    source.write_text(source.read_text().replace("0, rgba8", "0, r32f").replace("vec4(value,", "vec4(0.375,"))
    manifest.write_text(manifest.read_text().replace('format = "rgba8"', 'format = "r32f"'))
    load(manifest)
    win.target("field")
    assert shot("r32f") == (96, 96, 96, 255)
    cycle()
    good = source.read_text()
    source.write_text("#version 450\ninvalid shader")
    wait(state, lambda s: s.get("shader_errors"))
    assert shot("failed-reload") == (96, 96, 96, 255)
    source.write_text(good.replace("0.375", "0.625"))
    wait(state, lambda s: not s.get("shader_errors"))
    assert shot("r32f-hot") == (159, 159, 159, 255)
    manifest.write_text(manifest.read_text().replace("field", "scalar").replace("scalar.comp", "field.comp"))
    assert not call("reload_experiment")["shader_errors"]
    wait(win.dom, lambda d: d["target"] == "final")
    assert shot("fallback") != (159, 159, 159, 255)


if __name__ == "__main__":
    exe = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory() as tmp:
        project = Path(tmp) / "My Project"
        shutil.copytree(ROOT / "experiments/render_2d_smoke", project)
        shutil.copyfile(ROOT / "experiments/hdri_data/assets/albedo.png", project / "00 new texture.png")
        fixture = project / "scene.vsb.toml"
        run(exe, ROOT / "build/visibility" / exe.parent.name, "visibility",
            ROOT / "experiments/mrt_smoke/experiment.toml", exercise)

"""Transport, scene rollback, MCP exclusions and clean frame readback."""
from pathlib import Path
import sys

from pbr_smoke import ROOT, render
from render_smoke import pixels
from rml_driver import run, wait


def exercise(win, client, assets, folder, neural):
    call = client.call

    def state():
        return call("get_state", include_scene=True)

    def reject():
        for tool, args in [
            ("scene_command", dict(ops=[dict(op="undo")])),
            ("reload_experiment", {}),
            ("load_experiment", dict(path=str(fixture))),
            ("set_params", {"pass":"draw_mesh","values":{"roughness":.3}}),
            ("set_camera", dict(pos=[1,2,3],target=[0,0,0])),
            ("step_and_capture", dict(frames=1, out=str(folder/"blocked.png"))),
            ("start_render_job", dict(frames=1, out=str(folder/"blocked.png"))),
        ]:
            response = call(tool, error=True, **args)
            assert response["code"] == "play_active", (tool, response)
        assert not (folder/"blocked.png").exists()

    def cycle():
        before = state()
        win.click("btn-play")
        wait(state, lambda s: s["frame"] >= 3)
        reject()
        win.click("btn-pause")
        wait(lambda: win.node("playback-status")["text"], lambda t: t == "Paused")
        frame = state()["frame"]
        reject()
        assert state()["frame"] == frame
        assert not win.dom()["viewport"]["overlays"]
        if before.get("scene"):
            assert win.node("tree-create")["disabled"]
            win.key(ord("D"), ctrl=True)
            assert state()["scene"]["entities"] == before["scene"]["entities"]
        win.click("btn-step")
        wait(state, lambda s: s["frame"] == frame + 1)
        win.click("btn-stop")
        after = wait(state, lambda s: s["frame"] == 0)
        for key in ("scene", "passes", "camera"):
            assert after.get(key) == before.get(key), key
        assert not call("get_gpu_timings")["validation_errors"]

    initial = wait(state, lambda s: s["resolution"] != [1280,720])
    assert initial["frame"] == 0 and not initial["scene"]["dirty"]
    original = fixture.read_bytes()
    cycle()
    call("scene_command", ops=[
        dict(op="create", id="pivot", name="Pivot", rot=[0,0,90], scale=[2,2,1]),
        dict(op="reparent", id="green_circle", parent="pivot", keep_world=True)])
    call("scene_command", ops=[dict(op="set_metadata", id="ring", name="Second")])
    call("scene_command", ops=[dict(op="undo")])
    assert state()["scene"]["dirty"] and state()["scene"]["redo_depth"] == 1
    cycle()
    call("scene_command", ops=[dict(op="redo")])
    for _ in range(2):
        call("scene_command", ops=[dict(op="undo")])
    assert not state()["scene"]["dirty"] and fixture.read_bytes() == original
    busy = call("start_render_job", frames=100000, out=str(folder/"job.png"))
    wait(lambda: win.node("btn-play")["disabled"], bool)
    win.click("btn-play")
    assert call("get_job",job_id=busy["job_id"])["state"] == "running"
    call("cancel_job",job_id=busy["job_id"])
    wait(lambda: win.node("btn-play")["disabled"], lambda b: not b)
    capture = call("step_and_capture", frames=4, reset_sim=True, out=str(folder/"editor.png"))
    assert not capture["validation_errors"]
    w, h, rows = pixels(folder / "editor.png")
    assert rows == render(exe, folder, "reference", fixture, (w, h))
    for name in ("hello_sdf","mrt_smoke","gpu_sim","gltf_viewer"):
        call("load_experiment",path=f"experiments/{name}/experiment.toml")
        if name == "gltf_viewer":
            call("set_params", **{"pass":"draw_mesh","values":{"roughness":.75}})
        wait(win.dom, lambda d: name in d["path"])
        cycle()
    call("load_experiment", path="experiments/ecs_scene/scene.vsb.toml")
    wait(win.dom, lambda d: "ecs_scene" in d["path"])
    cycle()


if __name__ == "__main__":
    exe = Path(sys.argv[1]).resolve()
    fixture = ROOT / "experiments/render_2d_smoke/scene.vsb.toml"
    run(exe, ROOT / "build/play" / exe.parent.name, "play", fixture, exercise)

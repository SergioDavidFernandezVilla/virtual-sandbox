"""PBR targets, snapshots, Inspector history and clean readback."""
from pathlib import Path
import sys

from pbr_smoke import ROOT, SHOWCASE, render
from render_smoke import pixels
from rml_driver import run, wait


def exercise(win, client, assets, output, neural):
    call = client.call

    def state():
        return call("get_state", include_scene=True)

    def final(name):
        path = output / (name + ".png")
        result = call("step_and_capture", frames=4, reset_sim=True, out=str(path))
        assert not result["validation_errors"]
        return pixels(path)[2]

    def resize(w, h):
        win.resize(w, h)
        wait(lambda: win.node("status-bar")["rect"][2], lambda width: width == w)
        wait(state, lambda s: s["resolution"] == win.node("viewport-host")["rect"][2:])

    initial = wait(state, lambda s: s["resolution"] == win.node("viewport-host")["rect"][2:])
    assert initial["experiment"] == "PBR Showcase" and win.dom()["viewport"]["overlays"]
    expected = render(exe, output, "reference", SHOWCASE / "scene.vsb.toml", tuple(initial["resolution"]))
    assert final("default") == expected
    distinct = []
    for name in ("final", "shadow_map", "hdr_scene", "bloom"):
        win.target(name)
        rows = win.crop(output / (name + ".png"))
        assert rows not in distinct
        distinct.append(rows)
        resize(1321, 757)
        resize(1280, 720)
        assert win.crop(output / (name + "-resized.png")) == rows
    assert final("intermediate") == expected
    win.target("final")
    win.click("viewport-overlays")
    assert win.crop(output / "hidden.png") == expected == final("off")
    win.click("viewport-overlays")
    win.click("entity-metal")
    assert win.dom()["selected"] == "metal"
    assert win.dom()["viewport"]["tool"] == 1
    win.shot(output / "pbr-grid-selected.png")
    win.drag("pbr-roughness", 40)
    changed = state()["scene"]
    assert changed["dirty"] and changed["undo_depth"] == 1
    modified = final("modified")
    assert modified != expected
    win.key(ord("Z"), ctrl=True)
    assert final("undo") == expected and not state()["scene"]["dirty"]
    win.key(ord("Y"), ctrl=True)
    assert final("redo") == modified
    win.click("btn-play")
    wait(state, lambda s: s["frame"] > 2)
    assert call("scene_command", error=True, ops=[{"op": "undo"}])["code"] == "play_active"
    assert win.node("pbr-roughness")["disabled"] and not win.dom()["viewport"]["overlays"]
    assert win.crop(output / "play.png") == modified
    win.click("btn-stop")
    assert state()["scene"] == changed and final("after-stop") == modified
    win.key(ord("Z"), ctrl=True)
    for mode in ("list", "grid"):
        win.click("assets-" + mode)
        assert "selected" in win.node("assets-" + mode)["classes"]
    win.click("viewport-select")
    x, y, w, h = win.node("viewport-image")["rect"]
    for kind in ("down", "up"):
        win.point(kind, (x + w//2, y + h//10))
    assert not win.dom()["selected"]
    camera = state()["camera"]
    win.click("section-Camera")
    win.drag("camera-position-x", 32)
    assert state()["camera"] != camera and not state()["scene"]["dirty"]
    win.key(ord("Z"), ctrl=True)
    assert state()["camera"] == camera
    win.click("section-Camera")
    passes = state()["passes"]
    win.drag("param-bloom_horizontal-direction-x", 32)
    assert state()["passes"] != passes and not state()["scene"]["dirty"]
    win.key(ord("Z"), ctrl=True)
    assert state()["passes"] == passes
    for kind in ("down", "up"):
        win.point(kind, (x + w - 51, y + 22))
    aligned = state()["camera"]
    assert aligned["target"] == camera["target"] and aligned["pos"][1] > aligned["target"][1]
    assert all(aligned["pos"][i] == aligned["target"][i] for i in (0, 2))
    win.click("viewport-reset")
    assert state()["camera"] == camera and final("restored") == expected
    resize(860, 540)
    win.verify_layout()
    resize(1280, 720)
    assert not call("get_gpu_timings")["validation_errors"]


if __name__ == "__main__":
    exe = Path(sys.argv[1]).resolve()
    run(exe, ROOT / "build/pbr-window" / exe.parent.name, "pbr", SHOWCASE / "scene.vsb.toml", exercise)

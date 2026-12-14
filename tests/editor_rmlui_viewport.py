"""Exercise native RmlUi guides with actual SDL input, DOM inspection and MCP readback."""
from pathlib import Path
import sys
import time

import editor_rmlui_smoke as smoke
from editor_play import user
from editor_rmlui_panels import ctrl
from editor_rmlui_smoke import wait
from pbr_smoke import ROOT, SHOWCASE, render
from render_smoke import pixels


def exercise(win, client, assets, out, neural):
    def view():
        return win.dom()["viewport"]

    def press(point, delta=None, escape=False):
        win.mouse(point)
        user.mouse_event(2, 0, 0, 0, 0)
        try:
            time.sleep(.13)
            if delta:
                win.mouse(tuple(a+b for a, b in zip(point, delta)))
                time.sleep(.15)
                if escape:
                    assert view()["transform"] != before
                    win.key(27)
        finally:
            user.mouse_event(4, 0, 0, 0, 0)
        time.sleep(.2)

    def shot(name):
        path = out / (name + ".png")
        win.shot(path)
        return [row[x*4:(x+w)*4] for row in pixels(path)[2][y:y+h]]

    def load(name):
        win.click("menu-file")
        win.click("file-hub")
        wait(lambda: win.dom()["hub"], bool)
        if name == "render_2d_smoke":
            win.click("hub-search")
            win.key(ord("2"))
            win.key(ord("D"))
            wait(lambda: win.node("hub-results")["text"], lambda text: "pbr_showcase" not in text)
        entry = next(k for k, v in win.dom()["elements"].items()
                     if k.startswith("entry-") and name in v["text"])
        win.click(entry)
        wait(lambda: win.node("viewport-image")["visible"], bool)
        time.sleep(.7)

    time.sleep(.9)
    x, y, w, h = win.node("viewport-image")["rect"]
    assert not view()["overlays"]
    print("Viewport", x, y, w, h, flush=True)
    press((x+w//2-round(.13*h), y+h//2-round(.06*h)))
    assert win.dom()["selected"] == "metal", win.dom()["selected"]
    assert win.node("entity-metal")["text"] == "Polished copper"
    assert "selected" in win.node("entity-metal")["classes"]
    assert float(win.node("transform-position-x")["text"].split()[-1]) == -1.25
    press((x+20, y+20))
    assert not win.dom()["selected"]
    win.click("entity-metal")
    win.click("viewport-overlays")
    wait(view, lambda v: v["overlays"])
    win.click("viewport-translate")
    wait(view, lambda v: v["tool"] == 1)
    overlay = shot("translate")
    expected = render(EXE, out, "reference", SHOWCASE / "scene.vsb.toml", (w, h))
    # Fixed camera at 1280x720, with the native 816x454 image. Compare regions
    # away from the active manipulator, the silhouette and the orientation HUD.
    assert (w, h) == (816, 454)
    def unchanged(left, top, right, bottom):
        return all(overlay[i][4*left:4*right] == expected[i][4*left:4*right] for i in range(top, bottom))

    assert unchanged(220, 315, 575, 400), "grid leaked through the floor"
    assert unchanged(455, 192, 500, 220), "grid leaked through ceramic"
    assert not unchanged(10, 130, 190, 208), "missing grid outside floor"
    capture = out / "clean.png"
    client.call("step_and_capture", frames=4, reset_sim=True, out=str(capture))
    assert pixels(capture)[2] == expected
    win.click("viewport-overlays")
    assert shot("hidden") == expected
    win.click("viewport-overlays")
    win.click("btn-play")
    wait(view, lambda v: not v["overlays"])
    assert shot("play") == expected
    assert win.node("viewport-translate")["disabled"]
    win.key(ord("R"))
    assert view()["tool"] == 1 and not view()["overlays"]
    win.click("btn-stop")
    wait(view, lambda v: v["overlays"])
    win.click("viewport-space")
    assert not view()["local"]
    win.click("viewport-space")
    before = view()["transform"]
    for mode, key in enumerate("WER", 1):
        win.key(ord(key))
        wait(view, lambda v: v["tool"] == mode)
        if mode == 2:
            shot("rotate")
        # Use the projected tips published by the viewport at the actual display scale.
        tx, ty = view()["points"][1]
        if mode == 2:
            tx, ty = view()["points"][2]
        point = x+round(tx), y+round(ty)
        delta = (24, 8) if mode != 2 else (14, 5)
        press(point, delta)
        after = view()["transform"]
        print("Drag", mode, before, after, flush=True)
        assert after[mode-1] != before[mode-1] and win.dom()["undo"] == 1
        ctrl(win, "Z")
        assert view()["transform"] == before and win.dom()["undo"] == 0
        ctrl(win, "Y")
        assert view()["transform"] == after and win.dom()["undo"] == 1
        ctrl(win, "Z")
        press(point, delta, True)
        assert view()["transform"] == before and win.dom()["redo"] == 1 and not win.dom()["dirty"]
    win.key(ord("Q"))
    press((x+w-51, y+22))
    assert abs(view()["camera"][0]) < .001 and view()["camera"][1] > 5
    win.click("viewport-reset")
    win.drag("viewport-image", 30, 12)
    assert win.dom()["selected"] == "metal"
    win.resize(1000, 640)
    time.sleep(.5)
    win.resize(1280, 720)
    time.sleep(.5)
    win.drag("split-right", -20)
    win.drag("split-right", 20)
    time.sleep(.6)
    samples = []
    for _ in range(3):
        load("pbr_showcase")
        win.click("entity-metal")
        win.click("viewport-translate")
        revision = win.dom()["revision"]
        win.click("menu-view")
        win.click("reload-ui")
        wait(lambda: win.dom()["revision"], lambda r: r > revision)
        time.sleep(.8)
        samples.append(win.dom()["vram"])
        assert view()["overlays"]
    print("VRAM bytes", samples, flush=True)
    assert max(samples)-min(samples) < 16*1024*1024
    load("render_2d_smoke")
    x, y, w, h = win.node("viewport-image")["rect"]
    press((x+w//2-40, y+h//2))
    assert win.dom()["selected"] == "green_circle", win.dom()["selected"]
    assert view()["overlays"] and view()["tool"] == 1
    shot("sprite")
    tx, ty = view()["points"][1]
    press((x+round(tx), y+round(ty)), (20, 0))
    assert win.dom()["undo"] == 1
    ctrl(win, "Z")
    assert not client.call("get_gpu_timings")["validation_errors"]


if __name__ == "__main__":
    EXE = Path(sys.argv[1]).resolve()
    output = ROOT / "build" / "viewport" / EXE.parent.name
    output.mkdir(parents=True, exist_ok=True)
    smoke.exercise = exercise
    smoke.run(EXE, output, "viewport", SHOWCASE / "scene.vsb.toml")

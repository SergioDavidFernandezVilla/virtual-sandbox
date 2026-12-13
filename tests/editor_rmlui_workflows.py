"""Windowed scene and project workflows using the observable RmlUi DOM."""
import ctypes as c
from ctypes import wintypes as w
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import tomllib

from editor_play import find_window, user
from editor_rmlui_panels import ctrl
from editor_rmlui_smoke import Window, wait
from pbr_smoke import ROOT, gray_png, validation_env, validation_log


def exercise(win, folder, out):
    def dom_id(value):
        return value.replace("ent_", "ent_5f")

    def click(name):
        print(name, flush=True)
        wait(lambda: win.dom()["elements"].get(name), lambda n: n and n["visible"] and not n["disabled"])
        win.click(name)

    def enter(name, value):
        click(name)
        ctrl(win, "A")
        value = value.relative_to(folder.parent).as_posix() if isinstance(value, Path) else value
        for i, ch in enumerate(value):
            code = user.VkKeyScanW(ord(ch))
            assert code != -1
            if code & 256:
                user.keybd_event(16, 0, 0, 0)
            user.keybd_event(code & 255, 0, 0, 0)
            user.keybd_event(code & 255, 0, 2, 0)
            if code & 256:
                user.keybd_event(16, 0, 2, 0)
            # Synchronize each keystroke with the published DOM, including slow Debug frames.
            wait(lambda: win.node(name)["text"], lambda text: text == value[:i + 1])

    def shot(name):
        win.mouse((2, 2))
        time.sleep(.2)
        subprocess.run(["powershell.exe", "-NoProfile", "-File", "tests/editor_capture.ps1",
                        str(win.hwnd), out / (name + ".png")], cwd=ROOT, check=True,
                       creationflags=subprocess.CREATE_NO_WINDOW)

    def depth(n):
        wait(lambda: win.dom()["undo"], lambda v: v == n)

    def file(action):
        click("menu-file")
        click("file-" + action)

    def modal():
        wait(lambda: win.node("modal-unsaved-changes")["visible"], bool)

    def hub():
        wait(lambda: win.dom()["hub"], bool)

    def workspace():
        wait(lambda: win.node("viewport-image")["visible"], bool)

    hub()
    assert win.size() == (1280, 720)
    enter("hub-name", "Studio Test")
    enter("hub-folder", folder)
    click("template-ecs_scene")
    click("hub-create")
    workspace()
    source = folder / "Studio Test/experiments/main/scene.vsb.toml"
    pristine = source.read_bytes()
    (source.parents[2] / "plane.gltf").write_bytes((ROOT / "experiments/pbr_showcase/plane.gltf").read_bytes())
    file("hub")
    hub()
    shot("hub")
    click(next(k for k, v in win.dom()["elements"].items()
               if k.startswith("entry-") and "Studio Test" in v["text"]))
    workspace()
    click("tree-types")
    click("option-create-point")
    depth(1)
    original = win.dom()["selected"]
    win.key(113)
    enter("form-path", "Studio Light")
    win.key(13)
    depth(2)
    ctrl(win, "D")
    depth(3)
    copied = win.dom()["selected"]
    assert copied != original
    click("tree-edit")
    click("tree-parent")
    click("option-parent-" + dom_id(original))
    depth(4)
    click("entity-" + dom_id(original))
    click("tree-edit")
    click("tree-parent")
    assert "option-parent-" + dom_id(copied) not in win.dom()["elements"]
    win.key(27)
    click("entity-" + dom_id(copied))
    click("btn-add-component")
    click("option-add-sprite")
    depth(5)
    click("light-type")
    depth(6)
    click("remove-sprite")
    depth(7)
    for key, counts in (("Z", range(6, -1, -1)), ("Y", range(1, 8))):
        for n in counts:
            ctrl(win, key)
            depth(n)
            assert win.dom()["dirty"] == (n != 0)
    click("entity-" + dom_id(copied))
    assert "*" in win.node("experiment-name")["text"]
    click("asset-plane_2egltf")
    click("asset-assign")
    depth(8)
    assert "plane.gltf" in win.node("models")["text"]
    click("asset-create")
    depth(9)
    ctrl(win, "Z")
    depth(8)
    click("entity-" + dom_id(copied))
    shot("workspace")
    file("hub")
    modal()
    shot("unsaved")
    click("btn-unsaved-cancel")
    depth(8)
    assert win.dom()["dirty"] and source.read_bytes() == pristine
    click("btn-play")
    wait(lambda: win.node("playback-status")["text"], lambda s: s == "Play")
    ctrl(win, "S")
    assert source.read_bytes() == pristine
    click("btn-stop")
    depth(8)
    assert win.dom()["dirty"]
    file("hub")
    modal()
    click("btn-unsaved-save")
    hub()
    saved = source.read_bytes()
    entities = {e["id"]: e for e in tomllib.loads(saved.decode())["entity"]}
    assert entities[copied]["mesh"].endswith("plane.gltf")
    assert entities[copied]["parent"] == original and entities[original]["name"] == "Studio Light"
    click("hub-open")
    enter("form-path", source.relative_to(folder.parent).as_posix())
    click("form-confirm")
    workspace()
    assert not win.dom()["dirty"] and win.node("entity-" + dom_id(original))["text"] == "Studio Light"
    click("btn-play")
    click("btn-stop")
    assert not win.dom()["dirty"] and saved == source.read_bytes()
    file("save-as")
    dest = source.parent / "Saved copy.vsb.toml"
    enter("form-path", dest.name)
    click("form-confirm")
    wait(dest.exists, bool)
    click("tree-create")
    ctrl(win, "S")
    wait(lambda: win.dom()["dirty"], lambda v: not v)
    assert saved == source.read_bytes()
    file("new")
    enter("form-path", "New scene")
    click("form-confirm")
    wait(lambda: win.dom()["path"], lambda p: p.endswith("New scene.vsb.toml"))
    win.resize(1024, 640)
    win.drag("split-left", 12)
    win.drag("split-bottom", 0, -10)
    win.resize(1280, 720)
    revision = win.dom()["revision"]
    click("menu-view")
    click("reload-ui")
    wait(lambda: win.dom()["revision"], lambda r: r == revision + 1)
    click("tree-create")
    assert user.PostMessageW(win.hwnd, 0x10, 0, 0)
    modal()
    win.key(27)
    assert win.dom()["dirty"]
    file("open")
    enter("form-path", source.name)
    click("form-confirm")
    modal()
    click("btn-unsaved-discard")
    wait(lambda: win.dom()["path"], lambda p: Path(p) == source)
    assert saved == source.read_bytes() and not win.dom()["dirty"]
    assert not tomllib.loads((source.parent / "New scene.vsb.toml").read_text()).get("entity")
    # Exercise slot retirement with real uploaded thumbnails and repeated unloads.
    (source.parents[2] / "preview.png").write_bytes(gray_png(137))
    samples = []
    for _ in range(4):
        file("hub")
        hub()
        wait(lambda: win.dom()["resources"][2], lambda n: n == 0)
        time.sleep(.55)
        state = win.dom()
        samples.append([*state["resources"], state["vram"]])
        click(next(k for k, v in state["elements"].items()
                   if k.startswith("entry-") and "Studio Test" in v["text"]))
        workspace()
        wait(lambda: win.dom()["resources"][2], lambda n: n == 1)
    print("Hub textures, geometry, borrowed descriptors, VRAM", samples, flush=True)
    assert all(s[2] == 0 for s in samples)
    assert samples[-1][0] <= samples[1][0] and samples[-1][1] <= samples[1][1] + 4
    assert samples[-1][3] <= samples[1][3] + 4 * 1024 * 1024
    file("exit")


def run(exe, out):
    out.mkdir(exist_ok=True, parents=True)
    log, report = out / "engine.log", out / "report.json"
    with tempfile.TemporaryDirectory(prefix="Rml projects ", dir=out) as tmp:
        folder = Path(tmp)
        snapshot = folder / "dom.json"
        env = dict(validation_env(), VSB_RML_INSPECT=str(snapshot))
        cmd = [exe, "--ui=rmlui", "--width", "1280", "--height", "720",
               "--config-dir", folder, "--report", report, "--quiet"]
        cursor = w.POINT()
        user.GetCursorPos(c.byref(cursor))
        with log.open("w") as stream, subprocess.Popen(cmd, cwd=folder.parent, env=env, stdout=stream,
                stderr=stream, creationflags=subprocess.CREATE_NO_WINDOW) as app:
            try:
                hwnd = find_window(app)
                assert user.GetDpiForWindow(hwnd) == 96
                if user.GetForegroundWindow() != hwnd:
                    user.ShowWindow(hwnd, 6)
                    time.sleep(.12)
                    user.ShowWindow(hwnd, 9)
                    user.SetForegroundWindow(hwnd)
                assert user.GetForegroundWindow() == hwnd
                win = Window(hwnd, snapshot)
                exercise(win, folder, out)
                assert app.wait(timeout=15) == 0
            except Exception:
                if snapshot.exists():
                    (out / "failed.json").write_bytes(snapshot.read_bytes())
                    subprocess.run(["powershell.exe", "-NoProfile", "-File", "tests/editor_capture.ps1",
                                    str(hwnd), out / "failed.png"], cwd=ROOT, creationflags=subprocess.CREATE_NO_WINDOW)
                raise
            finally:
                user.SetCursorPos(cursor.x, cursor.y)
                if app.poll() is None:
                    app.kill()
    validation_log(log)
    result = json.loads(report.read_text(encoding="utf-8"))
    assert result["status"] == "ok" and not result["validation_errors"]
    print("Hub, scene history, Play, modal and reload passed under SyncVal")


if __name__ == "__main__":
    run(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve() if len(sys.argv) > 2
        else ROOT / "build/5c-workflows")

"""Exercise the RmlUi editor on an interactive Windows desktop."""
import ctypes as c
from ctypes import wintypes as w
import json
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import tempfile
import time

from editor_play import find_window, user
from mcp_jobs import Client
from pbr_smoke import ROOT, gray_png, validation_env, validation_log
from render_smoke import pixels


def wait(read, ready):
    deadline = time.monotonic() + 20
    last = None
    while time.monotonic() < deadline:
        try:
            last = read()
            if ready(last):
                return last
        except (FileNotFoundError, PermissionError, json.JSONDecodeError):
            pass
        time.sleep(.08)
    raise AssertionError(last)


class Window:
    def __init__(self, hwnd, snapshot):
        self.hwnd = hwnd
        self.snapshot = snapshot

    def dom(self):
        return wait(lambda: json.loads(self.snapshot.read_text(encoding="utf-8")), bool)

    def node(self, name):
        return self.dom()["elements"][name]

    def size(self):
        rect = w.RECT()
        assert user.GetClientRect(self.hwnd, c.byref(rect))
        return rect.right, rect.bottom

    def resize(self, width, height):
        rect = w.RECT()
        assert user.GetWindowRect(self.hwnd, c.byref(rect))
        current_width, current_height = self.size()
        assert user.SetWindowPos(self.hwnd, 0, 0, 0,
                                 rect.right - rect.left + width - current_width,
                                 rect.bottom - rect.top + height - current_height, 6)
        wait(self.size, lambda actual: actual == (width, height))

    def mouse(self, point):
        x, y = point
        screen = w.POINT(x, y)
        assert user.ClientToScreen(self.hwnd, c.byref(screen))
        assert user.SetCursorPos(screen.x, screen.y)
        time.sleep(.08)

    def center(self, name):
        x, y, width, height = self.node(name)["rect"]
        return x + width // 2, y + height // 2

    def click(self, name):
        point = self.center(name)
        self.mouse(point)
        client_point = point[0] | (point[1] << 16)
        for message, buttons in ((512, 0), (513, 1), (514, 0)):
            assert user.PostMessageW(self.hwnd, message, buttons, client_point)
        time.sleep(.15)

    def drag(self, name, dx, dy=0, middle=False):
        x, y = self.center(name)
        self.mouse((x, y))
        down, up = (0x20, 0x40) if middle else (0x02, 0x04)
        # Keep GetAsyncKeyState consistent with the drag while SDL captures the mouse.
        user.mouse_event(down, 0, 0, 0, 0)
        try:
            time.sleep(.12)
            for fraction in (.33, .66, 1):
                point = w.POINT(x + round(dx * fraction), y + round(dy * fraction))
                assert user.ClientToScreen(self.hwnd, c.byref(point))
                assert user.SetCursorPos(point.x, point.y)
                time.sleep(.12)
        finally:
            user.mouse_event(up, 0, 0, 0, 0)
        time.sleep(.12)

    def wheel(self, name):
        self.mouse(self.center(name))
        user.mouse_event(0x0800, 0, 0, 120, 0)
        time.sleep(.12)

    def key(self, key):
        scan = user.MapVirtualKeyW(key, 0)
        extended = 1 if key in (38, 40) else 0
        user.keybd_event(key, scan, extended, 0)
        time.sleep(.10)
        user.keybd_event(key, scan, extended | 2, 0)
        time.sleep(.10)

    def verify_layout(self):
        snapshot = self.dom()["elements"]
        width, height = self.size()
        controls = ["btn-play", "btn-pause", "btn-step", "btn-stop"]
        panels = ["panel-outliner", "viewport-host", "panel-inspector", "panel-bottom", "status-bar"]
        for name in controls + panels:
            item = snapshot[name]
            x, y, w_, h_ = item["rect"]
            assert item["visible"] and w_ > 0 and h_ > 0, (name, item)
            assert 0 <= x < x + w_ <= width and 0 <= y < y + h_ <= height, (name, item)
        for group in (controls, panels[:3]):
            for left, right in zip(group, group[1:]):
                assert snapshot[left]["rect"][0] + snapshot[left]["rect"][2] <= snapshot[right]["rect"][0]
        for upper, lower in zip(panels[1::2], panels[3:]):
            assert snapshot[upper]["rect"][1] + snapshot[upper]["rect"][3] <= snapshot[lower]["rect"][1]
        x, _, w_, _ = snapshot["transport"]["rect"]
        assert abs(x + w_ / 2 - width / 2) <= 1

    def shot(self, path):
        self.mouse(self.center("status-bar"))
        subprocess.run(["powershell.exe", "-NoProfile", "-File", "tests/editor_capture.ps1", str(self.hwnd), path],
                       cwd=ROOT, check=True, creationflags=subprocess.CREATE_NO_WINDOW)
        width, height, rows = pixels(path)
        assert (width, height) == (1280, 720)
        x, y, w_, h_ = self.node("viewport-image")["rect"]
        colors = {bytes(row[col * 4:col * 4 + 3]) for row in rows[y + 10:y + h_ - 10:9]
                  for col in range(x + 10, x + w_ - 10, 9)}
        assert len(colors) > 16, f"uniform viewport in {path}"
        assert "FPS" in self.node("status-bar")["text"]


def exercise(window, client, assets, output, neural):
    call = client.call
    state = lambda: call("get_state", include_scene=True)
    metrics = lambda: call("get_neural_metrics")
    window.verify_layout()
    initial = wait(state, lambda s: s["resolution"] != [1280, 720])
    assert window.node("playback-status")["text"] == "Edit"
    if not neural:
        window.shot(output / "pbr_showcase-rmlui.png")
    initial_metrics = metrics() if neural else None
    window.click("btn-play")
    wait(lambda: window.node("playback-status")["text"], lambda mode: mode == "Play")
    assert call("reload_experiment", error=True)["code"] == "play_active"
    if neural:
        live = wait(metrics, lambda m: m["step"] >= 256 and m["loss"] < initial_metrics["loss"] * .25)
        assert live["nan_inf_count"] == 0
        window.shot(output / "neural_sdf_train-rmlui-play.png")
    window.click("btn-pause")
    wait(lambda: window.node("playback-status")["text"], lambda mode: mode == "Paused")
    paused = metrics() if neural else state()
    time.sleep(.2)
    window.click("btn-step")
    if neural:
        stepped = wait(metrics, lambda m: m["step"] == paused["step"] + 1)
        assert metrics() == stepped
    else:
        stepped = wait(state, lambda s: s["frame"] == paused["frame"] + 1)
        assert state()["frame"] == stepped["frame"]
    window.click("btn-stop")
    wait(lambda: window.node("playback-status")["text"], lambda mode: mode == "Edit")
    after = wait(state, lambda s: s["frame"] == 0)
    for key in ("passes", "camera", "scene"):
        assert after.get(key) == initial.get(key), key
    if neural:
        assert metrics() == initial_metrics

    camera = state()["camera"]
    window.drag("panel-outliner", 30, 15)
    window.wheel("panel-outliner")
    assert state()["camera"] == camera, "panel drag or wheel reached camera"
    window.drag("viewport-image", 30, 15)
    orbited = wait(state, lambda s: s["camera"]["pos"] != camera["pos"])["camera"]
    window.drag("viewport-image", 18, 11, middle=True)
    panned = wait(state, lambda s: s["camera"]["target"] != orbited["target"])["camera"]
    window.wheel("viewport-image")
    wait(state, lambda s: s["camera"]["pos"] != panned["pos"])
    window.click("view-target")
    window.key(40)
    window.key(13)
    changed_target = wait(window.dom, lambda d: d["target"] != "final")["target"]
    window.click("view-target")
    window.key(38)
    window.key(13)
    wait(window.dom, lambda d: d["target"] == "final")

    before = window.node("viewport-host")["rect"]
    window.drag("split-left", 70)
    wait(lambda: window.node("viewport-host")["rect"], lambda r: r[2] < before[2])
    window.drag("split-bottom", 0, -42)
    wait(lambda: window.node("viewport-host")["rect"], lambda r: r[3] < before[3])
    window.resize(860, 540)
    wait(lambda: window.node("status-bar")["rect"], lambda r: r[2] == 860)
    wait(state, lambda s: s["resolution"] != initial["resolution"])
    window.verify_layout()
    window.resize(1280, 720)
    wait(lambda: window.node("status-bar")["rect"], lambda r: r[2] == 1280)

    rml, rcss = assets / "editor.rml", assets / "editor.rcss"
    original = rml.read_text(encoding="utf-8")
    css = rcss.read_text(encoding="utf-8")
    revision = window.dom()["revision"]
    (assets / "reload-probe.png").write_bytes(gray_png(150))
    rml.write_text(original.replace(">Outliner<", ">Outliner refreshed<").replace(
        '</section>\n    <footer', '<img src="reload-probe.png" style="width: 12dp; height: 12dp;"/></section>\n    <footer'),
        encoding="utf-8")
    rcss.write_text(css.replace("#2a303b", "#2b303d"), encoding="utf-8")

    def reload_ui():
        window.click("menu-view")
        wait(lambda: window.node("reload-ui"), lambda node: node["visible"])
        window.click("reload-ui")

    reload_ui()
    wait(window.dom, lambda d: d["revision"] == revision + 1)
    assert "Outliner refreshed" in window.node("panel-outliner")["text"]
    window.verify_layout()
    rml.write_text(original.replace('id="btn-play"', 'id="missing-play"'), encoding="utf-8")
    reload_ui()
    wait(lambda: window.node("ui-notice")["text"], lambda text: "Reload UI failed" in text)
    assert window.dom()["revision"] == revision + 1
    assert "Outliner refreshed" in window.node("panel-outliner")["text"]
    rml.write_text(original, encoding="utf-8")
    rcss.write_text(css, encoding="utf-8")
    reload_ui()
    wait(window.dom, lambda d: d["revision"] == revision + 2)
    assert not call("get_gpu_timings")["validation_errors"]
    print(f"{'Neural' if neural else 'PBR'}: playback, target {changed_target}, camera, splitters, resize, reload OK",
          flush=True)


def run(exe, output, name, manifest):
    with socket.socket() as lease:
        lease.bind(("127.0.0.1", 0))
        address = lease.getsockname()
    with tempfile.TemporaryDirectory(prefix="RML window ", dir=output) as folder:
        folder = Path(folder)
        assets = folder / "UI assets"
        shutil.copytree(ROOT / "assets/ui/rml", assets)
        snapshot, report = folder / "dom snapshot.json", output / f"{name}.json"
        env = dict(validation_env(), VSB_RML_INSPECT=str(snapshot), VSB_RML_ASSETS=str(assets))
        log = output / f"{name}.log"
        command = [exe, "--ui=rmlui", "--run", manifest, "--listen", f"127.0.0.1:{address[1]}",
                   "--config-dir", folder, "--width", "1280", "--height", "720", "--report", report, "--quiet"]
        cursor = w.POINT()
        user.GetCursorPos(c.byref(cursor))
        with log.open("w", encoding="utf-8") as stream, subprocess.Popen(
                command, cwd=ROOT, env=env, stdout=stream, stderr=stream, creationflags=subprocess.CREATE_NO_WINDOW) as app:
            try:
                hwnd = find_window(app)
                assert user.GetDpiForWindow(hwnd) == 96
                if user.GetForegroundWindow() != hwnd:
                    user.ShowWindow(hwnd, 6)
                    time.sleep(.12)
                    user.ShowWindow(hwnd, 9)
                    user.SetForegroundWindow(hwnd)
                assert user.GetForegroundWindow() == hwnd
                window = Window(hwnd, snapshot)
                wait(window.dom, lambda d: d["elements"]["viewport-image"]["visible"])
                dark = w.BOOL()
                dwm = c.WinDLL("dwmapi")
                dwm.DwmGetWindowAttribute.argtypes = (w.HWND, w.DWORD, c.POINTER(w.BOOL), w.DWORD)
                assert any(dwm.DwmGetWindowAttribute(hwnd, attribute, c.byref(dark), c.sizeof(dark)) == 0 and dark.value
                           for attribute in (20, 19)), "native dark title bar was not enabled"
                with socket.create_connection(address, timeout=8) as sock:
                    client = Client(sock)
                    try:
                        exercise(window, client, assets, output, name == "neural_sdf_train")
                    except Exception:
                        (output / f"{name}-failed-dom.json").write_text(
                            json.dumps(window.dom(), indent=2), encoding="utf-8")
                        raise
                    finally:
                        client.close()
                assert user.PostMessageW(hwnd, 0x10, 0, 0)
                assert app.wait(timeout=15) == 0
            finally:
                user.SetCursorPos(cursor.x, cursor.y)
                if app.poll() is None:
                    app.kill()
    validation_log(log)
    result = json.loads(report.read_text(encoding="utf-8"))
    assert result["status"] == "ok" and not result["validation_errors"], result
    print(f"{name}: SyncVal clean through shutdown", flush=True)


def main(exe, output):
    output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="headless without RmlUi ", dir=output) as folder:
        folder = Path(folder)
        isolated = Path(shutil.copy2(exe, folder))
        inspection, report = folder / "inspection.json", folder / "report.json"
        env = dict(validation_env(), VSB_RML_INSPECT=str(inspection), VSB_RML_ASSETS=str(folder / "missing assets"))
        log = output / "headless-no-rmlui.log"
        with log.open("w", encoding="utf-8") as stream:
            subprocess.run([isolated, "--ui=rmlui", "--headless", "--frames", "2", "--report", report, "--quiet"],
                           cwd=folder, env=env, stdout=stream, stderr=stream, check=True, timeout=30)
        assert not inspection.exists()
        assert not json.loads(report.read_text(encoding="utf-8"))["validation_errors"]
        validation_log(log)
    run(exe, output, "pbr_showcase", ROOT / "experiments/pbr_showcase/scene.vsb.toml")
    run(exe, output, "neural_sdf_train", ROOT / "experiments/neural_sdf_train/experiment.toml")


if __name__ == "__main__":
    main(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve() if len(sys.argv) > 2 else ROOT / "build/phase5a-evidence")

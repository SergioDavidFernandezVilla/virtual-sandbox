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

from mcp_jobs import Client
from pbr_smoke import ROOT, validation_env, validation_log
from render_smoke import pixels

user = c.WinDLL("user32", use_last_error=True)
callback = c.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
user.EnumWindows.argtypes = (callback, w.LPARAM)
user.GetWindowThreadProcessId.argtypes = (w.HWND, c.POINTER(w.DWORD))
user.GetWindowTextW.argtypes = (w.HWND, w.LPWSTR, c.c_int)
user.IsWindowVisible.argtypes = (w.HWND,)
user.PostMessageW.argtypes = (w.HWND, w.UINT, w.WPARAM, w.LPARAM)


def find_window(process):
    deadline = time.monotonic() + 10
    while time.monotonic() < deadline and process.poll() is None:
        windows = []

        @callback
        def collect(hwnd, _):
            owner = w.DWORD()
            user.GetWindowThreadProcessId(hwnd, c.byref(owner))
            if owner.value == process.pid and user.IsWindowVisible(hwnd):
                title = c.create_unicode_buffer(100)
                user.GetWindowTextW(hwnd, title, len(title))
                if title.value == "virtualSandbox":
                    windows.append(hwnd)
            return True

        user.EnumWindows(collect, 0)
        if windows:
            return windows[0]
        time.sleep(0.05)
    raise RuntimeError(f"SDL editor did not open, exit={process.poll()}")


def wait(read, ready, timeout=20):
    deadline = time.monotonic() + timeout
    last = None
    while time.monotonic() < deadline:
        try:
            last = read()
            if ready(last):
                return last
        except (FileNotFoundError, PermissionError, json.JSONDecodeError):
            pass
        time.sleep(.025)
    raise AssertionError(str(last)[:500])


class Window:
    def __init__(self, hwnd, snapshot):
        self.hwnd = hwnd
        self.snapshot = snapshot

    def dom(self):
        return wait(lambda: json.loads(self.snapshot.read_text(encoding="utf-8")), bool)

    def node(self, name):
        return self.dom()["elements"][name]

    def ready(self):
        wait(self.dom, lambda d: d["elements"]["viewport-image"]["visible"] and
             d["viewport"].get("extent") == d["elements"]["viewport-host"]["rect"][2:])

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

    def send(self, *events, closing=False):
        seq = self.dom()["ack"] + 1
        path = self.snapshot.with_suffix(".input")
        tmp = path.with_suffix(".batch")
        tmp.write_text(json.dumps(dict(sequence=seq, events=events)), encoding="utf8")
        tmp.replace(path.with_suffix(f".input.{seq}"))
        if not closing:
            wait(self.dom, lambda d: d["ack"] == seq, timeout=30)

    def mouse(self, point):
        self.point("move", point)

    def point(self, kind, point, **options):
        self.send(dict(type=kind, x=point[0], y=point[1], **options))

    def center(self, name):
        node = wait(lambda: self.dom()["elements"].get(name), lambda n: n and n["visible"])
        x, y, width, height = node["rect"]
        return x + width // 2, y + height // 2

    def click(self, name):
        x, y = self.center(name)
        self.send(*(dict(type=t, x=x, y=y) for t in ("move", "down", "up")),
                  closing=name == "file-exit" and not self.dom()["dirty"])

    def drag(self, name, dx, dy=0, middle=False):
        x, y = self.center(name)
        self.point("down", (x, y), middle=middle)
        for fraction in (.33, .66, 1):
            self.mouse((x + round(dx * fraction), y + round(dy * fraction)))
        self.point("up", (x + dx, y + dy), middle=middle)

    def wheel(self, name):
        self.point("wheel", self.center(name))

    def key(self, key, ctrl=False):
        names = {8: "Backspace", 13: "Return", 27: "Escape", 38: "Up", 40: "Down",
                 113: "F2", 190: "."}
        name = names.get(key, chr(key))
        events = [dict(type="key", name=name, ctrl=ctrl)]
        if len(name) == 1 and not ctrl:
            events.append(dict(type="text", text=name.lower()))
        self.send(*events)

    def target(self, name):
        state = self.dom()
        choices = state["targets"]
        delta = choices.index(name) - choices.index(state["target"])
        if delta:
            self.click("view-target")
            for _ in range(abs(delta)):
                self.key(40 if delta > 0 else 38)
            self.key(13)
            wait(self.dom, lambda d: d["target"] == name)

    def crop(self, path):
        rows = self.capture(path)[2]
        x, y, w_, h = self.node("viewport-image")["rect"]
        return [row[x*4:(x+w_)*4] for row in rows[y:y+h]]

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

    def capture(self, path):
        self.mouse(self.center("status-bar"))
        subprocess.run(["powershell.exe", "-NoProfile", "-File", "tests/editor_capture.ps1", str(self.hwnd), path],
                       cwd=ROOT, check=True, creationflags=subprocess.CREATE_NO_WINDOW)
        return pixels(path)

    def shot(self, path):
        width, height, rows = self.capture(path)
        assert (width, height) == (1280, 720)
        x, y, w_, h_ = self.node("viewport-image")["rect"]
        colors = {bytes(row[col * 4:col * 4 + 3]) for row in rows[y + 10:y + h_ - 10:9]
                  for col in range(x + 10, x + w_ - 10, 9)}
        assert len(colors) > 16, f"uniform viewport in {path}"
        assert "FPS" in self.node("status-bar")["text"]


def run(exe, output, name, manifest, exercise):
    output.mkdir(exist_ok=True, parents=True)
    with socket.socket() as lease:
        lease.bind(("127.0.0.1", 0))
        address = lease.getsockname()
    with tempfile.TemporaryDirectory(prefix="RML window ", dir=output) as folder:
        folder = Path(folder)
        assets = folder / "UI assets"
        shutil.copytree(ROOT / "assets/ui/rml", assets)
        snapshot, report = folder / "dom snapshot.json", output / f"{name}.json"
        env = dict(validation_env(), VSB_RML_INPUT=str(snapshot.with_suffix(".input")), VSB_RML_INSPECT=str(snapshot), VSB_RML_ASSETS=str(assets))
        log = output / f"{name}.log"
        command = [exe, "--run", manifest, "--listen", f"127.0.0.1:{address[1]}",
                   "--config-dir", folder, "--width", "1280", "--height", "720", "--report", report, "--quiet"]
        with log.open("w", encoding="utf-8") as stream, subprocess.Popen(
                command, cwd=ROOT, env=env, stdout=stream, stderr=stream, creationflags=subprocess.CREATE_NO_WINDOW) as app:
            try:
                hwnd = find_window(app)
                assert user.GetDpiForWindow(hwnd) == 96
                window = Window(hwnd, snapshot)
                window.ready()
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
                if app.poll() is None:
                    app.kill()
    validation_log(log)
    result = json.loads(report.read_text(encoding="utf-8"))
    assert result["status"] == "ok" and not result["validation_errors"], result
    print(f"{name}: SyncVal clean through shutdown", flush=True)

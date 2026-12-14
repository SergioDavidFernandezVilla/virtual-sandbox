"""Windows integration for RmlUi controls, GPU resources and pixel parity."""
import hashlib
from pathlib import Path
import shutil
import sys
import tempfile
import time

from rml_driver import run
from rml_driver import wait
from pbr_smoke import ROOT, SHOWCASE, render, gray_png
from render_smoke import pixels


def ctrl(window, key):
    window.key(ord(key), ctrl=True)


def exercise(window, client, assets, output, neural):
    def state():
        return client.call("get_state", include_scene=True)

    def node(name):
        return wait(lambda: window.dom()["elements"].get(name), bool)

    def depth(n):
        wait(window.dom, lambda d: d["undo"] == n)

    def once(name, delta):
        before = node(name)["text"]
        window.drag(name, delta)
        depth(1)
        after = node(name)["text"]
        assert before != after, (name, before)
        for key, expected, steps in [("Z", before, 0), ("Y", after, 1), ("Z", before, 0)]:
            ctrl(window, key)
            depth(steps)
            assert node(name)["text"] == expected, (name, expected, node(name))
        assert not window.dom()["dirty"]

    def reload_ui():
        revision = window.dom()["revision"]
        window.click("menu-view")
        window.click("reload-ui")
        wait(window.dom, lambda d: d["revision"] == revision + 1)

    wait(state, lambda s: s["resolution"] != [1280, 720])
    window.verify_layout()
    headers = [node(k)["rect"] for k in ("outliner-header", "viewport-header", "inspector-header")]
    assert len({(y, h) for x, y, w, h in headers}) == 1
    x, y, w, h = node("status-message")["rect"]
    right = node("status-metrics")["rect"]
    assert x + w <= right[0] and right[0] + right[2] >= 1266
    assert node("view-chevron")["visible"]
    if neural:
        rate = "param-optimizer-learning_rate"
        once(rate, 25)
        window.click(rate)
        window.key(ord("1"))
        window.key(27)
        depth(0)
        window.click(rate)
        for key in (48, 190, 48, 50, 13):
            window.key(key)
        depth(1)
        assert node(rate)["text"] == "0.02"
        ctrl(window, "Z")
        depth(0)
        window.drag("split-bottom", 0, -152)
        time.sleep(.7)
        window.click("tab-profiler")
        initial = state()
        metrics = client.call("get_neural_metrics")
        window.click("btn-play")
        wait(lambda: node("playback-status")["text"], lambda s: s == "Play")
        assert node(rate)["disabled"]
        wait(lambda: client.call("get_neural_metrics"), lambda m: m["step"] >= 70)
        wait(lambda: node("loss-sparkline")["text"], lambda s: int(s.split()[-2]) > 12)
        assert "MSE" in node("profiler-metrics")["text"] and "ms" in node("gpu-bars")["text"]
        window.shot(output / "neural_sdf_train.png")
        x, y, w, h = node("loss-sparkline")["rect"]
        chart = pixels(output / "neural_sdf_train.png")[2][y+24:y+h]
        assert sum(row[4*col+1] > 160 for row in chart for col in range(x+7, x+w-7)) > w//2
        resources = window.dom()["resources"]
        vram = window.dom()["vram"]
        time.sleep(2)
        assert window.dom()["resources"][1] < resources[1] + 150
        assert window.dom()["vram"] <= vram + 16 * 1024 * 1024
        print("Play VRAM bytes", vram, window.dom()["vram"], flush=True)
        window.click("btn-stop")
        wait(lambda: node("playback-status")["text"], lambda s: s == "Edit")
        assert state()["passes"] == initial["passes"]
        assert client.call("get_neural_metrics") == metrics
    else:
        window.drag("split-right", -86)
        window.drag("split-bottom", 0, -80)
        time.sleep(.65)
        window.click("outliner-search")
        for c in "COP":
            window.key(ord(c))
        assert "entity-floor" not in window.dom()["elements"]
        window.click("entity-metal")
        window.click("outliner-search")
        ctrl(window, "A")
        window.key(8)
        wait(window.dom, lambda d: "entity-floor" in d["elements"])
        window.click("outliner-header")
        wait(window.dom, lambda d: d["selected"] == "metal")
        wait(lambda: node("asset-initial_2evsbnn"), lambda n: "ready" in n["classes"])
        assert "MLP" in node("asset-initial_2evsbnn")["text"]
        window.shot(output / "pbr_showcase.png")
        frame = pixels(output / "pbr_showcase.png")[2]
        ax, ay, aw, ah = node("view-chevron")["rect"]
        ink = [(xx, yy) for yy in range(ay, ay+ah) for xx in range(ax, ax+aw)
               if frame[yy][4*xx] > 140]
        assert 10 <= len(ink) < aw * ah // 2 and max(y for x, y in ink) >= ay + 4
        tx, ty, tw, th = node("asset-gray_2epng")["rect"]
        assert frame[ty+22][4*(tx+18):4*(tx+19)] == bytes([150, 150, 150, 255])
        x, y, w, h = node("viewport-image")["rect"]
        expected = render(EXE, output, "effective", SHOWCASE / "scene.vsb.toml", (w, h))
        assert window.dom()["viewport"]["overlays"]
        clean = output / "clean.png"
        client.call("step_and_capture", frames=4, reset_sim=True, out=str(clean))
        assert pixels(clean)[2] == expected
        window.click("viewport-overlays")
        wait(window.dom, lambda d: not d["viewport"]["overlays"])
        window.shot(output / "hidden.png")
        frame = pixels(output / "hidden.png")[2]
        window.click("viewport-overlays")
        assert [row[4*x:4*(x+w)] for row in frame[y:y+h]] == expected
        print("Exact viewport RGBA", w, h, flush=True)
        initial = state()
        window.click("visible-metal")
        depth(1)
        assert node("visible-metal")["text"] == "Off" and window.dom()["dirty"]
        ctrl(window, "Z")
        depth(0)
        once("transform-position-x", 28)
        window.click("pbr-albedo")
        once("pbr-albedo-r", -22)
        window.click("mode-pbr-albedo")
        once("pbr-albedo-h", 12)
        window.click("pbr-albedo")
        window.click("entity-emissive")
        window.click("pbr-emissive")
        once("pbr-emissive-hdr", 14)
        window.click("tree-create")
        depth(1)
        window.click("tree-delete")
        depth(2)
        ctrl(window, "Z")
        ctrl(window, "Z")
        depth(0)
        assert state()["scene"]["entities"] == initial["scene"]["entities"]
        initial = state()
        window.click("btn-play")
        wait(lambda: node("tree-create")["disabled"], bool)
        assert node("visible-metal")["disabled"]
        window.click("btn-stop")
        wait(lambda: node("playback-status")["text"], lambda s: s == "Edit")
        assert state()["scene"] == initial["scene"] and not window.dom()["dirty"]
        for group in range(5):
            sub = folder / f"group{group}"
            sub.mkdir()
            for i in range(15):
                (sub / f"sample {i}.png").write_bytes(gray_png(50 + group * 15 + i))
        wait(window.dom, lambda d: "asset-group4" in d["elements"])
        for group in range(5):
            window.click("asset-group" + str(group))
            wait(window.dom, lambda d: sum("ready" in v["classes"] for k, v in d["elements"].items()
                                          if k.startswith("asset-")) == 15)
            assert window.dom()["resources"][2] <= 64
            window.click("crumb-")
        wait(lambda: node("asset-gray_2epng"), lambda item: "ready" in item["classes"])
        assert window.dom()["resources"][2] == 64
        for layout in ("list", "grid"):
            window.click("assets-" + layout)
            assert "selected" in node("assets-" + layout)["classes"]
            reload_ui()
        window.click("assets-search")
        for c in "VSB":
            window.key(ord(c))
        assert "asset-gray_2epng" not in window.dom()["elements"]
        assert "asset-initial_2evsbnn" in window.dom()["elements"]
        ctrl(window, "A")
        window.key(8)
        for tab in ("console", "shader-errors", "profiler", "mcp", "assets"):
            window.click("tab-" + tab)
            assert node(tab)["visible"], tab
        assert "TCP" in node("mcp")["text"]
        window.resize(900, 550)
        time.sleep(.35)
        window.resize(1280, 720)
        reload_ui()
    assert not client.call("get_gpu_timings")["validation_errors"]


if __name__ == "__main__":
    EXE = Path(sys.argv[1]).resolve()
    out = ROOT / "build/phase5b-evidence" / EXE.parent.name
    out.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory(dir=out, prefix="Assets with spaces ") as temp:
        folder = Path(temp) / "pbr_showcase"
        shutil.copytree(SHOWCASE, folder)
        shutil.copy2(ROOT / "experiments/neural_sdf_train/initial.vsbnn", folder)
        shutil.copy2(ROOT / "experiments/hdri_data/assets/studio.hdr", folder)
        (folder / "gray.png").write_bytes(gray_png(150))
        shutil.copy2(ROOT / "experiments/hdri_data/assets/albedo.png", folder)
        run(EXE, out, "pbr_showcase", folder / "scene.vsb.toml", exercise)
    run(EXE, out, "neural_sdf_train", ROOT / "experiments/neural_sdf_train/experiment.toml", exercise)
    with tempfile.TemporaryDirectory(dir=out) as folder:
        isolated = Path(shutil.copy2(EXE, folder))
        assert not list(Path(folder).glob("*.dll"))
        for name, expected in [
            ("render_2d_smoke", "35b75ece6dfe6d7d1651a55561187c4836231461348503b25034ee766b654a03"),
            ("pbr_showcase", "788e0a0849858c016f326a4e47d30e303f52c9ac2c0fc301cf260fe0bf7104b7"),
        ]:
            rows = render(isolated, out, name + "-frame4", ROOT / "experiments" / name / "scene.vsb.toml", (697, 456))
            digest = hashlib.sha256(b"".join(rows)).hexdigest()
            print(name, digest)
            assert digest == expected

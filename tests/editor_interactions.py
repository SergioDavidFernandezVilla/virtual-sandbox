"""2D inspector and asset interactions shared by the visibility test."""
from rml_driver import wait


def interactions(win, call, scene, circle, fixture):
    def undo():
        win.key(ord("Z"), ctrl=True)

    original = circle()
    win.click("entity-green_circle")
    win.drag("transform-position-x", 25)
    assert circle() != original and scene()["undo_depth"] == 1
    win.click("transform-position-x")
    win.send(dict(type="text", text="0"))
    win.key(13)
    assert circle()["world_pos"][0] == 0 and scene()["undo_depth"] == 2
    undo()
    undo()
    assert circle() == original and not scene()["dirty"]
    win.click("remove-sprite")
    assert "sprite2d" not in circle()
    win.click("btn-add-component")
    win.click("option-add-sprite")
    assert circle()["sprite2d"]["kind"] == "quad" and scene()["undo_depth"] == 2
    undo()
    assert "sprite2d" not in circle()
    undo()
    assert circle() == original and not scene()["dirty"]
    win.click("tab-assets")
    wait(win.dom, lambda d: "ready" in d["elements"].get("asset-00_20new_20texture_2epng", {}).get("classes", ""))
    win.click("asset-00_20new_20texture_2epng")
    win.click("asset-assign")
    assert circle()["sprite2d"]["texture_file"] == "00 new texture.png"
    undo()
    assert circle() == original
    win.key(ord("Y"), ctrl=True)
    assert circle()["sprite2d"]["texture_file"] == "00 new texture.png"
    win.click("menu-file")
    win.click("file-hub")
    wait(lambda: win.node("modal-unsaved-changes")["visible"], bool)
    denied = call("load_experiment", path=str(fixture), error=True)
    assert "dialog" in denied["message"], denied
    win.key(27)
    assert scene()["dirty"]
    undo()
    count = len(scene()["entities"])
    win.click("asset-create")
    assert len(scene()["entities"]) == count + 1 and scene()["undo_depth"] == 1
    undo()
    assert len(scene()["entities"]) == count and not scene()["dirty"]
    win.drag("split-left", 12)
    win.drag("split-right", -16)
    win.drag("split-bottom", 0, -35)
    win.verify_layout()

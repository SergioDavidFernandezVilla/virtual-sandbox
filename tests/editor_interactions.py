"""Exercise the 1280 x 720 editor at 96 DPI using real window messages."""
import ctypes as c
from ctypes import wintypes as w
import shutil
import time

from editor_play import user, VIEW, INSPECTOR, RESET_LAYOUT


def interactions(hwnd, mouse, shot, call, scene, circle, fixture, evidence, root):
    def drag(x,y,u,v):
        for msg,a,b in [(512,x,y),(513,x,y),(512,x+9,y),(512,(x+u)//2,(y+v)//2),
                        (512,u,v),(514,u,v)]:
            pt = w.POINT(a,b)
            assert user.ClientToScreen(hwnd,c.byref(pt))
            assert user.SetCursorPos(pt.x,pt.y)
            assert user.PostMessageW(hwnd,msg,int(msg!=514 and (msg==513 or a!=x)),a | b<<16)
            time.sleep(.14)

    def undo():
        call("scene_command",ops=[{"op":"undo"}])

    mouse(531,309)
    original = circle()
    depth = scene()["undo_depth"]
    drag(1072,172,1108,172)
    assert circle()!=original and scene()["undo_depth"]==depth+1, circle()
    mouse(1034,172)
    assert circle()["world_pos"][0]==0 and scene()["undo_depth"]==depth+2
    undo()
    undo()
    assert circle()==original and not scene()["dirty"]
    print("XYZ drag and reset each recorded one command",flush=True)

    mouse(48,559)
    shutil.copyfile(evidence/"editor.png",fixture.parent/"00 new texture.png")
    time.sleep(1)
    mouse(304,588)
    time.sleep(.7)
    shot("thumbnail")
    drag(264,630,1080,324)
    assert circle()["sprite2d"].get("texture_file")=="00 new texture.png",circle()
    assert scene()["undo_depth"]==depth+1
    undo()
    assert circle()==original
    count = len(scene()["entities"])
    drag(264,630,704,357)
    assert len(scene()["entities"])==count+1 and scene()["undo_depth"]==depth+1,scene()
    undo()
    assert len(scene()["entities"])==count and not scene()["dirty"]
    mouse(85,143)
    print("Inspector assignment and viewport instantiation undone",flush=True)

    folder = fixture.parent/"experiments"
    folder.mkdir()
    textures = root/"experiments/hdri_data/assets"
    for file in ("albedo.png","studio.hdr"):
        shutil.copyfile(textures/file,folder/file)
    (folder/"z damaged.png").write_bytes(b"bad image")
    time.sleep(1.3)
    for _ in range(2):
        mouse(99,590)
        mouse(306,590)
        mouse(36,590)
    mouse(99,590)
    time.sleep(.8)
    mouse(85,143)
    (folder/"z damaged.png").unlink()
    time.sleep(1)
    # Hide the Inspector, then restore all columns and the Assets tray.
    mouse(*VIEW)
    mouse(*INSPECTOR)
    mouse(*VIEW)
    mouse(*RESET_LAYOUT)
    time.sleep(.8)
    mouse(85,143)
    mouse(99,590)
    time.sleep(.6)
    shot("editor-3-columns")
    from render_smoke import pixels
    width,height,rows = pixels(evidence/"editor-3-columns.png")
    assert (width,height)==(1280,720)
    assert rows[171][1030*4] > 95 and rows[171][1197*4+2] > 95
    assert len({bytes(row[254*4:255*4]) for row in rows[613:647]})>4
    assert not call("get_gpu_timings")["validation_errors"]
    print("Scope switches, thumbnails and refresh validated",flush=True)

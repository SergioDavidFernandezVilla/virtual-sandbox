"""Headless D32 ordering, PCF and deterministic RGBA with no editor module."""
import hashlib
from pathlib import Path
import shutil
import sys

from pbr_smoke import ROOT, render

SOURCE = ROOT / "experiments/neural_pbr_showcase"
SCENE = SOURCE / "scene.vsb.toml"


def main(exe):
    out = ROOT / "build" / "neural pbr smoke" / exe.parent.name
    out.mkdir(parents=True, exist_ok=True)
    isolated = out / exe.name
    shutil.copy2(exe, isolated)
    assert not (out / "vsb_rmlui.dll").exists()
    for label, digest in (
        ("render_2d_smoke", "35b75ece6dfe6d7d1651a55561187c4836231461348503b25034ee766b654a03"),
        ("pbr_showcase", "788e0a0849858c016f326a4e47d30e303f52c9ac2c0fc301cf260fe0bf7104b7"),
    ):
        rows = render(isolated, out, label, ROOT / "experiments" / label / "scene.vsb.toml", (697, 456))
        actual = hashlib.sha256(b"".join(rows)).hexdigest()
        print(label, actual, flush=True)
        assert actual == digest

    shutil.copytree(SOURCE, out / SOURCE.name, dirs_exist_ok=True)
    shutil.copytree(SOURCE.parent / "pbr_showcase", out / "pbr_showcase", dirs_exist_ok=True)
    source = SCENE.read_text()

    def draw(name, text):
        scene = out / SOURCE.name / (name + ".vsb.toml")
        scene.write_text(text)
        return render(isolated, out, name, scene, (320, 180), 2)

    original = draw("outside", source)
    assert original == draw("repeat", source)
    off = draw("off", source.replace("cast_shadows = true", "cast_shadows = false"))
    dark = sum(a[i] + 6 < b[i] for a, b in zip(original[110:], off[110:]) for i in range(0, len(a), 4))
    print("Darkened receiver pixels", dark, flush=True)
    assert dark > 20
    inside = source.replace("2.0, 3.4, 7.3", "-0.45, 1.26, 0.0").replace("0.0, 0.75, 0.0", "-1.45, 1.26, 0.0")
    assert draw("inside", inside) != draw("inside_empty", inside.replace("model =", "visible = false, model ="))

    # Move a sphere across the ring. With shadows and bloom disabled, the winning
    # opaque fragment must equal its isolated render byte for byte.
    base = source.replace("casts_shadow = true", "casts_shadow = false").replace("bloom_intensity = 0.22", "bloom_intensity = 0.0")
    base = base.replace("1.24, 1.0, 0.0", "0.65, 1.4, 0.0")
    hide = lambda text: text.replace("model =", "visible = false, model =")
    remove = lambda text: text.replace('name = "Rough ceramic"', 'name = "Rough ceramic"\nvisible = false')
    both, ring, mesh, background = [draw(k, v) for k, v in (
        ("both", base), ("ring", remove(base)), ("mesh", hide(base)), ("empty", hide(remove(base))))]
    count = [0, 0]
    for rows in zip(both, ring, mesh, background):
        for i in range(0, len(rows[0]), 4):
            p, r, m, b = [row[i:i+4] for row in rows]
            if r != b and m != b and r != m:
                assert p in (r, m)
                count[int(p == r)] += 1
    # Place a smaller glTF caster toward the sun. Restrict comparison to pixels
    # known to be copper in the isolated render and still visible with the caster.
    caster = base.replace("0.65, 1.4, 0.0]", "-0.7, 2.6, 1.34]\nscale = [0.62, 0.62, 0.62]")
    lit = draw("caster_lit", caster)
    shadow = draw("caster_shadow", caster.replace("casts_shadow = false", "casts_shadow = true")
                  .replace("cast_shadows = true", "cast_shadows = false"))
    received = 0
    for y in range(len(ring)):
        for x in range(len(ring[y]) // 4):
            i = 4*x
            if lit[y][i:i+4] == ring[y][i:i+4] != background[y][i:i+4]:
                received += shadow[y][i] + 5 < lit[y][i]
    print("Neural pixels receiving glTF shadow", received)
    assert received > 20
    print("Mesh and torus winners", count)
    assert min(count) > 20


if __name__ == "__main__":
    main(Path(sys.argv[1]).resolve())

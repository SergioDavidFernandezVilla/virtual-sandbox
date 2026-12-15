"""Compile and validate every production surface shader permutation."""
from pathlib import Path
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
out = Path(sys.argv[1]) / "surface-spv"
out.mkdir(exist_ok=True, parents=True)


def check(name, stage, native=False, selected=False):
    flags = (["-DNATIVE_HALF"] if native else []) + (["-DSELECTION"] if selected else [])
    path = out / (name + "".join(flags) + ".spv")
    subprocess.run(["slangc", root / "src/sandbox" / (name + ".slang"),
                    "-target", "spirv", "-profile", "spirv_1_5", "-emit-spirv-directly",
                    "-entry", stage + "Main", "-stage", stage, "-fvk-use-entrypoint-name",
                    "-matrix-layout-column-major", *flags, "-o", path], check=True)
    subprocess.run(["spirv-val", "--target-env", "vulkan1.3", path], check=True)
    code = subprocess.check_output(["spirv-dis", path], text=True)
    if selected:
        assert "_color Location 0" in code and "_coverage Location 1" in code
    if native:
        for op in ("OpTypeFloat 16", "OpCapability UniformAndStorageBuffer16BitAccess",
                   "OpDot %half", "OpFDiv %v4half", "OpExtInst %v4half", "ArrayStride 16"):
            assert op in code, (path, op)
        assert any("OpExtInst %v4half" in line and " Exp " in line for line in code.splitlines())
        assert "UnpackHalf2x16" not in code and "OpFConvert %v4float" not in code
    else:
        assert "OpCapability Float16" not in code
    print(path.name, code.count("OpDot %half"), "half dots", flush=True)


for vertex in ("surfaceBox", "surfaceLight"):
    check(vertex, "vertex")
for half in (False, True):
    check("surfaceShadow", "fragment", half)
    for mask in (False, True):
        for fragment in ("surfaceInside", "surfaceOutside"):
            check(fragment, "fragment", half, mask)

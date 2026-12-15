"""Compare actual reduced Slang gradients to an independent central difference."""
import json
import math
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from pbr_smoke import ROOT, render

SOURCE = ROOT / "experiments/neural_sdf_train"


def reference(exe, model, mode):
    return subprocess.check_output([exe.with_name("virtualSandbox_gradient_reference.exe"),
                                    model, str(mode)], text=True)


def check(exe, mode, root, source_dir=SOURCE):
    xyz = source_dir != SOURCE
    folder = root / "experiments" / source_dir.name
    shutil.copytree(source_dir, folder)
    shutil.copytree(ROOT / "shaders/lib", root / "shaders/lib")
    manifest = folder / "experiment.toml"
    weight = 0.1 if mode == "combined" else 0.0
    source = manifest.read_text().replace("lambda_eikonal = 0.04" if xyz else "lambda_eikonal = 0.1", f"lambda_eikonal = {weight}")
    source = source.replace("learning_rate = 0.003" if xyz else "learning_rate = 0.01", "learning_rate = 0.0")
    manifest.write_text(source + """
[[pass]]
name = "audit"
type = "compute"
shader = "audit.slang"
inputs = ["partials","summary"]
outputs = ["summary"]
dispatch = [1,1,1]
""")
    shader = """
[[vk::binding(0)]] StructuredBuffer<float> partials;
[[vk::binding(1)]] RWStructuredBuffer<uint> summary;
[numthreads(1,1,1)]
void computeMain() {
"""
    if mode == "layout":
        shader += """
    summary[1] = asuint(0.25 + partials[40]);
    summary[2] = asuint(0.5);
    summary[8] = asuint(1.25);
    summary[9] = asuint(2.25);
    summary[10] = asuint(3.25);
    summary[11] = asuint(4.25);
    summary[12] = 1;
"""
    else:
        if xyz:
            values = subprocess.check_output([exe.with_name("virtualSandbox_3d_reference.exe"),
                                              str(weight), folder / "initial.vsbnn"], text=True).splitlines()
            assert len(values) == 14
        else:
            values = reference(exe, folder / "initial.vsbnn", weight).splitlines()
        shader += """
    float absolute = 0, relative = 0;
    uint failed = 0;
    for (uint k=0; k<500; ++k)
        if ((k>=497 || (k<192 && k%12>=10)) && partials[4*k]!=0) failed++;
"""
        if xyz:
            shader = shader.replace("k<500", "k<2020").replace("k>=497 || (k<192 && k%12>=10)",
                                                               "k>=2017 || (k<896 && k%28>=27)")
        for line in values:
            i, expected = line.split()
            shader += f"""
    {{
        float g = partials[4*{i}], ref = {expected};
        float diff = abs(g-ref);
        absolute = max(absolute,diff);
        relative = max(relative,diff/max(abs(ref),{1e-12 if xyz else 5e-5}));
        if (!isfinite(g) || diff>{1e-6 if xyz else 5e-5}+0.005*abs(ref) || (abs(ref)>5e-5 && g*ref<=0))
            failed++;
    }}
"""
        shader += """
    summary[3] = asuint(absolute);
    summary[4] = asuint(relative);
    summary[5] += failed;
"""
    (folder / "audit.slang").write_text(shader + "}\n")
    for steps in ([1, 2] if mode == "layout" else [1]):
        render(exe, root, mode+str(steps), manifest, (128, 96), steps, True)
        log = max((root / "telemetry").glob("*.jsonl"), key=lambda p: p.stat().st_mtime_ns)
        row, = [x for x in map(json.loads, log.read_text().splitlines()) if x["event"] == "render_batch"]
        m = row["gpu"]["neural"]
        assert m["step"] == steps and m["nan_inf_count"] == 0, m
        if mode == "layout":
            assert [m[key] for key in ("loss", "grad_norm", "data_loss", "eikonal_loss",
                                      "mean_grad_norm", "mean_eikonal_err", "has_nan_inf")] == [
                                          .25, .5, 1.25, 2.25, 3.25, 4.25, True], m
        else:
            assert math.isfinite(m["min"]) and math.isfinite(m["max"])
            print("lambda", weight, "weights", len(values), "max absolute", m["min"], "max relative", m["max"])


if __name__ == "__main__":
    executable = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(prefix="GPU gradient ", dir=executable.parent) as temp:
        check(executable, sys.argv[2], Path(temp))

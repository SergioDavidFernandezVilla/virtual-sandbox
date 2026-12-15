"""Exercise the real Slang network, checking raw outputs on GPU with a test-only pass."""
import json
import math
import zlib
from neural_gpu import reference
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from pbr_smoke import ROOT, render, validation_env, validation_log
from render_smoke import pixels

SOURCE = ROOT / "experiments/neural_sdf_train"


def fixture(temp, exe):
    folder = Path(temp)
    model = folder / "experiments/neural_sdf_train"
    shutil.copytree(SOURCE, model)
    shutil.copytree(ROOT / "shaders/lib", folder / "shaders/lib")
    subprocess.run([exe.with_name("virtualSandbox_neural_tests.exe"), "reference", model / "expected.bin"],
                   check=True)
    # Compare the generic library evaluator to the same independent CPU values.
    (model / "generic.slang").write_text("""
#include "../../shaders/lib/neural_mlp.slang"
[[vk::binding(0)]] StructuredBuffer<float> weights;
[[vk::binding(1)]] RWStructuredBuffer<float> samples;
[numthreads(64,1,1)]
void computeMain(uint i:SV_DispatchThreadID, uint lane:SV_GroupIndex) {
    float2 p = (float2(i%16,i/16)+0.5)/8.0-1.0;
    samples[80*i+78] = inferXY(weights,p,lane,64,0);
}
""")
    # Compare all 256 FP32 predictions, all 520 model words and both Adam moments
    # on device. Only the scalar maximum and mismatch count leave the GPU.
    (model / "audit.slang").write_text("""
[[vk::binding(0)]] StructuredBuffer<float> samples;
[[vk::binding(1)]] StructuredBuffer<float> expected;
[[vk::binding(2)]] StructuredBuffer<uint> weights;
[[vk::binding(3)]] StructuredBuffer<uint> original;
[[vk::binding(4)]] StructuredBuffer<uint> moments;
[[vk::binding(5)]] RWStructuredBuffer<uint> summary;

[numthreads(1,1,1)]
void computeMain() {
    if (summary[0] != 0) return;
    uint mismatch = 0;
    float error = 0;
    for (uint i=0; i<520; ++i) mismatch += uint(weights[i] != original[i]);
    for (uint i=0; i<1000; ++i) mismatch += uint(moments[i] != 0);
    for (uint i=0; i<256; ++i) {
        error = max(error, abs(samples[80*i+42]-expected[i]));
        error = max(error, abs(samples[80*i+78]-expected[i]));
        mismatch += uint(!isfinite(samples[80*i+78]));
    }
    summary[3] = asuint(float(mismatch));
    summary[4] = asuint(error);
}
""")
    manifest = model / "experiment.toml"
    text = manifest.read_text().replace("[buffers]", """[buffers]
expected = {stride=4, init_file="expected.bin"}
original = {stride=4, init_file="initial.vsbnn"}""")
    manifest.write_text(text + """
[[pass]]
name = "generic"
type = "compute"
shader = "generic.slang"
inputs = ["weights","samples"]
outputs = ["samples"]
dispatch = [4,1,1]

[[pass]]
name = "audit"
type = "compute"
shader = "audit.slang"
inputs = ["samples","expected","weights","original","moments","summary"]
outputs = ["summary"]
dispatch = [1,1,1]
""")
    return manifest


def headless(exe, out):
    with tempfile.TemporaryDirectory(prefix="neural check ", dir=out) as temp:
        checked = fixture(temp, exe)
        log = out / "mcp-neural.log"
        with log.open("w") as stream, subprocess.Popen(
            [exe,"--headless","--mcp","--width","320","--height","240"], cwd=ROOT,
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=stream, text=True, env=validation_env()
        ) as proc:
            def call(name, **args):
                request = dict(jsonrpc="2.0", id=1, method="tools/call", params=dict(name=name,arguments=args))
                print(json.dumps(request),file=proc.stdin,flush=True)
                reply = json.loads(proc.stdout.readline())["result"]
                assert not reply["isError"], reply
                return json.loads(reply["content"][0]["text"])
            try:
                assert not call("load_experiment",path=str(checked))["shader_errors"]
                audit = call("get_neural_metrics")
                assert audit["step"] == audit["min"] == audit["nan_inf_count"] == 0
                assert audit["max"] < 1e-4, audit
                print("GPU max absolute error",audit["max"],"reset mismatches",audit["min"])
                assert not call("load_experiment",path=str(SOURCE / "experiment.toml"))["shader_errors"]
                graph = call("get_render_graph",limit=16)
                assert graph["pass_count"] == 11 and graph["barriers"]["buffer"] > 0
                def run():
                    trajectory = []
                    for step in (0,1,4,16,64,128,256,512,1024):
                        if step:
                            result = call("step_and_capture",frames=step-trajectory[-1]["step"])
                            assert not result["validation_errors"]
                        m = call("get_neural_metrics")
                        assert m["step"] == step and m["nan_inf_count"] == 0 and m["min"] < m["max"], m
                        assert m["has_nan_inf"] is False and m["loss"] == m["total_loss"]
                        assert m["mean_eikonal_abs_err"] == m["mean_eikonal_err"]
                        assert all(math.isfinite(v) for v in m.values())
                        assert m == call("get_neural_metrics")
                        trajectory.append(m)
                    assert trajectory[-1]["loss"] < trajectory[0]["loss"] * .25
                    return trajectory
                curve = run()
                print(json.dumps(curve,indent=2))
                assert not call("reload_experiment",reload_assets=True)["shader_errors"]
                assert run() == curve
                assert not call("reload_experiment",reload_assets=True)["shader_errors"]
                edit = call("set_params", **{"pass":"objective", "values":{"lambda_eikonal":0.0}})
                assert not edit["invalid"], edit
                control = run()
                for key in ("data_loss","eikonal_loss"):
                    assert sum(m[key] for m in curve[-3:]) < sum(m[key] for m in curve[:3])
                assert abs(curve[-1]["mean_grad_norm"]-1) < .05
                assert curve[-1]["mean_eikonal_err"] < min(.05,control[-1]["mean_eikonal_err"])
                assert control[-1]["loss"] == control[-1]["data_loss"]
                print("Control",control[-1])
                (out / "control.json").write_text(json.dumps(control,indent=2))
                assert not call("get_gpu_timings")["validation_errors"]
                (out / "curve.json").write_text(json.dumps(curve,indent=2))
            finally:
                proc.stdin.close()
                proc.wait(timeout=15)
            assert proc.returncode == 0
        validation_log(log)
        manifest = checked.parent / "experiment.toml"
        original = (SOURCE / "experiment.toml").read_text()
        dense = []
        for i, weight in enumerate((.1,.1,0.0)):
            manifest.write_text(original.replace("lambda_eikonal = 0.1", f"lambda_eikonal = {weight}"))
            model = out / f"trained {i}.vsbnn"
            log = out / f"export{i}.log"
            with log.open("w") as stderr:
                subprocess.run([exe,"--headless","--run",manifest,"--frames","1024","--quiet",
                                "--save-model",model], check=True, stderr=stderr, env=validation_env())
            validation_log(log)
            data = model.read_bytes()
            assert data[:8] == b"VSBN\x02\0\0\0"
            assert int.from_bytes(data[96:100],"little")==zlib.crc32(data[:96]+bytes(4)+data[100:])
            if i==1:
                assert data == (out / "trained 0.vsbnn").read_bytes()
            values = list(map(float,reference(exe, model, "dense").split()))
            assert all(map(math.isfinite,values))
            dense.append(values)
        print("Dense 128x128",dense)
        assert dense[0]==dense[1] and abs(dense[0][2]-1)<.05 and dense[0][3]<min(.05,dense[2][3])
        shutil.copyfile(out / "trained 0.vsbnn", manifest.parent / "initial.vsbnn")
        manifest.write_text(original.replace("learning_rate = 0.01","learning_rate = 0.0"))
        reloaded = render(exe,out,"reloaded",manifest,(697,456),1)
    for i in range(2):
        rows = render(exe,out,"trained"+str(i),SOURCE/"experiment.toml",(697,456),1024,True)
        assert rows == reloaded
        if i: assert rows == pixels(out/"trained0.png")[2]
    events = sorted((out / "telemetry").glob("*.jsonl"),key=lambda f:f.stat().st_mtime_ns)
    batches = []
    for file in events[-2:]:
        batch, = [x for x in map(json.loads,file.read_text().splitlines()) if x["event"]=="render_batch"]
        gpu = batch["gpu"]
        assert all(gpu["passes_ms"][name] > 0 for name in ("forward","backward","optimizer","render"))
        m = gpu["neural"]
        assert m["loss_initial"] == curve[0]["loss"] and m["loss_final"] == curve[-1]["loss"]
        assert m["steps"] == 1024 and m["nan_inf_count"] == 0 and isinstance(m["cooperative_matrix"],bool)
        batches.append(m)
    assert batches[0] == batches[1]
    print("Identical continuous runs, clean SyncVal",events[-1],gpu)


if __name__ == "__main__":
    output = ROOT / "build/phase6a-neural" / Path(sys.argv[1]).resolve().parent.name
    output.mkdir(parents=True,exist_ok=True)
    headless(Path(sys.argv[1]).resolve(),output)

# virtualSandbox benchmarks

**All Release measurements on this page ran with `VK_LAYER_KHRONOS_validation` enabled and synchronization validation active.** The [Vulkan constructor](../src/rhi/VulkanContext.cpp) enables both in Release and Debug. A Release diagnostic run with `VK_LOADER_DEBUG=layer` exited with code `0`, and the loader printed `Insert instance layer "VK_LAYER_KHRONOS_validation"`. Timed runs disabled the loader's additional diagnostic logging.

## Phase 6D

Run `python -B scripts/neural_pbr_benchmark.py build/release/virtualSandbox.exe` on the Radeon 780M with a visible 96 DPI desktop. Each scenario records 30 warmup frames followed by 90 samples. Play starts after 60 additional setup frames. Edit selection starts at frame 5. The driver checks the playback and neural selection flags, full execution, nonzero shadow and Forward intervals, and one DOM update per window frame. The window is 1280×720 with an 816×454 viewport. Headless uses 1280×720. The 768² map, full 3×3 PCF, model and camera are unchanged. The showcase changes only step_relaxation from 0.75 to 1.3. The shader caps shadow steps at 36 instead of 40 and bounds convergence at 1–1.25 times the 0.003 local threshold.

The published 6C figure of **10.45 FPS and 91.217 ms** was Edit without selection. The old script explicitly checked that Play was off. The separately observed selected Edit figure was about **8 FPS and 134.95 ms**. Their difference of 43.73 ms estimated selection overhead. The original table did not isolate composition or benchmark Play.

### Full redraw on Radeon 780M

The A/B run used an isolated Release build of 74c70d9 with the same CSV timers and benchmark selection control, followed by 6D. Each build loaded its own Slang sources and scene. GPU columns show p50 / p95 in milliseconds. FPS is the reciprocal of mean host frame time including presentation. Overlay spans viewport composition and binding. Rest subtracts the three measured intervals per frame before percentile calculation. Timings exclude startup and shader compilation.

| Scenario | Phase | FPS | GPU | Neural shadow | Neural Forward | Overlay | Rest | VRAM MiB | Double DOM updates |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Headless | 6C | 5.81 | 170.395 / 174.462 | 24.753 / 25.272 | 144.976 / 148.916 | 0 / 0 | 0.627 / 0.677 | 36 | 0 |
| Headless | 6D | 120.35 | 7.125 / 7.305 | 0.959 / 1.042 | 5.611 / 5.755 | 0 / 0 | 0.523 / 0.635 | 36 | 0 |
| Play | 6C | 10.53 | 91.001 / 91.885 | 24.956 / 25.533 | 64.816 / 65.504 | 0 / 0 | 1.167 / 1.523 | 100 | 0 |
| Play | 6D | 75.29 | 8.560 / 10.380 | 2.435 / 2.872 | 5.662 / 6.848 | 0 / 0 | 0.527 / 0.907 | 100 | 0 |
| Edit | 6C | 10.52 | 90.937 / 92.382 | 24.989 / 25.482 | 64.774 / 65.810 | 0.473 / 0.800 | 0.689 / 0.803 | 100 | 0 |
| Edit | 6D | 81.94 | 7.653 / 10.118 | 2.046 / 2.740 | 4.980 / 6.457 | 0.066 / 0.274 | 0.519 / 0.832 | 100 | 0 |
| Edit selected | 6C | 6.61 | 146.422 / 147.881 | 24.882 / 25.431 | 64.889 / 65.599 | 56.126 / 56.791 | 0.678 / 0.738 | 100 | 0 |
| Edit selected | 6D | 65.84 | 10.107 / 10.849 | 2.599 / 2.994 | 6.523 / 7.187 | 0.098 / 0.123 | 0.925 / 0.981 | 100 | 0 |

Selected composition fell from 56.126 to 0.098 ms. The 6D mask write is included in Forward. The selected and unselected runs also differ in shadow time, so their total difference cannot be attributed solely to selection. All four runs met their frame targets. The editor reported 100 MiB after each of three Hub → Workspace → Reload UI cycles. Validation used the application SyncVal feature with VK_LAYER_ENABLES unset.

### Fidelity and numeric checks

Render frame 4 of the same showcase with each revision using `--headless --frames 4 --width 1280 --height 720 --out <image.png>`. Run `python -B scripts/neural_pbr_benchmark.py --compare <6c.png> <6d.png>` on the two outputs. Against the pre-change FP32 render, RGB PSNR was **53.387 dB** and absolute mean errors were **0.0547 / 0.0657 / 0.0853** in 8-bit channel units. The two revisions produce slightly different pixels. At 320×180, comparing the isolated ring with the empty scene in the bloom-free test gave 5,839 covered pixels in 6C and 5,855 in 6D, with 16 changed pixels and intersection over union of 0.99727.

| Pixel test | 6C | 6D |
|---|---:|---:|
| Mesh wins | 1,850 | 1,854 |
| Torus wins | 137 | 139 |
| Receiver darkened | 192 | 191 |
| Torus receives glTF shadow | 676 | 675 |

The GPU test compares 4,096 fixed inputs with the CPU model. The largest Fourier discrepancy was 8.10623e-6 before rounding and 0.000488281 after half rounding. Native half distance error reached 0.00252706 with mean 0.000331207. Forced FP32 reached 4.17233e-7 with mean 5.38099e-8. All samples were finite. A separate dense CPU scan found 56 first hits across 81 rays with no missed crossings in that corpus. Learned fields do not guarantee a global distance bound.

Run `python -B tests/surface_spirv.py build/release` or substitute build/debug. The native modules use 16-bit uniform access, half dot products and vector half exponential and division. The 488 half dots in the shadow module and 976 in Forward are static SPIR-V counts. Driver scalar cache use and register allocation require hardware profiling.

## Phase 6C

The [hybrid scene](../experiments/neural_pbr_showcase/scene.vsb.toml) uses a 768×768 D32 shadow map for the 780M. The original PBR fixture retains its 2048² map. Both use 3×3 PCF. Forward and the visible selection mask allow 64 steps. Shadows allow 40, with the same 0.003 local hit threshold and 0.75 relaxation. The shadow comparison uses a 0.001 depth bias and a 0.025 world normal offset.

### Reproducing the model

The included torus is the 4,432-byte FP16 export in the Phase 6B table, SHA-256 `420956e68fe6e2afe46e3e768955900d93108103359566605b073163bacaff16`. With the original CSG manifest, fixed initial weights and MT19937 seed 61, run the following from the repository root after building Release. The training harness works in a temporary directory and converts the FP32 checkpoint at zero learning rate. Compare the final digest on the reference adapter and toolchain.

~~~powershell
@'
from pathlib import Path
import hashlib, sys, tempfile
sys.path.insert(0, "tests")
from neural_3d_smoke import setup, train
exe = Path("build/release/virtualSandbox.exe").resolve()
with tempfile.TemporaryDirectory(dir=exe.parent) as tmp:
    folder = setup(Path(tmp))
    fp, *_ = train(exe, folder, "trained", 24576, 8)
    half, *_ = train(exe, folder, "half", 1, 1, model=fp, dtype="fp16")
    payload = half.read_bytes()
    print(hashlib.sha256(payload).hexdigest())
    assert payload == Path("experiments/neural_pbr_showcase/torus.vsbnn").read_bytes()
'@ | python -B -
~~~

### Frame timings

Run `python -B scripts/neural_pbr_benchmark.py build/release/virtualSandbox.exe` on a visible 96 DPI desktop. The benchmark discards 30 warmup frames and measures 90 frames with full redraw in both modes. The editor uses a 1280×720 window with an 816×454 viewport in Edit and default guides. The headless target is 1280×720. The opt-in `VSB_BENCH_REDRAW` setting forces evaluation of the unchanged scene only when frame CSV capture is enabled. GPU columns show p50 / p95 in milliseconds. The remainder subtracts the two neural intervals from each submission before calculating percentiles.

| Radeon 780M Release | FPS | GPU | Neural shadow | Neural Forward | Remaining GPU | VRAM |
|---|---:|---:|---:|---:|---:|---:|
| Headless | 5.71 | 172.838 / 178.590 | 25.068 / 26.351 | 146.600 / 152.442 | 1.006 / 1.438 | 36 MiB |
| RmlUi Edit | 10.45 | 91.217 / 94.368 | 24.919 / 25.769 | 64.967 / 67.438 | 1.428 / 1.992 | 100 MiB |

The editor recorded one DOM update per measured frame. The separate selection and reload test reported 100 MiB in each of three Hub → Workspace → Reload UI cycles. Measurements cover observed allocation budgets and do not prove absence of suballocation leaks. SyncVal reported zero errors with VK_LAYER_ENABLES unset.

A draw-uniform index reduced headless Forward median time from 172.773 to 146.600 ms on this setup. The 33.3 ms frame target remains unmet. The shader unpacks FP16 pairs and accumulates in FP32. The dominant cost is repeated field evaluation in the projected box.

At 320×180 the isolated overlap test counted 1,850 mesh wins and 137 neural wins. The caster toggle darkened 192 lower-frame pixels and a glTF sphere darkened 676 visible neural pixels. Debug and Release matched the original frame-four 697×456 RGBA hashes with the UI DLL absent.

## Phase 6B

Run `python -B tests/neural_3d_smoke.py build/release/virtualSandbox.exe` and repeat with Debug. These measurements use the Radeon 780M, a 27 → 32 → 32 → 1 SiLU MLP, four Fourier bands, h = 1/128 and 24,576 Adam steps at K = 8. The base learning rate is 0.003 with inverse step decay after 8,192 updates. GPU metrics use a fixed held-out batch. The independent FP64 audit uses seed 117, 4,096 surface points and 4,096 volume points. All rows had zero NaN and Inf counts.

| Target | λ | Data MSE | Eikonal MSE | Surface MAE | Mean gradient norm | GPU mean absolute error | Independent mean absolute error |
|---|---:|---:|---:|---:|---:|---:|---:|
| Hollow torus | 0 | 0.00001529 | 0.023905 | 0.001507 | 0.979615 | 0.086876 | 0.068953 |
| Hollow torus | 0.04 | 0.00004300 | 0.009384 | 0.004855 | 0.996223 | 0.046010 | 0.037117 |
| glTF viewer cube | 0.04 | 0.00003273 | 0.005218 | 0.003442 | 0.984908 | 0.045460 | 0.046530 |

The regularizer reduced the GPU mean absolute norm error by 47% while increasing surface MAE by 0.00335. Both CSG surface errors stayed below 0.01. The GPU gradient tests read the final sum after four workgroup partials for 14 weights and biases. Against central FP64 differences at δ = 1e−5 and 5e−6, maximum absolute and relative errors were 1.49e−8 and 7.16e−6 for λ = 0, and 5.36e−8 and 3.43e−5 for λ = 0.1.

At 1,024 steps, K = 1, 4 and 8 gave identical metrics and SHA-256 `0876967b855c05c3bd551ed9f2c8d391d4cb02fcf27123f9c2e81d4b538e1d74` in both builds. The converged torus exports also matched across builds and after reload with zero learning rate.

| Format | Bytes | Surface MAE | Independent gradient error | SHA-256 |
|---|---:|---:|---:|---|
| FP32 | 8,208 | 0.00485479 | 0.03711730 | `53bd1e449d25995732a1500ed839138fd7f87eec66cc76da62e4f56a97bab73f` |
| FP16 | 4,432 | 0.00486460 | 0.03711618 | `420956e68fe6e2afe46e3e768955900d93108103359566605b073163bacaff16` |

FP16 increased surface MAE by 0.00000981 and reduced independent gradient error by 0.00000112. The test limits increases to 0.001 and 0.005 respectively. The GPU mean absolute error after FP16 reload was 0.045991.

### Adam throughput

Run `python -B scripts/neural_3d_benchmark.py build/release/virtualSandbox.exe` on a visible 96 DPI desktop. The default Y slice at zero uses an 816×454 render target in both modes and a 1280×720 RmlUi window. The first 256 steps warm up the GPU. Each row covers the next 1,024 steps, giving 1,024, 256 or 128 measured frames. Steps/s uses the sum of host frame durations. GPU times span the submission including visualization. The CSV records memory every 30 frames. SyncVal reported zero errors in all six runs without VK_LAYER_ENABLES.

| Mode | K | Steps/s | FPS | GPU p50 ms | GPU p95 ms | VRAM first/peak/last MiB | Double DOM updates |
|---|---:|---:|---:|---:|---:|---:|---:|
| Headless | 1 | 349.93 | 349.93 | 2.039 | 2.090 | 40/40/40 | — |
| Headless | 4 | 971.66 | 242.91 | 2.687 | 3.657 | 40/40/40 | — |
| Headless | 8 | 1377.17 | 172.15 | 3.974 | 5.094 | 40/40/40 | — |
| RmlUi | 1 | 83.73 | 83.73 | 7.351 | 7.720 | 40/40/40 | 0 |
| RmlUi | 4 | 266.65 | 66.66 | 10.132 | 10.195 | 40/40/40 | 0 |
| RmlUi | 8 | 533.18 | 66.65 | 10.154 | 10.605 | 40/40/40 | 0 |

`tests/editor_neural_3d.py` separately loads the 24,576-step export and runs short Play sessions at learning rate 0.00003 for the three diagnostic captures. The profiler shows the new session's steps. Ray marching and the four-sample error view cost more per pixel than the single-prediction slice used for the table.

## Phase 6A · Neural SDF 2D

Run `python -B tests/neural_smoke.py build/release/virtualSandbox.exe` and repeat with Debug. The default 10→16→16→1 SiLU model starts from the same v1 payload in a v2 container. The spatial step is 1/128, the squared norm offset is 1e−8 and the learning rate is 0.01. Both configurations produced identical FP32 files after 1024 steps on the Radeon 780M. Reloading with a zero learning rate reproduced the trained image exactly. The regularized model SHA-256 was `722c7011856bed960f6535976b5627429ee4e650508316522ef85d77fab5bfc4`.

| Evaluation | λ | Step | Data MSE | Eikonal MSE | Mean spatial norm | Mean absolute norm error |
|---|---:|---:|---:|---:|---:|---:|
| GPU fixed grid | 0.1 | 0 | 0.15486048 | 0.28338683 | 1.169363 | 0.429076 |
| GPU fixed grid | 0.1 | 64 | 0.00058983 | 0.02959499 | 0.964831 | 0.123707 |
| GPU fixed grid | 0.1 | 256 | 0.00004396 | 0.00382056 | 0.997170 | 0.037120 |
| GPU fixed grid | 0.1 | 512 | 0.00002056 | 0.00268751 | 0.999682 | 0.028019 |
| GPU fixed grid | 0.1 | 1024 | 0.00001063 | 0.00173509 | 0.999106 | 0.021425 |
| GPU fixed grid | 0 | 1024 | 0.00001590 | 0.01336706 | 0.964398 | 0.078750 |
| CPU 128×128 | 0.1 | 1024 | 0.00001063 | 0.00228179 | 0.996266 | 0.021798 |
| CPU 128×128 | 0 | 1024 | 0.00001590 | 0.02308699 | 0.951772 | 0.087874 |

The CPU audit evaluates the exported weights in binary64 over the entire square. Both grids retain the same 320 supervised points for data MSE. The independent spatial error fell by 75.2% against the control. Adam showed small reversals, including an increase in Eikonal MSE from 0.1670 at step 1 to 0.1933 at step 4. The average error does not bound individual points near the circle center, where the target distance has no unique gradient.

The GPU gradient checks read 20 weights and biases after fixed-order reduction. Debug and Release gave the same maximum absolute and relative errors. With λ = 0 these were 2.98023e−8 and 4.36557e−6. With λ = 0.1 they were 3.30037e−8 and 5.05828e−5. See [the numerical test](ARCHITECTURE.md#neural-sdf-compute) for the near-zero denominator and tolerances.

### Release timing

Run `python -B scripts/benchmark.py --mode editor --exe build/release/virtualSandbox.exe` with the same 5C.3 setup below. The Radeon 780M ran three repetitions per mode, 120 warmup frames and 300 retained frames per repetition. CPU and GPU times are pooled p50/p95 in milliseconds. The window used FIFO at 200 Hz. All twelve reports including PBR were clean with SyncVal enabled and layer overrides cleared.

| Scene | Mode | FPS | CPU ms | GPU ms | VRAM MiB | RSS MiB |
|---|---|---:|---:|---:|---:|---:|
| neural_sdf_train | rmlui | 200.0 | 4.987/5.471 | 1.603/1.747 | 36 | 226 |
| neural_sdf_train | headless | 627.8 | 1.570/1.857 | 0.988/1.101 | 36 | 157 |

Compared with 5C.3, median GPU time rose by 0.411 ms in Play and 0.215 ms headless. The window retained its presentation rate. Headless throughput fell from 764.3 to 627.8 FPS. The graph executed for all 900 retained frames in each mode. Each of the 2160 recorded Play frames had one DOM update. Every nonzero device-local heap sample was 36 MiB. The separate panel tests also measured 36 MiB before and after two seconds of Play in both configurations.

## Phase 5C.3 · Single RmlUi editor, Release

Measured on Windows x64 with AMD Radeon 780M Graphics and FIFO at 200 Hz. The engine enabled synchronization validation. The harness cleared `VK_LAYER_ENABLES` and other layer overrides. No loader diagnostics, MCP polling, inspection or screenshots ran during timing.

```powershell
cmake --preset release
cmake --build --preset release
python -B scripts/benchmark.py --mode editor --exe build/release/virtualSandbox.exe
```

The harness alternates the default window and `--headless` across three repetitions. Each fresh process uses isolated configuration. The 1280 × 720 window displays an 816 × 454 image. Headless renders at the same image extent. PBR Edit keeps the default Vulkan guides enabled with no selection. It reuses the clean scene image and composites guides each frame. Neural Play starts through the transport action after 60 setup frames using `VSB_BENCH_PLAY` with the frame probe. The harness aligns neural samples by training step.

After discarding 120 warmup frames, each run contributes 300 frames. Pairs are pooled p50/p95 in milliseconds, memory values are medians and FPS uses total retained wall time. Each window recorded exactly one DOM update per retained frame. The initial layout can require an extra update before measurement. The FIFO ceiling limits the windowed FPS comparison. Headless PBR executes the full graph every frame.

| Scene | Mode | FPS | CPU ms | GPU ms | VRAM MiB | RSS MiB |
|---|---|---:|---:|---:|---:|---:|
| pbr_showcase | rmlui | 200.0 | 5.019/5.455 | 0.651/0.716 | 100 | 154 |
| pbr_showcase | headless | 827.6 | 1.163/1.456 | 0.540/0.563 | 36 | 95 |
| neural_sdf_train | rmlui | 200.0 | 5.002/5.412 | 1.192/1.555 | 36 | 194 |
| neural_sdf_train | headless | 764.3 | 1.278/1.521 | 0.773/0.867 | 36 | 131 |

| Scene | Mode | Graph frames | Graph ms | Acquire ms | Present ms | Wait ms | Wait / CPU |
|---|---|---:|---:|---:|---:|---:|---:|
| pbr_showcase | rmlui | 0 | — | 0.036/0.203 | 0.134/0.214 | 2.790/3.473 | 54.6% |
| pbr_showcase | headless | 900 | 0.536/0.559 | 0.000/0.000 | 0.000/0.000 | 0.759/0.853 | 63.6% |
| neural_sdf_train | rmlui | 900 | 0.922/0.951 | 0.103/0.160 | 0.128/0.188 | 2.051/2.672 | 40.9% |
| neural_sdf_train | headless | 900 | 0.742/0.836 | 0.000/0.000 | 0.000/0.000 | 1.001/1.110 | 77.0% |

| Scene | Panels | DOM | Layout | Update | Update 2 | Geometry | Vulkan | Sum | Double updates |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| pbr_showcase | 0.063/0.094 | 0.221/0.285 | 0.000/0.000 | 0.049/0.097 | 0.000/0.000 | 0.132/0.239 | 1.030/1.326 | 1.544/1.946 | 0 |
| neural_sdf_train | 0.052/0.066 | 0.217/0.258 | 0.000/0.000 | 0.492/0.661 | 0.000/0.000 | 0.344/0.467 | 0.867/1.326 | 2.021/2.445 | 0 |

Separate Release checks with `tests/editor_rmlui_viewport.py` measured **100, 100, 100 MiB** after three Hub → Workspace → Reload UI cycles. `tests/editor_rmlui_workflows.py` recorded 36 MiB and zero borrowed descriptors at each of four Hub returns. Neural Play held 36 MiB across the two-second panel check. These are device-local heap samples. The validation reports for the twelve timed processes and the editor checks contained zero validation errors. The harness writes per-process CSV and JSON, `summary.json` and `tables.md` under `build/bench/release/`.

## Historical migration reference · Route C (Ruta C), Phase 5B

The following comparison and its commands describe the earlier two-editor checkout. Use the current baseline above for reproduction on the single-editor build.

The comparison uses the working tree based on `2584c53` with the frame probes in this change. The host was Windows x64 at 200 Hz with a Ryzen 7 8700G, AMD Radeon 780M Graphics, AMD driver 26.11.2 (LLPC), Vulkan SDK 1.4.363.1 and Khronos validation layer 1.4.363. The engine enables synchronization validation in both builds. The harness removes layer overrides including `VK_LAYER_ENABLES` and disables loader diagnostics during timing.

Use Developer PowerShell x64, the SDK's `glslc` and `slangc`, and an unobstructed Windows desktop at 100% scaling. Leave the pointer idle while the harness operates Play. From the repository root run:

```powershell
cmake --preset debug
cmake --build --preset debug
cmake --preset release
cmake --build --preset release
python -B scripts/benchmark.py --mode editor --exe build/debug/virtualSandbox.exe
python -B scripts/benchmark.py --mode editor --exe build/release/virtualSandbox.exe
```

Each command writes per-process CSV traces, JSON engine reports, `summary.json` and `tables.md` under `build/bench/<configuration>/`. The [driver](../scripts/editor_benchmark.py) starts each case in a new process with an isolated configuration. Automatic shader reload, capture, MCP polling and DOM inspection are off. Driver and OS caches remain warm. Three repetitions run sequentially in ImGui, RmlUi, headless order, reversing that order on the middle repetition.

Both windows use 1280 × 720 drawable pixels and FIFO presentation. An isolated ImGui layout adjusts the two fixed dock sizes so both backends render `final` at **816 × 454**. The harness checks drawable and image extents and the actual swapchain mode. Headless uses the same image extent without a swapchain. PBR Edit settles for 60 frames before warmup. It normally reuses the final image while headless renders the full PBR graph on every step. The neural case starts from the bundled weights and uses the Play button in both windows. Headless advances directly. The harness aligns training runs by step.

Each run discards 120 warmup frames and retains 300 frames, giving 900 observations per row. Use `--warmup`, `--gpu-samples` and `--repeats` to change those counts. FPS is the number of retained frames divided by their combined duration. Paired values are **p50/p95 in milliseconds**, using nearest rank on the pooled samples. CPU measures wall time between completed loop iterations, including input, UI, driver work and waits. GPU brackets the submitted command buffer with Vulkan timestamps, including window composition. Graph time covers only recorded experiment passes. A dash indicates no sample. VRAM is median reported device-local heap usage from `VK_EXT_memory_budget`, which may include shared memory on this integrated GPU. RSS is median process resident memory. Both are sampled every 30 frames.

[FrameBenchmark](../src/rhi/FrameBenchmark.hpp) buffers bounded samples in memory when the harness sets `VSB_FRAME_CSV` for a finite standalone run. It reads timestamps after the existing fence and writes CSV after the loop. The trace also includes draw, slot wait and submit durations. The post-submit wait starts after `present` returns in a window. Wait / CPU divides summed wait time by summed frame time. GPU work can overlap host calls, so adding the GPU and wait columns would double count part of the interval.

For RmlUi, Panels covers `RmlEditor::panels` in RmlWorkspace, DOM covers `ShellDocument::refresh` in RmlPanels, Layout covers the explicit layout and fit blocks, and Update covers context processing, including internal layout. Geometry covers document rendering. Vulkan measures host recording in `RmlVulkanRenderInterface::render`. Sum uses the per-frame sum of these non-overlapping intervals before calculating percentiles. The trace records why fit triggered an extra update with bit flags for layout changes (1), image size changes (2) and hidden images (4).

### Debug

| Scene | Mode | FPS | CPU ms | GPU ms | VRAM MiB | RSS MiB |
|---|---|---:|---:|---:|---:|---:|
| pbr_showcase | imgui | 200.0 | 4.991/5.314 | 0.623/0.676 | 101 | 166 |
| pbr_showcase | rmlui | 96.8 | 9.837/17.054 | 0.512/0.560 | 100 | 164 |
| pbr_showcase | headless | 604.7 | 1.554/2.111 | 0.537/0.545 | 36 | 108 |
| neural_sdf_train | imgui | 200.0 | 4.981/5.405 | 1.206/1.578 | 37 | 203 |
| neural_sdf_train | rmlui | 69.2 | 13.642/20.237 | 1.494/1.539 | 36 | 201 |
| neural_sdf_train | headless | 562.2 | 1.710/2.376 | 0.953/0.957 | 36 | 141 |

| Scene | Mode | Graph frames | Graph ms | Acquire ms | Present ms | Wait ms | Wait / CPU |
|---|---|---:|---:|---:|---:|---:|---:|
| pbr_showcase | imgui | 0 | — | 0.098/0.189 | 0.091/0.224 | 2.486/2.950 | 46.7% |
| pbr_showcase | rmlui | 0 | — | 0.029/0.250 | 0.159/0.685 | 0.692/1.320 | 7.3% |
| pbr_showcase | headless | 900 | 0.533/0.541 | 0.000/0.000 | 0.000/0.000 | 0.785/0.842 | 48.1% |
| neural_sdf_train | imgui | 900 | 0.923/0.959 | 0.072/0.136 | 0.069/0.118 | 2.512/2.933 | 49.3% |
| neural_sdf_train | rmlui | 900 | 0.954/0.959 | 0.132/0.201 | 0.190/0.377 | 1.698/2.401 | 12.7% |
| neural_sdf_train | headless | 900 | 0.920/0.923 | 0.000/0.000 | 0.000/0.000 | 1.209/1.910 | 70.8% |

| Scene | Panels | DOM | Layout | Update | Update 2 | Geometry | Vulkan | Sum | Double updates |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| pbr_showcase | 0.402/0.737 | 1.754/3.067 | 0.000/0.000 | 3.140/6.039 | 0.000/0.000 | 1.768/3.430 | 0.912/1.711 | 8.037/14.496 | 0 |
| neural_sdf_train | 0.443/0.549 | 2.404/3.688 | 0.000/0.000 | 3.456/5.714 | 0.000/0.000 | 2.530/4.181 | 0.925/1.537 | 9.798/15.467 | 0 |

### Release

| Scene | Mode | FPS | CPU ms | GPU ms | VRAM MiB | RSS MiB |
|---|---|---:|---:|---:|---:|---:|
| pbr_showcase | imgui | 200.0 | 4.997/5.323 | 0.623/0.674 | 101 | 150 |
| pbr_showcase | rmlui | 200.0 | 4.999/5.230 | 0.516/0.552 | 100 | 144 |
| pbr_showcase | headless | 843.6 | 1.137/1.447 | 0.538/0.549 | 36 | 93 |
| neural_sdf_train | imgui | 200.0 | 4.989/5.543 | 1.206/1.586 | 37 | 188 |
| neural_sdf_train | rmlui | 200.0 | 4.962/5.459 | 1.195/1.500 | 36 | 182 |
| neural_sdf_train | headless | 644.9 | 1.504/1.731 | 0.953/0.957 | 36 | 129 |

| Scene | Mode | Graph frames | Graph ms | Acquire ms | Present ms | Wait ms | Wait / CPU |
|---|---|---:|---:|---:|---:|---:|---:|
| pbr_showcase | imgui | 0 | — | 0.093/0.197 | 0.112/0.195 | 4.041/4.465 | 80.2% |
| pbr_showcase | rmlui | 0 | — | 0.036/0.154 | 0.092/0.176 | 3.053/3.559 | 59.5% |
| pbr_showcase | headless | 900 | 0.534/0.545 | 0.000/0.000 | 0.000/0.000 | 0.754/0.801 | 64.0% |
| neural_sdf_train | imgui | 900 | 0.922/0.957 | 0.086/0.157 | 0.106/0.137 | 3.830/4.436 | 76.8% |
| neural_sdf_train | rmlui | 900 | 0.926/0.963 | 0.092/0.146 | 0.088/0.132 | 2.416/2.856 | 47.5% |
| neural_sdf_train | headless | 900 | 0.920/0.923 | 0.000/0.000 | 0.000/0.000 | 1.223/1.310 | 80.9% |

| Scene | Panels | DOM | Layout | Update | Update 2 | Geometry | Vulkan | Sum | Double updates |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| pbr_showcase | 0.054/0.074 | 0.219/0.274 | 0.000/0.000 | 0.015/0.526 | 0.000/0.000 | 0.082/0.383 | 0.945/1.269 | 1.490/2.214 | 0 |
| neural_sdf_train | 0.051/0.058 | 0.261/0.309 | 0.000/0.000 | 0.506/0.605 | 0.000/0.000 | 0.264/0.407 | 0.717/1.036 | 1.831/2.254 | 0 |

### Interpretation

The two Release editors reach the 200 Hz FIFO ceiling on both workloads. This bounds visible throughput and leaves the uncapped difference unknown. In Debug the measured RmlUi CPU intervals total 8.04 ms at the median for PBR and 9.80 ms for Neural. Their Release medians fall to 1.49 and 1.83 ms. The biggest reductions come from context update, DOM refresh and document rendering. Vulkan recording still costs 0.95 and 0.72 ms respectively in Release. The earlier 47–55 FPS observation did not repeat under these conditions. The paired results point to a substantial Debug cost. They give no evidence of a persistent second layout pass.

All 3,600 measured RmlUi frames had one context update. Each of the 12 complete RmlUi traces had two extra calls during setup, one with an initially hidden image and changed dimensions, and one following the viewport resize. Layout times below 0.0005 ms round to zero. The first context update includes internal layout work.

[FrameRenderer](../src/rhi/FrameRenderer.cpp) waits on the submitted fence after presentation whenever an experiment is active, even on cached PBR frames. In Release, PBR waits of 4.04 ms (ImGui) and 3.05 ms (RmlUi) accompany GPU spans of 0.62 and 0.52 ms. Neural waits of 3.83 and 2.42 ms accompany GPU spans near 1.20 ms. A fence measures outstanding queue and presentation dependencies as well as execution. The mismatch is consistent with FIFO pacing and image availability. The timestamps alone cannot attribute all of the difference to a specific driver stage.

For future work, trace acquire semaphore readiness and queue execution alongside the fence before estimating any throughput gain. The headless Neural case is a useful control because 80.9% of its Release wall time falls in the wait without presentation. Before attempting overlap, establish per-slot ownership of the mapped uniforms and descriptors that currently rely on completion, and account for training dependencies between frames. For UI work, profile Release Vulkan recording and the DOM changes that trigger expensive context updates.

### Probe cost

A separate PBR control alternated probes off/on, on/off and off/on in fresh 360-frame processes. The figures below are medians of the three CLI `avg_frame_ms` values per setting, including setup frames. This compares the same executable with `VSB_FRAME_CSV` absent and set. The small sample and run-to-run variation limit precision, especially under FIFO.

| Build | Mode | Off (ms) | On (ms) | Observed difference (ms) |
|---|---|---:|---:|---:|
| Debug | RmlUi | 9.041 | 9.154 | +0.113 |
| Debug | Headless | 1.584 | 1.593 | +0.009 |
| Release | RmlUi | 5.025 | 5.025 | 0.000 |
| Release | Headless | 1.141 | 1.168 | +0.027 |

The largest relative difference was 2.4% on the short Release headless workload. No correction was subtracted from the frame tables.

### Inspector check

The [bloom shader](../experiments/pbr_showcase/bloom_blur.comp) declares a `vec2 direction`. The [pipeline](../experiments/pbr_showcase/pipeline.toml) supplies (1, 0) for `bloom_horizontal` and (0, 1) for `bloom`. [RmlBindings](../src/editor/RmlBindings.cpp) uses the reflected vector length. DOM snapshots at Inspector widths of 244 and 330 pixels exposed X and Y for each pass. Both controls fit horizontally at the default width. The missing Z field is consistent with the two-component uniform.

## Historical headless and MCP measurements

### Environment and reproduction

The December 9, 2026 run used a local working tree based on `622e68c`, including unpublished ECS changes. To reproduce the figures, use a binary built from the audited revision. This repository contains the harness and the observed results.

| Component | Measurement environment |
|---|---|
| OS and CPU | Windows x64, AMD Ryzen 7 8700G |
| GPU and driver | AMD Radeon 780M Graphics, driver `26.11.2 (LLPC)` |
| SDK and validation | Vulkan SDK `1.4.363.1`, validation layer `1.4.363`, shaderc `v2026.4` |
| Toolchain | Developer PowerShell x64, MSVC `14.51.36231`, CMake `4.3.1-msvc1`, Ninja `1.13.2`, Python `3.14.2` |
| Measurement configuration | Release, headless, 1280 × 720, automatic hot reload disabled |

Run these commands from the repository root in Developer PowerShell x64:

```powershell
cmake --preset release
cmake --build --preset release
python scripts/benchmark.py --exe build/release/virtualSandbox.exe --mode gpu
python scripts/benchmark.py --exe build/release/virtualSandbox.exe --mode mcp
```

The [harness](../scripts/benchmark.py) writes raw samples and summaries to `build/bench/gpu.json` and `build/bench/mcp.json`. It also saves startup reports and PNGs in that directory. Both modes exited with code `0`. Percentiles use the nearest-rank method, `ceil(p × n)`, with `p` expressed as a fraction. MCP mode defaults to `127.0.0.1:17779`. Use `--port` to choose another available port.

### Per-pass GPU timestamps

Each experiment used one MCP stdio session. After the load frame and 30 warmup frames, the harness recorded 300 frames, requested one at a time without PNG output. Total GPU time spans the first to the last timestamp. Individual rows show the interval instrumented for each pass. The `init_particles` pass has `once = true` and runs at the start of `gpu_sim`, outside the sampling window.

| Experiment | Interval | p50 (GPU ms) | p95 (GPU ms) | p99 (GPU ms) |
|---|---|---:|---:|---:|
| `hello_sdf` | GPU total | 0.472 | 0.491 | 0.505 |
| `hello_sdf` | `sdf_march` | 0.325 | 0.340 | 0.342 |
| `hello_sdf` | `tonemap` | 0.146 | 0.159 | 0.163 |
| `gpu_sim` | GPU total | 0.439 | 0.466 | 0.480 |
| `gpu_sim` | `advance_particles` | 0.038 | 0.054 | 0.055 |
| `gpu_sim` | `update_particles` | 0.259 | 0.269 | 0.279 |
| `gpu_sim` | `tonemap` | 0.142 | 0.148 | 0.154 |

### Host time and wall time

Each value is the median of five fresh processes per experiment and mode. Each process starts, loads and compiles the experiment, renders one frame, writes a report, and exits. PNG mode also reads back and encodes the image. OS and driver caches remained in their normal state between launches.

**The host clock measures `avg_frame_ms` inside `FrameRenderer::draw`.** It includes CPU preparation and submission, GPU waits, timestamp collection, and the render copy in capture mode. Process wall time also includes startup, shader compilation, report writing, and PNG output when requested. [FrameRenderer.cpp](../src/rhi/FrameRenderer.cpp), [Engine.cpp](../src/rhi/Engine.cpp), [Report.cpp](../src/core/Report.cpp).

| Experiment | Output | Median `avg_frame_ms` (host ms) | Median wall time (ms) |
|---|---|---:|---:|
| `hello_sdf` | Report | 1.972 | 456.86 |
| `hello_sdf` | Report and PNG | 2.199 | 516.61 |
| `gpu_sim` | Report | 3.073 | 600.07 |
| `gpu_sim` | Report and PNG | 3.893 | 716.21 |

### MCP loopback latency

Clients called `get_state` over direct TCP with one request in flight per client. Each client initialized its session, sent one warmup request, and timed 100 calls from sending the request to decoding the JSON-RPC response. For the loaded variant, an auxiliary client submitted successive 20-frame `gpu_sim` batches without PNGs. Each combination ran once. All 4,200 measured requests completed without errors or timeouts, and the engine returned `validation_errors: []`.

| Read clients | Completed 20-frame batches | Measured replies | p50 RTT (ms) | p95 RTT (ms) | p99 RTT (ms) |
|---:|---:|---:|---:|---:|---:|
| 1 | 0 | 100 | 46.333 | 46.877 | 47.331 |
| 1 | 57 | 100 | 45.438 | 46.594 | 46.752 |
| 4 | 0 | 400 | 0.261 | 0.441 | 0.549 |
| 4 | 62 | 400 | 45.252 | 46.517 | 47.032 |
| 16 | 0 | 1,600 | 0.745 | 1.514 | 1.999 |
| 16 | 64 | 1,600 | 44.435 | 46.820 | 48.143 |

The unloaded single-client run was close to the listener's polling interval. Active sockets can wake the transport before that interval ends. Attributing the difference between runs to polling, main-thread scheduling, or the OS would require instrumenting those stages and repeating the runs in a different order. [TcpControlServer.cpp](../src/control/TcpControlServer.cpp), [Engine.cpp](../src/rhi/Engine.cpp).

### Reload recovery

Before the TCP runs, the harness copied `hello_sdf` to a temporary directory under `build/bench/`, inserted a deliberate error into the copy, and called `reload_experiment`. The engine returned a shader diagnostic and retained the experiment, its frame counter, and its passes. After restoring the file, the engine reloaded it and rendered frame `1` of the new instance without validation errors. This test covers recovery after a compilation error. Recovery from GPU device loss remains **unmeasured**.

### From Debug configure to the first PNG

The same local tree was measured from a fresh build directory with the toolchain already installed. The first three stages took **65.978 s** to produce the PNG, including dependency downloads during configure. Repository cloning and SDK and Visual Studio installation were outside the measured interval.

```powershell
cmake --preset debug -B build/quickstart-verify
cmake --build build/quickstart-verify
& ./build/quickstart-verify/virtualSandbox.exe --run experiments/hello_sdf/experiment.toml `
  --headless --frames 5 --out build/hello_sdf.png --report build/hello_sdf.json --quiet
```

| Stage | Fresh directory (s) | Repeat in the same directory (s) |
|---|---:|---:|
| Configure | 41.762 | 8.338 |
| Build | 23.483 | 5.564 |
| Startup, 5-frame render, report, and PNG | 0.733 | 0.707 |

All six invocations exited with code `0`. Both reports recorded `status: ok`, five frames, and empty shader and validation error arrays. The repeat reused downloaded sources, and Ninja rebuilt some SDL files.

### Scope

The figures come from one machine and one run per combination with Vulkan validation active. Headless measurements exclude ImGui composition and swapchain presentation. The TCP benchmark uses one experiment shared within one process. Wall times reflect the cache state at measurement time. The results apply to the workloads and resolutions in the tables.

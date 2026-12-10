# virtualSandbox benchmarks

**All Release measurements on this page ran with `VK_LAYER_KHRONOS_validation` enabled and synchronization validation active.** The [Vulkan constructor](../src/rhi/VulkanContext.cpp) enables both in Release and Debug. A Release diagnostic run with `VK_LOADER_DEBUG=layer` exited with code `0`, and the loader printed `Insert instance layer "VK_LAYER_KHRONOS_validation"`. Timed runs disabled the loader's additional diagnostic logging.

## Environment and reproduction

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

## Per-pass GPU timestamps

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

## Host time and wall time

Each value is the median of five fresh processes per experiment and mode. Each process starts, loads and compiles the experiment, renders one frame, writes a report, and exits. PNG mode also reads back and encodes the image. OS and driver caches remained in their normal state between launches.

**The host clock measures `avg_frame_ms` inside `FrameRenderer::draw`.** It includes CPU preparation and submission, GPU waits, timestamp collection, and the render copy in capture mode. Process wall time also includes startup, shader compilation, report writing, and PNG output when requested. [FrameRenderer.cpp](../src/rhi/FrameRenderer.cpp), [Engine.cpp](../src/rhi/Engine.cpp), [Report.cpp](../src/core/Report.cpp).

| Experiment | Output | Median `avg_frame_ms` (host ms) | Median wall time (ms) |
|---|---|---:|---:|
| `hello_sdf` | Report | 1.972 | 456.86 |
| `hello_sdf` | Report and PNG | 2.199 | 516.61 |
| `gpu_sim` | Report | 3.073 | 600.07 |
| `gpu_sim` | Report and PNG | 3.893 | 716.21 |

## MCP loopback latency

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

## Reload recovery

Before the TCP runs, the harness copied `hello_sdf` to a temporary directory under `build/bench/`, inserted a deliberate error into the copy, and called `reload_experiment`. The engine returned a shader diagnostic and retained the experiment, its frame counter, and its passes. After restoring the file, the engine reloaded it and rendered frame `1` of the new instance without validation errors. This test covers recovery after a compilation error. Recovery from GPU device loss remains **unmeasured**.

## From Debug configure to the first PNG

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

## Scope

The figures come from one machine and one run per combination with Vulkan validation active. Headless measurements exclude ImGui composition and swapchain presentation. The TCP benchmark uses one experiment shared within one process. Wall times reflect the cache state at measurement time. The results apply to the workloads and resolutions in the tables.

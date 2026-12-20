# virtualSandbox

A C++20 engine for running Vulkan 1.3 experiments defined in TOML, shaders, and assets. Open an experiment in the editor to adjust parameters and edit scenes, or run the same pipeline headlessly to produce a PNG and a JSON report. MCP can also control a local session.

## Documentation map

| Goal | Guide |
| --- | --- |
| Install dependencies and render the first scene | [Windows quickstart](#windows-quickstart) |
| Trace module boundaries and frame ownership | [Architecture](docs/ARCHITECTURE.md) |
| Set up experiment manifests and call MCP tools | [Sandbox specification](SANDBOX_SPEC.md) |
| Reproduce measurements and interpret their limits | [Benchmarks](docs/BENCHMARKS.md) |
| Run the regression suite for the build you changed | [Tests and benchmarks](#tests-and-benchmarks) |

Start with the headless smoke scene before trying the native editor or connecting
MCP. Keep the PNG and JSON report together for a reproducible run.

## Windows quickstart

Open **Developer PowerShell x64** for Visual Studio with a C++20 compiler, CMake 3.24 or later, and Ninja on `PATH`. Install the Vulkan SDK with `VK_LAYER_KHRONOS_validation`. The GPU must support Vulkan 1.3, dynamic rendering, Synchronization2, buffer device address, and descriptor indexing. The first configure downloads pinned dependencies from GitHub. Install `glslc` for GLSL and `slangc` for Slang, including the neural example. Both are needed for the full suite. Git supplies the tracked paths for the architecture map.

From the repository root, verify the validation layer, configure, and build:

```powershell
vulkaninfo --summary | Select-String VK_LAYER_KHRONOS_validation
cmake --preset debug
cmake --build --preset debug
```

Use the executable CMake just linked. With a fresh Debug cache, it is `build/debug/virtualSandbox.exe`. If your cache sets `CMAKE_RUNTIME_OUTPUT_DIRECTORY`, point `$exe` to the build's actual output directory.

```powershell
$exe = './build/debug/virtualSandbox.exe'
& $exe --help
& $exe --run experiments/hello_sdf/experiment.toml --headless --frames 5 `
  --out build/hello_sdf.png --report build/hello_sdf.json --quiet
if ($LASTEXITCODE -ne 0) { throw 'Headless render failed' }
Get-Content build/hello_sdf.json
```

Expect a non-uniform PNG and a JSON report with `status: ok`, `frames_rendered: 5`, `shader_errors: []`, and `validation_errors: []`. `--out` and `--report` accept paths in existing directories. For Release, run `cmake --preset release` and `cmake --build --preset release`. Both configurations enable Vulkan validation.

### Editor and projects

Start the RmlUi Project Hub without arguments, or open the Workspace directly.

```powershell
& $exe
& $exe --run experiments/pbr_showcase/scene.vsb.toml
```

The adjacent `vsb_rmlui` module contains RmlUi 6.3 and FreeType 2.14.3. Use File or Ctrl+S to save a scene. Vulkan 1.3 overlays are on by default in Edit. Selecting a mesh or sprite shows the move gizmo. Press W, E or R to move, rotate or scale it. The Overlays switch hides guides, and Play hides them automatically until Stop. See [editor capabilities](SANDBOX_SPEC.md#backend-capabilities).

`--headless` skips SDL video, the surface, swapchain and editor modules, including when paired with `--ui=rmlui`. The RGBA regression suite checks exact frame-4 output for the 2D and PBR scenes at 697 x 456.

Use `--run` to open a demo directly, or create a project from a template and render its default experiment. Use a new project directory and an isolated configuration directory for this example:

```powershell
& $exe --create-project build/quickstart-project --name 'My Lab' `
  --template sdf_lab --config-dir build/quickstart-config
& $exe --project build/quickstart-project --config-dir build/quickstart-config `
  --headless --out build/project.png --report build/project.json --quiet
```

Use `--config-dir` to isolate recent projects. Windowed composition keeps the editor guides separate from `DrawImage`, the source of MCP captures and headless PNGs.

### Bundled experiments

| Experiment | Demonstrates |
|---|---|
| [`hello_sdf`](experiments/hello_sdf/experiment.toml) | SDF ray marching and compute tone mapping |
| [`sdf_showcase`](experiments/sdf_showcase/experiment.toml) | Ray marching, finishing effects, and post-processing |
| [`gpu_sim`](experiments/gpu_sim/experiment.toml) | 65,536-particle SSBO simulation and ping-pong accumulation |
| [`gltf_viewer`](experiments/gltf_viewer/experiment.toml) | glTF loading and rasterization with reverse-Z depth |
| [`hdri_data`](experiments/hdri_data/experiment.toml) | HDR and sRGB textures, mipmaps, and binary buffers |
| [`ecs_scene`](experiments/ecs_scene/scene.vsb.toml) | Hierarchy, picking, lights, a transform gizmo, and undo/redo |
| [`mrt_smoke`](experiments/mrt_smoke/experiment.toml) | Two graphics attachments combined in compute |
| [`render_2d_smoke`](experiments/render_2d_smoke/scene.vsb.toml) | Compute heatmap, instanced SDF primitives, blending and layers |
| [`pbr_showcase`](experiments/pbr_showcase/scene.vsb.toml) | Forward HDR shading, shadows, IBL, bloom and tone mapping |
| [`neural_pbr_showcase`](experiments/neural_pbr_showcase/scene.vsb.toml) | Trained FP16 torus in Forward HDR with glTF depth, PCF shadows and native selection |
| [`neural_sdf_3d_train`](experiments/neural_sdf_3d_train/experiment.toml) | Tetrahedral Eikonal training on analytic CSG or a closed glTF mesh, diagnostic tracing and slices |
| [`neural_sdf_train`](experiments/neural_sdf_train/experiment.toml) | GPU training of a 2D signed distance field and live isolines |

## Architecture

```mermaid
flowchart LR
    CLI[CLI and execution modes] --> Engine[Engine on the main thread]
    RPC[MCP over stdio or TCP loopback] --> Queue[ControlQueue]
    Queue --> Engine
    Engine -->|window| Editor[SDL3, RmlUi and Vulkan overlays]
    Engine --> Runtime[SandboxRuntime]
    Editor --> Scene[ECS scene and CommandBus]
    Engine --> Scene
    Scene --> Runtime
    Files[TOML manifest, shaders, and assets] --> Runtime
    Runtime --> Passes[RenderGraph compute and graphics passes]
    Passes --> Vulkan[Vulkan 1.3 and DrawImage]
    Vulkan -->|window| Viewport[Viewport and swapchain]
    Vulkan --> Capture[Readback, PNG, and report]
```

- RenderGraph uses a stable topological sort. Its planner tracks reads, writes and image layouts across frames and generates Synchronization2 barriers. Vulkan synchronization validation (SyncVal) checks these transitions in Debug and Release. Dynamic rendering supports multiple attachments and reverse-Z depth.
- **3D** loads glTF 2.0 assets for forward HDR PBR with directional D32 shadows and PCF, image-based lighting with irradiance and a BRDF LUT, HDR bloom and ACES tone mapping.
- **2D** batches instanced sprites and SDF shapes and can composite textures produced by compute.
- **Neural SDF** trains a 2D model deterministically on the GPU from `.vsbnn` weights. Slang `[Differentiable]` functions and `bwd_diff` supply derivatives. Fixed-order `groupshared` reductions feed Adam. `NeuralReadback` transfers a 64-byte summary of data loss, Eikonal loss and gradient statistics. The runtime requires no Python. Start Play to train or use `--headless --frames 1024 --save-model trained.vsbnn`.
- SPIR-V reflection binds parameters and resources so shaders can be iterated without rebuilding the C++ executable.
- Reload builds a candidate and preserves compatible parameters. A compilation failure leaves the last valid experiment active. The engine waits for the GPU before replacing resources that may still be in use.
- The main thread handles editor actions and MCP mutations. This simplifies state ownership, though a long operation can delay subsequent requests.

See the [engine architecture](docs/ARCHITECTURE.md) and the [manifest and MCP specification](SANDBOX_SPEC.md) for data flows and layer boundaries.

## Local MCP

The native server exposes [15 tools](SANDBOX_SPEC.md#local-mcp) over stdio or loopback TCP. Clients can load experiments, edit parameters and scenes, inspect the graph and GPU timings, query neural metrics, capture frames and start, monitor or cancel render jobs. Session context associates requests with a model and task. Enable JSONL telemetry with `--telemetry-dir build/telemetry` and inspect aggregates with `get_session_metrics`.

The stdio integration test lists tools, loads an experiment, updates parameters and the camera, and saves a capture:

```powershell
pwsh -NoProfile -File tests/mcp_stdio.ps1 -Executable $exe
```

To keep the engine running, start `& $exe --headless --listen 127.0.0.1:7777` and connect a client with `--mcp-attach 127.0.0.1:7777`. [mcp.example.json](mcp.example.json) shows a client configuration. JSON-RPC uses one UTF-8 line per message. The listener shares the scene, camera, and parameters across clients and trusts local processes that connect. Run trusted experiments and choose capture targets you can overwrite.

## Environment

| Variable or setting | Use |
|---|---|
| `VULKAN_SDK` | Helps CMake locate the SDK. At runtime, the engine looks for `glslc` or `slangc` in `Bin` on Windows or `bin` on other systems. |
| `PATH` | Locates build tools and provides a fallback lookup for shader compilers. The neural experiment requires `slangc`. |
| `VSB_RML_INSPECT` | Optional JSON snapshot path for DOM geometry, viewport state and resource counters. |
| `--config-dir` | Overrides the SDL preference directory for editor state. |

The application stores local configuration in TOML. The experiments include their manifests and sample assets.

### Neural PBR surfaces

Open [Neural PBR Showcase](experiments/neural_pbr_showcase/scene.vsb.toml) with `--run`. Select the copper torus to see the inner and outer contours. Use Inspector to change the tracing budget, cast shadows or adjust the PBR factors. Choose a relative VSBN v2 model through Assets or the component model selector. The 3D model ships with the scene. Running it requires Slang and GLSL compilers, with no training step.

The showcase uses native half arithmetic and uniform weights when supported. Set `VSB_SURFACE_FP32=1` to exercise the fallback. Run `python -B tests/surface_spirv.py build/release` to validate both shader paths and `python -B scripts/neural_pbr_benchmark.py build/release/virtualSandbox.exe` for the four full-redraw scenarios.

See the [component contract](SANDBOX_SPEC.md#neural-pbr-surfaces) and [performance measurements](docs/BENCHMARKS.md#phase-6d). Run `python -B tests/neural_pbr_smoke.py $exe` for isolated pixel tests. The editor test below includes both training and surfaces. Add `--surface-only` to run only the hybrid scene.

### Neural SDF 3D

Open `experiments/neural_sdf_3d_train/experiment.toml`. Set `objective.steps_per_frame` to 8 in Edit and press Play for eight Adam steps per frame. Use `objective.view_mode` 0 for the orbit preview, 1 for isolines or 2 for gradient error. Set `field.slice_axis` and `field.slice_pos` for either slice. See the [3D training contract](SANDBOX_SPEC.md#3d-training) and [measurements](docs/BENCHMARKS.md#phase-6b).

The unmodified manifest runs one step per frame. For example, export a half-precision model with the following command.

```powershell
& $exe --run experiments/neural_sdf_3d_train/experiment.toml --headless --frames 24576 --save-model build/trained.vsbnn --model-dtype fp16
```

## Tests and benchmarks

```powershell
ctest --test-dir build/debug --output-on-failure
ctest --test-dir build/release --output-on-failure
pwsh -NoProfile -File tests/mcp_stdio.ps1 -Executable $exe
python tests/mcp_attach.py $exe
python tests/mcp_assets.py $exe
python tests/mcp_scene.py $exe
python tests/mcp_jobs.py $exe
python -B scripts/sync_arch_skill.py --check
git diff --check
```

CTest registers 55 tests per configuration, including CPU checks, real RML and RCSS document tests, MCP jobs and Vulkan render smoke tests. Run the five MCP scripts above for each executable. They require Python 3, PowerShell 7, Vulkan and loopback access.

For full GPU and interactive coverage use a visible Windows desktop at 100% scaling. Run these commands for each build with the matching `$exe` and a separate output directory.

```powershell
python tests/pbr_smoke.py $exe build/checks/pbr
python tests/neural_smoke.py $exe
python -B tests/neural_3d_smoke.py $exe
python -B tests/editor_neural_3d.py $exe
python -B scripts/neural_3d_benchmark.py $exe
python tests/editor_play.py $exe
python tests/editor_visibility.py $exe
python tests/editor_pbr.py $exe
python tests/editor_neural.py $exe
python tests/editor_rmlui_smoke.py $exe
python tests/editor_rmlui_panels.py $exe
python tests/editor_rmlui_workflows.py $exe
python tests/editor_rmlui_viewport.py $exe
```

Window tests dispatch SDL events to RmlUi using DOM IDs, measured rectangles and acknowledged actions. They require no pointer positioning or foreground focus. The panels test runs both exact RGBA checks from an isolated executable directory without the UI module. [Benchmarks](docs/BENCHMARKS.md) records the Release baseline and the historical migration comparison.

## Troubleshooting

- A configure error before compilation usually needs the x64 Visual Studio
  developer shell, CMake, Ninja, or access to fetch pinned dependencies.
- A failed shader check needs the right compiler on PATH or under `VULKAN_SDK`.
  Use GLSL and Slang checks separately to narrow down the issue.
- A headless run can be verified from the JSON report without a desktop. The
  interactive editor checks require a Windows desktop and should use the
  documented display settings.
- Keep benchmark claims tied to the matching scene, build configuration, GPU,
  and captured report. See the benchmark guide for the exact measurement scope.

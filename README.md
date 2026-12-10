# virtualSandbox

A desktop graphics engine for running Vulkan experiments defined in TOML, shaders, and assets. Open an experiment in the editor to adjust parameters and edit scenes, or run the same pipeline headlessly to produce a PNG and a JSON report. MCP can also control a local session.

> The ECS editor and benchmarks in this guide were verified against a local revision in development. The `ecs_scene` example, `scene_command`, and ECS-specific checks require the code from that revision.

## Windows quickstart

Open **Developer PowerShell x64** for Visual Studio with a C++20 compiler, CMake 3.24 or later, and Ninja on `PATH`. Install the Vulkan SDK with `VK_LAYER_KHRONOS_validation`. The GPU must support Vulkan 1.3, dynamic rendering, Synchronization2, buffer device address, and descriptor indexing. The first configure downloads pinned dependencies from GitHub.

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

Run `& $exe` to open the Project Hub. Use `--run` to open a demo directly, or create a project from a template and render its default experiment. Use a new project directory and an isolated configuration directory for this example:

```powershell
& $exe --create-project build/quickstart-project --name 'My Lab' `
  --template sdf_lab --config-dir build/quickstart-config
& $exe --project build/quickstart-project --config-dir build/quickstart-config `
  --headless --out build/project.png --report build/project.json --quiet
```

Use `--project` and `--config-dir` in windowed mode to open the project Workspace. The viewport displays `DrawImage`, which also supplies captures. Captures export the experiment's render without the editor overlay.

| Experiment | Demonstrates |
|---|---|
| [`hello_sdf`](experiments/hello_sdf/experiment.toml) | SDF ray marching and compute tone mapping |
| [`sdf_showcase`](experiments/sdf_showcase/experiment.toml) | Ray marching, finishing effects, and post-processing |
| [`gpu_sim`](experiments/gpu_sim/experiment.toml) | 65,536-particle SSBO simulation and ping-pong accumulation |
| [`gltf_viewer`](experiments/gltf_viewer/experiment.toml) | glTF loading and rasterization with reverse-Z depth |
| [`hdri_data`](experiments/hdri_data/experiment.toml) | HDR and sRGB textures, mipmaps, and binary buffers |
| `ecs_scene` (ECS revision) | Hierarchy, picking, lights, a transform gizmo, and undo/redo |

## Architecture

```mermaid
flowchart LR
    CLI[CLI and execution modes] --> Engine[Engine on the main thread]
    RPC[MCP over stdio or TCP loopback] --> Queue[ControlQueue]
    Queue --> Engine
    Engine --> Editor[SDL3 and ImGui editor]
    Engine --> Runtime[SandboxRuntime]
    Editor --> Scene[ECS scene and CommandBus]
    Engine --> Scene
    Scene --> Runtime
    Files[TOML manifest, shaders, and assets] --> Runtime
    Runtime --> Passes[Compute and graphics passes]
    Passes --> Vulkan[Vulkan 1.3 and DrawImage]
    Vulkan --> Viewport[Viewport and swapchain]
    Vulkan --> Capture[Readback, PNG, and report]
```

- Passes run in manifest order. SPIR-V reflection binds parameters and resources so shaders can be iterated without rebuilding the C++ executable.
- Reload builds a candidate and preserves compatible parameters. A compilation failure leaves the last valid experiment active. The engine waits for the GPU before replacing resources that may still be in use.
- The main thread handles editor actions and MCP mutations. This simplifies state ownership, though a long operation can delay subsequent requests.

See the [engine architecture](docs/ARCHITECTURE.md) and the [manifest and MCP specification](SANDBOX_SPEC.md) for data flows and layer boundaries.

## Local MCP

The stdio integration test lists tools, loads an experiment, updates parameters and the camera, and saves a capture:

```powershell
pwsh -NoProfile -File tests/mcp_stdio.ps1 -Executable $exe
```

To keep the engine running, start `& $exe --headless --listen 127.0.0.1:7777` and connect a client with `--mcp-attach 127.0.0.1:7777`. [mcp.example.json](mcp.example.json) shows a client configuration. JSON-RPC uses one UTF-8 line per message. The listener shares the scene, camera, and parameters across clients and trusts local processes that connect. Run trusted experiments and choose capture targets you can overwrite.

## Environment

| Variable or setting | Use |
|---|---|
| `VULKAN_SDK` | Helps CMake locate the SDK. At runtime, the engine looks for `glslc` or `slangc` in `Bin` on Windows or `bin` on other systems. |
| `PATH` | Locates build tools and provides a fallback lookup for shader compilers. The bundled demos use `glslc`. |
| `SystemRoot` | Windows provides this variable. The editor uses it to locate Segoe UI. |
| `--config-dir` | Overrides the SDL preference directory for editor state. |

The application stores local configuration in TOML. The experiments include their manifests and sample assets.

## Tests and benchmarks

```powershell
ctest --test-dir build/debug --output-on-failure
ctest --test-dir build/release --output-on-failure
pwsh -NoProfile -File tests/mcp_stdio.ps1 -Executable $exe
python tests/mcp_attach.py $exe
python tests/mcp_assets.py $exe
git diff --check
```

In the ECS revision, CTest registers two executables that run without a GPU. That revision also adds `python tests/mcp_scene.py $exe` and `python scripts/sync_arch_skill.py --check`. The MCP tests require Vulkan and either Python 3 or PowerShell 7, depending on the script. `mcp_attach.py` requires access to loopback. These checks run locally. The repository has no configured CI workflow, and CMake enables compiler warnings for project targets.

[Reproducible benchmarks](docs/BENCHMARKS.md) covers commands, reference samples, per-pass GPU timings, host timings, and MCP latency. The results come from one machine running a Release build with Vulkan validation enabled.

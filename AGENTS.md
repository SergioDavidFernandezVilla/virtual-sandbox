# virtualSandbox

C++20, Vulkan 1.3, target `virtualSandbox`, namespace `vsb`.

## Repository map

- Read [.agents/skills/vsb-architecture/SKILL.md](.agents/skills/vsb-architecture/SKILL.md) before exploring the repository. Keep it synchronized with `python scripts/sync_arch_skill.py`.
- `src/main.cpp` connects the CLI, engine, and reporting.
- `src/core/` contains the CLI, reverse-Z camera, JSON reporting, and LIFO destruction.
- `src/rhi/` owns GPU objects, synchronization, presentation, and readback.
- `src/control/` contains the MCP protocol, stdio and local TCP transports, and the queue to the main thread.
- `src/editor/` contains the RmlUi Project Hub, Workspace, native viewport gestures, projects and file operations.
- `src/scene/` isolates EnTT, hierarchy, TOML, picking, and undo/redo from RmlUi and Vulkan.
- `src/sandbox/` contains reflection, compute and graphics passes, simulation, glTF loading, textures, and binary buffers.
- `experiments/` contains manifests and shaders. See [SANDBOX_SPEC.md](SANDBOX_SPEC.md) to create an experiment.
- `cmake/Dependencies.cmake` pins dependency versions.

## Build and test

Use a terminal with a C++20 compiler, CMake 3.24 or later, Ninja, and the Vulkan SDK. On Windows, open Developer PowerShell x64 and confirm `cmake` and `ninja` are on `PATH`.
Look for `slangc` and `glslc` under `VULKAN_SDK` or on `PATH`. Use `glslc` for GLSL. Slang shaders and `neural_sdf_train` require `slangc`. The full suite needs both. The architecture map uses the Git index. Include new source paths in the index before regenerating it.

```powershell
vulkaninfo --summary | Select-String VK_LAYER_KHRONOS_validation
cmake --preset debug
cmake --build --preset debug
./build/debug/virtualSandbox.exe --headless --frames 3 --out build/m1_test.png --report build/m1_report.json --quiet
if ($LASTEXITCODE -ne 0) { throw 'Engine smoke test failed' }
Get-Content build/m1_report.json
./build/debug/virtualSandbox.exe --run experiments/hello_sdf/experiment.toml --headless --frames 5 --out build/m2_test.png --report build/m2_report.json --quiet
if ($LASTEXITCODE -ne 0) { throw 'Declarative experiment test failed' }
Get-Content build/m2_report.json
./build/debug/virtualSandbox.exe --run experiments/gpu_sim/experiment.toml --headless --frames 20 --out build/m3_sim.png --report build/m3_sim.json --quiet
if ($LASTEXITCODE -ne 0) { throw 'Simulation test failed' }
./build/debug/virtualSandbox.exe --run experiments/gltf_viewer/experiment.toml --headless --frames 3 --out build/m3_gltf.png --report build/m3_gltf.json --quiet
if ($LASTEXITCODE -ne 0) { throw 'glTF test failed' }
Get-Content build/m3_sim.json, build/m3_gltf.json
```

All four tests should exit with code 0, report `status: ok` and `validation_errors: []`, and write a valid PNG. Experiment runs should also report `shader_errors: []` and produce non-uniform images.
Use the `release` preset for both CMake commands when building Release.

CTest registers 42 tests per configuration, including CPU, GPU, MCP and RmlUi document tests. Run `ctest --test-dir build/debug --output-on-failure` and repeat for `build/release`. Follow the [full regression commands](README.md#tests-and-benchmarks) for PBR, neural training, playback, visibility, DOM inspection, headless isolation and exact RGBA comparisons. Use a visible 96 DPI Windows desktop for interactive tests.

## Editor and projects

- Start the RmlUi Project Hub without arguments. Open the Workspace with `--run <toml>` or `--project <dir>`. Save scenes through File, Ctrl+S or MCP. The optional `--ui=rmlui` alias is accepted for compatibility. Other selectors fail.
- Use `--create-project <dir> --name "My Project" --template sdf_lab` to create a project from the CLI. `--project <dir> --headless` renders its default experiment.
- Use `--config-dir <dir>` to isolate recent projects and the standalone layout. Run `ctest --test-dir build/debug --output-on-failure` to test projects and file operations.
- Vulkan overlays default to on in Edit and hide during playback. RmlUi samples a private per-slot composite when guides are visible. Release borrowed descriptors before replacing views. Captures always read DrawImage.

## Live control

- Open a persistent window with `./build/debug/virtualSandbox.exe --listen`. Use `--headless --listen` to serve without a window. The listener stays open when a client disconnects in either mode.
- Use `mcp.example.json` from the repository root or configure the executable with an absolute path in your client. The example uses `--mcp-attach 127.0.0.1:7777 --fallback-headless`. You can also use the direct `--mcp --headless` mode.
- See the 15 tools in [SANDBOX_SPEC.md](SANDBOX_SPEC.md). In MCP mode, reserve stdout for JSON-RPC and write one message per line. Close the window or press Ctrl+C or Ctrl+Break to stop the listener.
- From PowerShell 7, run `./tests/mcp_stdio.ps1` after building Debug. It verifies the tool catalog, live edits, `build/m4_mcp.png`, GPU timings, and shutdown on EOF.
- Run `python tests/mcp_attach.py` to test persistence, concurrent clients, and fallback on loopback.
- Run `python tests/mcp_jobs.py` for cancellation, progress and session telemetry. Run `python tests/mcp_assets.py` to verify the MCP catalog, texture and SSBO metadata, and forced reload.

## ECS scenes

- Open `experiments/ecs_scene/scene.vsb.toml` with `--run` or `load_experiment`. Pass `include_scene: true` to `get_state` to inspect entities.
- All edits use `CommandBus` with stable IDs. Use `scene_command` for MCP batches and run `python tests/mcp_scene.py` to verify the workflow.
- Run `ctest --test-dir build/debug --output-on-failure` to test the ECS and editor. The `virtualSandbox_scene_tests` target runs without a GPU. Pass the selected executable to each Python MCP script and use `-Executable` for `mcp_stdio.ps1`.

## Rules

- Keep the GPU, CLI, and experiments separate. Authors should be able to iterate on manifests and shaders independently of changes to `src/rhi/`.
- Give each file one responsibility and keep it below roughly 250–300 lines.
- Preserve dynamic rendering and Synchronization2. Use DrawImage in windowed mode as well.
- Preserve the 32-byte `Globals` and 288-byte `Camera` layouts. Depth-enabled graphics passes use reverse-Z.
- Headless mode skips SDL video, the surface, the swapchain and loading the RmlUi module even with the compatibility alias. Keep console output quiet with `--quiet`.
- Preserve the report schema for runs without `--run`. With `--run`, include per-pass timings and structured shader or manifest errors.
- Wait for the GPU before destroying resources and release dependencies in reverse order.

<!-- postman-cli:installation:start -->
Postman CLI is installed on this device, and can be used for API Engineering work.
<!-- postman-cli:installation:end -->

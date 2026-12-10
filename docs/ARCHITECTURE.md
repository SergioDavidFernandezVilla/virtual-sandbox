# virtualSandbox architecture

This document covers the locally audited ECS revision. References to `src/scene/`, `src/control/McpScene.cpp`, and the `ecs_scene` example apply to that revision.

## Boundaries and state ownership

| Component | Responsibility |
|---|---|
| [CLI and startup](../src/main.cpp) | Validates arguments, resolves projects, selects windowed, headless, or MCP mode, and writes the report. `--mcp-attach` can bridge to a running engine. |
| [Editor](../src/editor) | Project Hub, Workspace, viewport, inspector, hierarchy, file browsing, and UI state. `ProjectManager` and `AssetOps` build into `vsb_project`. |
| Scene (`src/scene/`) | EnTT registry, external IDs, hierarchical transforms, picking, TOML persistence, and edit history. `vsb_scene` can be tested without initializing Vulkan or ImGui. |
| [Experiment runtime](../src/sandbox) | Reads manifests, compiles shaders to SPIR-V, reflects their interfaces, loads assets, and prepares passes in declaration order. |
| [RHI](../src/rhi) | Owns the Vulkan context, commands, synchronization, swapchain, timestamps, presentation, and image readback. |
| [Control](../src/control) | Handles JSON-RPC over stdio or TCP loopback. Decodes requests, queues commands, and serializes replies. |

## From manifest to frame

1. `SandboxRuntime` reads an experiment manifest or opens a `.vsb.toml` scene and resolves its pipeline. Manifests declare passes, image resources, and buffers, and specify pass order. [SandboxRuntime.cpp](../src/sandbox/SandboxRuntime.cpp), [Manifest.cpp](../src/sandbox/Manifest.cpp).
2. `ShaderCompiler` runs `glslc` for GLSL and `slangc` for Slang. SPIR-V reflection inspects bindings, parameters, and workgroup sizes to validate the description before pipeline creation. The engine loads textures, meshes, and buffers when preparing the experiment. [ShaderCompiler.cpp](../src/sandbox/ShaderCompiler.cpp), [ShaderReflection.cpp](../src/sandbox/ShaderReflection.cpp), [GpuResources.cpp](../src/sandbox/GpuResources.cpp).
3. `FrameRenderer` waits on the slot fence, prepares the command buffer, and records the experiment's work. The pipeline uses Synchronization2 for transitions and dependencies. Graphics passes use dynamic rendering and `GREATER_OR_EQUAL` depth comparison for reverse-Z. [FrameRenderer.cpp](../src/rhi/FrameRenderer.cpp), [Frame.cpp](../src/rhi/Frame.cpp), [GraphicsPipeline.cpp](../src/sandbox/GraphicsPipeline.cpp).
4. In windowed mode, ImGui samples `DrawImage` and presents over the swapchain. To capture a frame, the engine copies `DrawImage` to a host-readable buffer and writes the PNG after waiting. Headless mode skips video initialization, the window, the surface, and the swapchain. [Engine.cpp](../src/rhi/Engine.cpp), [ImGuiLayer.cpp](../src/rhi/ImGuiLayer.cpp), [ImageUtils.cpp](../src/rhi/ImageUtils.cpp).

An experiment frame waits for the GPU before reusing descriptors and UBOs that the engine updates in place. Replacing active resources waits for the device and releases the viewport descriptor before replacing the image. This simplifies resource lifetimes and limits concurrent work in flight. Vulkan timestamps cover instrumented passes. The host clock measures `avg_frame_ms` around `draw()`, including its GPU wait. [FrameRenderer.cpp](../src/rhi/FrameRenderer.cpp), [GpuProfiler.cpp](../src/rhi/GpuProfiler.cpp), [SandboxRuntime.cpp](../src/sandbox/SandboxRuntime.cpp).

## Reload and failure handling

`SandboxRuntime` builds the new experiment before replacing the active one. It copies compatible parameters into the candidate and can reuse textures and binary buffers. A compilation failure reports a file, line, and message and leaves the previous experiment available. The windowed watcher compares modification times and sizes for the listed files. That list excludes transitive `#include` dependencies. F5 or `reload_experiment` forces recompilation. There is no dedicated timeout for the shader compiler subprocess. [SandboxRuntime.cpp](../src/sandbox/SandboxRuntime.cpp), [Experiment.cpp](../src/sandbox/Experiment.cpp), [GpuResources.cpp](../src/sandbox/GpuResources.cpp), [FileWatcher.cpp](../src/sandbox/FileWatcher.cpp), [ShaderCompiler.cpp](../src/sandbox/ShaderCompiler.cpp).

## Editing and persistence

The editor and `scene_command` use `CommandBus`. Scene IDs survive serialization and serve as the external operation identifiers. The bus records one history entry per batch and reverses completed operations in reverse order if a later operation fails. The scene rejects hierarchy cycles. With `keepWorld`, reparenting requires the resulting local transform to be representable as TRS. Picking intersects the ray with the bounds of visible meshes. See `src/scene/CommandBus.cpp`, `src/scene/Scene.cpp`, and `src/control/McpScene.cpp`.

`src/scene/SceneSave.cpp` writes TOML to a temporary file and renames it to the destination with `std::filesystem::rename`. History and pending edits live in memory. `AssetOps` checks canonical paths and links for Content Browser asset operations. [AssetOps.cpp](../src/editor/AssetOps.cpp).

## Local control

```mermaid
sequenceDiagram
    participant C as MCP client
    participant T as Stdio or TCP transport
    participant Q as ControlQueue
    participant E as Main-thread engine
    C->>T: JSON-RPC tools/call
    T->>Q: Decode and enqueue
    Q->>E: Deliver command
    E-->>T: Complete the future
    T-->>C: JSON-RPC response
```

The transport handles `initialize`, `ping`, and `tools/list`. Engine commands use the queue, and clients in the same session share the scene, camera, and resources. A `step_and_capture` batch occupies the main thread until its frames finish or the engine detects a shutdown request between frames. The listener permits one pending request per client and up to 64 clients, and limits TCP messages to 1 MiB per line. Between socket events, it can wait up to 40 ms in `poll`. [McpHandler.cpp](../src/control/McpHandler.cpp), [ControlQueue.cpp](../src/control/ControlQueue.cpp), [EngineControl.cpp](../src/rhi/EngineControl.cpp), [TcpControlServer.cpp](../src/control/TcpControlServer.cpp), [LocalSocket.hpp](../src/control/LocalSocket.hpp).

The socket listens on loopback, and the process trusts local clients. The protocol provides no authentication, per-session isolation, or idle-client expiration. Load and save tools use the process's permissions on the requested paths. Shader compilation and fence waits are on the engine's critical path. The [benchmarks](BENCHMARKS.md) show how a specific frame workload affected concurrent requests.

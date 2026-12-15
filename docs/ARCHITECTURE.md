# virtualSandbox architecture

## Boundaries and state ownership

| Component | Responsibility |
|---|---|
| [CLI and startup](../src/main.cpp) | Validates arguments, resolves projects, selects windowed, headless, or MCP mode, and writes the report. `--mcp-attach` can bridge to a running engine. |
| [Editor](../src/editor) | Project Hub, Workspace, viewport, inspector, hierarchy, file browsing, and UI state. `ProjectManager` and `AssetOps` build into `vsb_project`. |
| [Scene](../src/scene) | EnTT registry, external IDs, hierarchical transforms, components including sprites, picking, TOML persistence, and edit history. `vsb_scene` can be tested without initializing Vulkan or RmlUi. |
| [Experiment runtime](../src/sandbox) | Reads manifests, compiles shaders to SPIR-V, reflects interfaces, loads assets, and builds the CPU render graph. `vsb_render_graph` and `vsb_batch_2d` compile without Vulkan headers or libraries. |
| [RHI](../src/rhi) | Owns the Vulkan context, commands, the Synchronization2 executor, swapchain, timestamps, presentation, and image readback. |
| [Control](../src/control) | Handles JSON-RPC over stdio or TCP loopback. Decodes requests, queues commands, and serializes replies. |

## From manifest to frame

1. `SandboxRuntime` reads an experiment manifest or opens a `.vsb.toml` scene and resolves its pipeline. The manifest adapter normalizes pass inputs and outputs to typed graph uses. The CPU compiler validates producers and orders conflicting accesses and explicit dependencies. The stable topological sort uses declaration order among available passes. [SandboxRuntime.cpp](../src/sandbox/SandboxRuntime.cpp), [ManifestGraph.cpp](../src/sandbox/ManifestGraph.cpp), [RenderGraph.cpp](../src/sandbox/RenderGraph.cpp).
2. `ShaderCompiler` runs `glslc` for GLSL and `slangc` for Slang. SPIR-V reflection inspects bindings, parameters, and workgroup sizes to validate the description before pipeline creation. The engine loads textures, meshes, and buffers when preparing the experiment. [ShaderCompiler.cpp](../src/sandbox/ShaderCompiler.cpp), [ShaderReflection.cpp](../src/sandbox/ShaderReflection.cpp), [GpuResources.cpp](../src/sandbox/GpuResources.cpp).
3. `FrameRenderer` waits on the slot fence and records the active graph passes. The CPU planner tracks last writes, read scopes, and each physical image layout across pass and frame boundaries. It emits barriers for access hazards and layout changes. A skipped pass does not advance resource state, and a ping-pong pass exchanges sides only after recording its write. The Vulkan executor translates the barriers and groups them in one Synchronization2 call per boundary. Dynamic rendering retains attachment order for MRT, and depth-enabled passes use `GREATER_OR_EQUAL` for reverse-Z. [Experiment.cpp](../src/sandbox/Experiment.cpp), [RenderGraphBarriers.cpp](../src/sandbox/RenderGraphBarriers.cpp), [RenderGraphExecutor.cpp](../src/rhi/RenderGraphExecutor.cpp), [GraphicsPipeline.cpp](../src/sandbox/GraphicsPipeline.cpp).
4. The RmlUi viewport declares a fragment read for the selected target. PNG readback declares a transfer read of `final`. The viewport composites premultiplied 2D output with the matching blend factors so its alpha is applied once. The swapchain and the readback buffer's transfer-to-host synchronization remain RHI operations. Headless mode skips video initialization, the window, the surface, the swapchain, and the editor module. [FrameRenderer.cpp](../src/rhi/FrameRenderer.cpp), [RmlVulkanRenderInterface.cpp](../src/rhi/RmlVulkanRenderInterface.cpp), [ImageUtils.cpp](../src/rhi/ImageUtils.cpp).

An experiment frame waits for the GPU before reusing descriptors and UBOs that the engine updates in place. Replacing active resources waits for the device and releases the viewport descriptor before replacing the image. This simplifies resource lifetimes and limits concurrent work in flight. Vulkan timestamps cover instrumented passes. The host clock measures `avg_frame_ms` around `draw()`, including its GPU wait. [FrameRenderer.cpp](../src/rhi/FrameRenderer.cpp), [GpuProfiler.cpp](../src/rhi/GpuProfiler.cpp), [SandboxRuntime.cpp](../src/sandbox/SandboxRuntime.cpp).

A 2D pass reads scene world transforms and the orthographic camera. The CPU batcher sorts by layer and Z order, packs instances in bounded pages, and emits contiguous material and texture runs. The pass flushes each page before submission and reuses it after the experiment fence. Its vertex shader expands a procedural quad. Its fragment shader samples textures or evaluates analytic SDF coverage. A sampled compute target uses the same graph barrier path as other dependencies. The pass records timestamps alongside graphics and compute. [BatchRenderer2D.cpp](../src/sandbox/BatchRenderer2D.cpp), [Render2DPass.cpp](../src/sandbox/Render2DPass.cpp), [batch_2d.frag](../src/sandbox/batch_2d.frag).

[mrt_smoke](../experiments/mrt_smoke/experiment.toml) exercises multiple render targets. The graphics pass writes RGBA16F and RGBA8 attachments together. The graph transitions both for a compute pass that combines them into the final image.

### Neural SDF 3D

[NeuralSamples](../src/sandbox/NeuralSamples.cpp) generates 257 batches in C++ with MT19937 seed 61. Uniform variates use the high 24 bits. Each batch contains 512 float4 records. The first 256 hold position and target, followed by 256 Eikonal positions. Training selects step modulo 256. Batch 256 is reserved for evaluation. The loader writes the immutable allocation once per candidate through VMA. Reset restores weights and clears mutable state without changing the dataset. Surface samples use area weighting and perturbed points get fresh labels. Closed glTF distance uses FP64 point-triangle minima and generalized winding numbers. The full triangle scan costs O(samples × triangles) at load time.

The [3D manifest](../experiments/neural_sdf_3d_train/experiment.toml) selects a separate validation path. The device payload after 20 header words has 2,020 FP32 words including alignment, with 1,985 trainable parameters. Each workgroup stages weights before any lane exits. Per-prediction scratch stores features, preactivations and adjoints across 1,280 records of 160 words. Slang differentiates the tetrahedral penalty with respect to its four predictions. Backpropagation combines their seeds with local SiLU and dense derivatives. Four deterministic 64-lane trees per parameter feed FP32 Adam.

Experiment records objective through advance K times in one command buffer. Each iteration reads the global counter, reuses stable buffer descriptors and calls the same graph barrier planner and Synchronization2 executor. Timestamp queries are unique per occurrence and summed by pass. Evaluation, display and the per-slot summary copy execute once after training. In Edit and Pause only settings, evaluation and display refresh. [Diagnostic tracing](../experiments/neural_sdf_3d_train/field.slang) uses the orbital camera and tetrahedral normals in compute. It has no Forward PBR dependencies.

### Neural SDF compute

[NeuralModel](../src/sandbox/NeuralModel.cpp) validates VSBN v1 and v2 without Vulkan. It checks the v2 CRC, shape, domain, lengths and finite payload before upload. FP16 and FP32 files share the v1 FP32 device representation. BinaryBuffer retains the disk identity separately from the normalized GPU byte count. [ModelExport](../src/sandbox/ModelExport.cpp) copies live weights once after an explicitly requested headless batch, waits on its own fence and writes v2 in the requested precision with a fresh checksum. The binary upload retains the immutable staging copy. Each neural experiment owns its mutable GPU weights, Adam moments, partial gradients and summary. Rebuilding a candidate bypasses reuse of live weights. Play keeps the Edit experiment and its standalone history separate. Stop destroys temporary bindings after GPU completion and requests the standard reset copy and zero fills. A non-advancing first frame skips all training passes.

[The manifest](../experiments/neural_sdf_train/experiment.toml) declares buffer reads and writes including in-place updates. The objective pass publishes one clamped spatial step and Eikonal weight to training and evaluation. Slang factors the reverse pass into local `bwd_diff` calls for squared error, the four-output finite-difference penalty, SiLU and weight products. The norm uses a squared floor of 1e−8. Spatial h = 1/128 is small compared with the shortest Fourier period (1) and avoids the cancellation of a very small FP32 stencil. SiLU uses a nonpositive exponential on each branch. The bundled v2 model retains the initial v1 FP32 weight bits.

The 1344 fixed records store 320 supervised predictions and four evaluations for each of 256 independent domain points. The penalty pullback seeds the four predictions before hidden-layer propagation. This differentiates the discretized objective without nested spatial autodiff. Dense adjoints propagate through transposed weights. Four 64-lane groups per parameter reduce outer products in shared memory. Adam combines four partials in fixed order and stores the reduced gradient in the first partial slot. A separate pass advances the step once. Evaluation recomputes both losses and spatial statistics at fixed points after Adam and writes the signed field. Parallel range reduction and a single summary writer precede display. No floating-point atomics or cooperative matrices are required.

The planner transitions the [64-byte summary](../SANDBOX_SPEC.md#neuralreadback) to transfer source. [NeuralReadback](../src/rhi/NeuralReadback.cpp) copies it to the current frame slot and synchronizes host access. Collection invalidates mapped memory after the existing frame fence. The Profiler, JSONL writer and MCP use a value snapshot from the visible experiment. A query before its first frame can request evaluation without a training update. The mutation guard in EngineControl stays unchanged. The shared Slang library uses the normal compiler depfile and candidate fallback path.

CTest compares 20 reduced GPU parameters across all layers with a C++ binary64 central difference for both λ = 0 and λ = 0.1. The test reads the reduced partials in a temporary shader with Adam learning rate zero. It halves δ = 0.001 × max(1, |weight|) to check reference stability. The absolute floor 5e−5 covers near-zero FP32 cancellation and reduction noise. Above that floor require matching signs and bound the error by 5e−5 + 0.005 × |reference|. Report relative error with the denominator floored at 5e−5.

Run `tests/neural_smoke.py <exe>` after building the CPU tests. Its temporary fixture compares the original 256 predictions against CPU FP32 results on the device. It also compares repeated 1024-step exports byte for byte, verifies reloaded pixels and evaluates a separate 128×128 grid against an unregularized control. On Windows, `tests/editor_neural.py <exe>` additionally checks playback, the R32F selector, resize, reset and transitive shader recovery. Only the test fixture reuses range fields for mismatch counts and maximum absolute error.

### Forward PBR pipeline

The showcase uses dynamic rendering for a D32 directional shadow map and a
linear RGBA16F scene. The graph transitions depth writes to fragment sampling
using the depth aspect. Bloom runs as downsample and two blur passes over
bounded half-resolution images. Tonemapping applies the ACES fit followed
by one sRGB encoding into the UNORM DrawImage that presentation and readback share.

[EnvironmentMaps](../src/sandbox/EnvironmentMaps.cpp) computes a cube map,
diffuse irradiance, a per-roughness specular mip chain, and a BRDF lookup.
The output views enter the frame graph as sampled external resources after
the six-face and mip-range barriers. Cached environment maps are shared
across resize and Play when the file version or procedural sun is unchanged.
[MaterialBindings](../src/sandbox/MaterialBindings.cpp) owns immutable glTF
material sets per mesh. [SceneGpu](../src/sandbox/SceneGpu.cpp) supplies live
scene factors and the reverse-Z light-space transform independently.

## Reload and failure handling

`SandboxRuntime` builds the new experiment before replacing the active one. It copies compatible parameters into the candidate and can reuse textures and binary buffers. The shader compiler reads dependency files from `glslc` and `slangc` and indexes each resolved file by the shader roots and stages that use it. The windowed watcher groups timestamp and size changes in one polling cycle. Shader-only changes recompile affected stages and reuse the other SPIR-V binaries. [SandboxRuntime.cpp](../src/sandbox/SandboxRuntime.cpp), [FileWatcher.cpp](../src/sandbox/FileWatcher.cpp), [ShaderCompiler.cpp](../src/sandbox/ShaderCompiler.cpp).

A compilation failure reports a file, line, and message and leaves the previous experiment, graph and dependency index active. The watcher keeps the dependencies from the valid build and adds paths discovered during the failed attempt. A later save can recover the experiment automatically. `reload_experiment` forces recompilation. There is no dedicated timeout for the shader compiler subprocess. [SandboxRuntime.cpp](../src/sandbox/SandboxRuntime.cpp), [ShaderDependencies.cpp](../src/sandbox/ShaderDependencies.cpp).

## Editing and persistence

[PlaySession](../src/scene/PlaySession.cpp) holds the original document by ownership so its bus stays bound to the original registry. [SandboxPlayback](../src/sandbox/SandboxPlayback.cpp) keeps the matching Edit experiment alive. Play allocates a separate simulation, copies typed uniforms and uses stable IDs. This costs a second set of mutable GPU resources. Transitions run before RmlUi viewport binding. Stop waits for the device, releases the viewport descriptor, destroys temporary bindings before their scene, restores Edit and requests a fresh initialization using the retained physical image layouts. Resize and file watching resume in Edit. A successful recording consumes a pending step. Paused redraws preserve the clock and simulation buffers.

[EngineControl](../src/rhi/EngineControl.cpp) rejects mutations and both render request forms before dispatch while Play owns the experiment. Pending work blocks Play. Generation boundaries separate telemetry and control revisions. Closing the window restores Edit before checking unsaved changes.

[ViewportMath](../src/scene/ViewportMath.cpp) shares sprite axes and ordering with the batch renderer. Input uses the RmlUi image rectangle in drawable pixels and the target extent for projection. Framebuffer scale converts the four-pixel drag threshold. An active widget, popup or gizmo takes priority. The inverse projected basis maps clicks to sprite bounds. Gizmo edits use the inverse parent world matrix and commit through the existing preview mechanism.

The editor and `scene_command` use `CommandBus`. Scene IDs survive serialization and serve as the external operation identifiers. The bus records one history entry per batch and reverses completed operations in reverse order if a later operation fails. The scene rejects hierarchy cycles. With `keepWorld`, reparenting requires the resulting local transform to be representable as TRS. Picking intersects the ray with the bounds of visible meshes. See `src/scene/CommandBus.cpp`, `src/scene/Scene.cpp`, and `src/control/McpScene.cpp`.

`src/scene/SceneSave.cpp` writes TOML to a temporary file and renames it to the destination with `std::filesystem::rename`. History and pending edits live in memory. `AssetOps` checks canonical paths and links for file operations in Assets. [AssetOps.cpp](../src/editor/AssetOps.cpp).

[RmlLayout](../src/editor/RmlLayout.hpp) reserves viewport space between the Outliner and Inspector and above the bottom tray. The panel splitters scale with display density.

[AssetIndex](../src/editor/AssetIndex.cpp) publishes immutable listings for the project or standalone experiment. [RmlPanels](../src/editor/RmlPanels.cpp) filters assets and displays Grid or List. [EditorServices](../src/editor/EditorServices.cpp) resolves scene-relative references for assignment and instantiation. Each operation revalidates the listing generation and records one scene command. [SpriteAssets](../src/sandbox/SpriteAssets.cpp) retains bindings for undo.

[Thumbnails](../src/rhi/Thumbnails.cpp) decodes visible PNG, JPEG and HDR files on a worker. The queue holds up to 32 pending requests and results. Each frame uploads at most two previews of up to 128 × 128 pixels. The 64-entry cache evicts the least recently used available entry. Every upload and RmlUi draw pins its entry until the corresponding frame fence completes. Staging buffers belong to the uploading slot. Invalidated entries release their descriptors before image views and images. Shutdown joins the worker and waits for the GPU before draining the cache.

[TargetSelection](../src/editor/TargetSelection.cpp) keeps logical names. The editor requests sampling support at allocation, then resolves the physical side after the graph records. The normal planner prepares the selected fragment read after any final-image readback. [RmlVulkanRenderInterface](../src/rhi/RmlVulkanRenderInterface.cpp) updates only the descriptor of a completed frame slot, before the overlay records its binds. Replacement waits for the device and removes all viewport descriptors before destroying views. Editor-only composition shaders handle floating point and single-channel targets.

### RmlUi editor

The Project Hub opens by default. `--run <experiment>` opens the Workspace directly. `--project <dir>` loads its default experiment. The executable loads the adjacent `vsb_rmlui` module only when it creates an RmlUi window. RmlUi Core and FreeType are pinned static dependencies of the module. It uses SDL3 and Vulkan services from the executable. The shared SDL window still applies the dark native title bar on Windows. [Engine.cpp](../src/rhi/Engine.cpp), [Dependencies.cmake](../cmake/Dependencies.cmake), [RmlUiBridge.hpp](../src/editor/RmlUiBridge.hpp), [EditorWindow.cpp](../src/rhi/EditorWindow.cpp).

RmlUi compiles UI geometry and requests texture uploads through the Vulkan host. Geometry and textures stay alive until all frame slots referencing them retire. An upload retains staging through the fence of its submission. The presentation pass uses dynamic rendering, premultiplied blend factors, and a framebuffer-clamped scissor. The viewport image resolves its engine texture through the normal graph sample access and a borrowed descriptor per slot. Experiment replacement drops those descriptors after the device drains. [RmlVulkanRenderInterface.cpp](../src/rhi/RmlVulkanRenderInterface.cpp), [RmlVulkanResources.cpp](../src/rhi/RmlVulkanResources.cpp).

[RmlViewport.cpp](../src/editor/RmlViewport.cpp) routes drawable coordinates through the fitted image rectangle. The viewport owns each gesture until release or cancellation. Controls consume hits before navigation and a pending click becomes a camera drag after four display-independent pixels. The RmlUi Edit experiment retains mesh positions and indices for triangle tests after the local bounds test. Inverse world transforms preserve the ray parameter under nonuniform scale. Sprite picking and framing share ViewportMath and the 2D camera. [Gizmo.cpp](../src/editor/Gizmo.cpp) applies deltas from the initial pivot through the inverse parent and rejects singular or sheared local results. PreviewSource::gizmo groups motion into one CommandBus entry. Esc restores the original transform.

[RmlOverlay.cpp](../src/rhi/RmlOverlay.cpp) lazily creates Vulkan pipelines for the final scene in Edit. Guides default to on. Play and Pause hide them without changing the user preference. CMake compiles the RHI shaders with glslc for Vulkan 1.3 and SPIR-V 1.5. Each completed frame slot owns a presentation image, R8 silhouette mask, descriptors and mapped handle buffer. The scene color pass retains its D32 attachment in windowed RmlUi. The graph transitions that depth to read-only early and late tests and tracks the next write. The visible mesh mask and analytical XZ grid use reverse-Z GREATER_OR_EQUAL without depth writes. The grid is biased behind coplanar geometry. The compositor samples final after any readback, blends the mask edge and draws [handles and camera axes](../src/editor/GizmoDraw.cpp) above the scene. Sprites skip depth and the grid. The original view goes directly to the UI when guides are off, during playback, for diagnostic targets and for standalone compute experiments. Hub and scene replacement release descriptors before views after the existing device drain. Reloading RML refits the replacement node once.

Run python -B tests/editor_rmlui_viewport.py with the executable path on the interactive desktop to verify captures, gestures, playback, resource retirement and window transitions.

The shell loads RML, RCSS and IBM Plex fonts from `assets/ui/rml`. It uses SDL drawable coordinates for pointer hit testing and the SDL display scale for RML `dp`. The editor accepts orbit, pan and zoom over the visible viewport image. The transport invokes the runtime's Play session and the panel splitters reserve usable viewport space. View → Reload UI and Ctrl+R validate a replacement document before swapping it in. [RmlDocument.cpp](../src/editor/RmlDocument.cpp), [RmlInput.cpp](../src/editor/RmlInput.cpp), [RmlLayout.hpp](../src/editor/RmlLayout.hpp).

[RmlFiles.cpp](../src/editor/RmlFiles.cpp) uses the project manager, templates and experiment catalog. Hub and Workspace are exclusive views in one RML document. Switching views stops gestures and releases chart geometry through the frame slots. Returning to the Hub unloads the runtime and stops indexing the previous root. [RmlForms.cpp](../src/editor/RmlForms.cpp) handles path entry, search and modal actions without native dialogs. [LeaveGuard](../src/editor/LeaveGuard.hpp) retains one pending replacement or close until Save succeeds, Discard continues or Cancel clears it. The file serializer rebases asset paths from the original source. Save As changes the destination and refreshes file watching. The saved revision in CommandBus drives the modified indicators.

[RmlOperations.cpp](../src/editor/RmlOperations.cpp) builds choices from the scene revision, selection and asset generation. Entity operations use stable IDs. Subtree duplication is one batch. Parent choices omit descendants and the scene validates cycles on execution. The global camera uses session history. Mesh, Light and Sprite2D edits use scene history. The editor uses [EditorServices.cpp](../src/editor/EditorServices.cpp) to assign and instantiate compatible assets.

[RmlWorkspace.cpp](../src/editor/RmlWorkspace.cpp) reads SceneEditor, the experiment graph, AssetIndex, LogBuffer and TcpStatus on the main thread. [RmlBindings.cpp](../src/editor/RmlBindings.cpp) maps fields to CommandBus previews. Drag horizontally with Shift for fine control or click to type and confirm with Enter. Esc cancels. A gesture commits once. Session commands resolve camera and reflected members again on replay. Both the document and host reject edits in Play and Paused. Stop restores the original scene and selection.

[RmlPanels.cpp](../src/editor/RmlPanels.cpp) keeps the tray, status and profiler nodes mounted. The shell caches permanent DOM references per validated document and refreshes the FPS and GPU labels every 250 ms. The profiler still samples each frame. The console consumes numbered entries from the bounded log and Clear advances a local cursor. Successful shader diagnostics travel with their cached binaries. [RmlCharts.cpp](../src/editor/RmlCharts.cpp) draws up to 128 loss samples and requests only visible thumbnail cells. [Thumbnails.cpp](../src/rhi/Thumbnails.cpp) owns each image and pins its upload and draws by frame slot. The RmlUi registration borrows the view and uses the entry cleanup queue to unregister the handle and free the descriptor before destroying that view.

[editor_rmlui_workflows.py](../tests/editor_rmlui_workflows.py) exercises the Hub, editing, persistence, Play isolation and unsaved changes through DOM IDs. [editor_rmlui_panels.py](../tests/editor_rmlui_panels.py) checks DOM geometry, edit history, captures, cache eviction and exact RGBA parity. The CPU tests load the real RML and RCSS with a test renderer. [The test driver](../tests/rml_driver.py) identifies nodes via `VSB_RML_INSPECT`. With `VSB_RML_INPUT` also set, it publishes numbered local event batches in the isolated test directory. [RmlInspection](../src/editor/RmlInspection.cpp) dispatches each batch through the SDL event handler on the main thread and acknowledges it after layout. Ordinary sessions do no input file polling. `VSB_RML_ASSETS` points reload tests at a temporary asset copy.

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

The transport handles `initialize`, `ping`, and `tools/list`. Engine commands use the queue, and clients share the scene, camera, resources, and jobs. The main loop services up to eight queued commands before stepping one render frame. Stdio callers can use an asynchronous submission to release their connection immediately. TCP supports one pending request per connection, up to 64 connections and a 1 MiB line limit. Between socket events, it can wait up to 40 ms in `poll`. [McpHandler.cpp](../src/control/McpHandler.cpp), [ControlQueue.cpp](../src/control/ControlQueue.cpp), [EngineControl.cpp](../src/rhi/EngineControl.cpp), [TcpControlServer.cpp](../src/control/TcpControlServer.cpp).

`RenderJobs` is owned by the engine thread and holds no Vulkan handles. The queue mutex is released before dispatch. The renderer waits for the submitted frame before reporting progress, which lets cancellation and replacements operate at a completed frame boundary. Synchronous batches keep a deferred response while asynchronous batches return an ID on submission. The editor composites the latest frame without advancing the simulation twice. Generation and input checks stop a batch when editor changes invalidate its inputs. [RenderJobs.cpp](../src/control/RenderJobs.cpp), [EngineJobs.cpp](../src/rhi/EngineJobs.cpp), [Engine.cpp](../src/rhi/Engine.cpp), [FrameRenderer.cpp](../src/rhi/FrameRenderer.cpp).

`McpReplies` bounds diagnostic text at UTF-8 codepoint boundaries and preserves the compatibility error fields. Incremental state uses bounded baselines owned by the connection handler. The engine prepares typed snapshots and the transport compares and serializes them after the engine has fulfilled the control request. `get_render_graph` pages an initial-frame summary from the active generation and includes barrier details on verbose requests. [McpReplies.cpp](../src/control/McpReplies.cpp), [McpRevisions.cpp](../src/control/McpRevisions.cpp), [EngineGraph.cpp](../src/rhi/EngineGraph.cpp).

The socket listens on loopback, and the process trusts local clients. The protocol provides no authentication, per-session isolation, or idle-client expiration. Load and save tools use the process's permissions on the requested paths. Shader compilation and fence waits are on the engine's critical path. The [benchmarks](BENCHMARKS.md) show how a specific frame workload affected concurrent requests.

## Session telemetry

The profiler tab consumes the timestamp history shared with MCP, including the execution mask for skipped passes. The engine samples resident memory and GPU budget twice per second. ControlQueue uses the session Telemetry instance or an in-memory counter instance without a writer. The editor reads a short snapshot and queues cancellation by ID. EngineControl handles the request between frames without holding a telemetry lock during rendering.


The transport measures serialized request and reply sizes and the engine contributes compiler, load, render and GPU samples. Producers submit value objects to a bounded telemetry queue under a short mutex. A single writer owns the file, emits and flushes complete JSONL events, and samples process CPU and RSS. The writer drains after the engine and transports stop. Model metadata follows the originating connection and the request or job ID connects transport and engine observations. [Telemetry.cpp](../src/core/Telemetry.cpp), [ProcessMetrics.cpp](../src/core/ProcessMetrics.cpp), [McpHandler.cpp](../src/control/McpHandler.cpp).

Timestamp queries are collected after the frame fence. Batch statistics use those results and host frame times. Device-local memory budget properties are queried on the engine thread only when the selected physical device advertises the extension. The fallback reports heap capacity and unavailable usage and budget. [GpuProfiler.cpp](../src/rhi/GpuProfiler.cpp), [VulkanContext.cpp](../src/rhi/VulkanContext.cpp).

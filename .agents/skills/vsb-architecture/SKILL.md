---
name: vsb-architecture
description: Current map of virtualSandbox modules and layer boundaries. Read it before exploring the repository or adding directories.
---

# virtualSandbox architecture

- `src/core/` contains the CLI, camera, and reporting without depending on the editor or Vulkan.
- `src/rhi/` owns GPU resources and synchronization. It uses Vulkan 1.3, dynamic rendering without `VkRenderPass`, and Synchronization2. RmlUi uses a dynamic-rendering presentation pass and releases UI resources after all referencing frame slots complete.
- `src/sandbox/` turns experiment manifests, shaders, and assets into passes and GPU resources. Keep experiment execution logic here.
- `src/control/` handles MCP transport and queues actions for the main thread. Use the 15-tool catalog documented in `SANDBOX_SPEC.md`.
- `src/editor/` owns the RmlUi Project Hub and Workspace. RmlViewport and Gizmo handle picking and gestures. RmlOverlay composites guides by default in Edit into private per-slot images with read-only reverse-Z scene depth. Keep DrawImage clean and bypass guides during playback and headless runs. RmlFiles and LeaveGuard protect scene replacement and saving. RmlWorkspace, RmlOperations and RmlBindings route edits through CommandBus. EditorServices handles experiment discovery and asset assignment. The thumbnail LRU pins uploads and borrowed descriptors until their frame slots retire. Load the dynamic module only for windows. Keep AssetOps and ProjectManager independent of the UI and Vulkan.
- `experiments/` contains manifests, shaders, and assets. Add or iterate on experiments without changing C++.
- `docs/` covers engine flows and reproducible GPU, host, and MCP measurements.
- `src/scene/` isolates EnTT, hierarchy, `.vsb.toml` serialization, picking, and `CommandBus` from RmlUi and Vulkan. Use `scene_command` for entity operations.
- The original neural profile uses a 2D SiLU MLP, centered spatial differences and fixed-order Adam reductions. NeuralModel validates VSBN v1/v2 and expands disk weights to FP32. ModelExport saves v2 on request. NeuralReadback copies a 64-byte snapshot per slot for the profiler, telemetry and MCP. See SANDBOX_SPEC.md for both layouts.
- neural_sdf_3d_train uses NeuralSamples for fixed CSG or closed glTF data, a 27-32-32-1 SiLU network and tetrahedral differences. Experiment repeats six compute passes per Adam step with stable descriptors, then evaluates and reads back once per frame. ModelExport supports FP32 and FP16.
- NeuralSurface decodes VSBN v2 for CPU picking and packed FP16 storage. SurfaceBuffers shares models by canonical path. SurfacePass selects a dynamic FP16 UBO or FP32 SSBO fallback. Forward and shadows share double-angle encoding and guarded tracing. Selected neural surfaces emit the private R8 mask during Forward. Run tests/neural_pbr_smoke.py and tests/editor_neural_3d.py with the executable path.
- CTest registers 55 tests in each configuration. Run `python scripts/sync_arch_skill.py` after updating tracked paths in the Git index. Check the generated map with `python -B scripts/sync_arch_skill.py --check`.

<!-- AUTO-ARCH:START -->

## Repository tree

    ./ — 8 other — Engine configuration, documentation, and license.
      .agents/ — 0 files — Agent instructions.
        skills/ — 0 files — Repository skills.
          vsb-architecture/ — 1 other — Engine architecture map.
      assets/ — 0 files — Editor assets.
        ui/ — 0 files — Declarative editor UI assets.
          rml/ — 2 other — RmlUi editor shell and stylesheet.
            fonts/ — 4 other — IBM Plex fonts and distribution license.
      cmake/ — 2 cpp/hpp, 2 other — Pinned dependencies, embedded templates, and integration units.
      docs/ — 2 other — Architecture and benchmarks.
      experiments/ — 0 files — Manifests, shaders, and declarative resources.
        ecs_scene/ — 2 shaders, 3 other — Hierarchical ECS scene, lighting, and graphics pipeline.
        gltf_viewer/ — 2 shaders, 2 other — Scene and shaders for the glTF viewer.
        gpu_sim/ — 4 shaders, 1 other — GPU particle simulation.
        hdri_data/ — 2 shaders, 2 other — HDR texture and binary buffer example.
          assets/ — 3 other — HDR experiment textures and data.
        hello_sdf/ — 2 shaders, 1 other — Minimal SDF ray marching example.
        mrt_smoke/ — 3 shaders, 1 other — Graphics writes HDR and LDR targets for compute composition.
        neural_pbr_showcase/ — 3 other — FP16 neural torus, glTF and directional shadows in Forward HDR.
        neural_sdf_3d_train/ — 12 shaders, 2 other — Tetrahedral Eikonal training, diagnostic tracing and slices.
        neural_sdf_train/ — 12 shaders, 2 other — GPU training, Adam, signed distance field and isolines.
        pbr_showcase/ — 13 shaders, 4 other — Forward glTF PBR, directional shadows, IBL, bloom, and ACES.
        render_2d_smoke/ — 1 shaders, 1 other — Compute heatmap and blended instanced SDF regression scene.
        sdf_showcase/ — 3 shaders, 1 other — SDF scene with finishing effects and post-processing.
      scripts/ — 5 other — Repository automation.
      shaders/ — 0 files — Shared shader sources.
        lib/ — 1 shaders — Differentiable Slang neural network primitives.
      src/ — 1 cpp/hpp — Entry point and C++20 engine modules.
        control/ — 22 cpp/hpp — MCP protocol, local transports, and command queue.
        core/ — 22 cpp/hpp — CLI, reverse-Z camera, reports, and shared utilities.
        editor/ — 46 cpp/hpp — RmlUi Project Hub and Workspace, viewport gestures, and project operations.
        rhi/ — 31 cpp/hpp, 10 shaders — Vulkan resources, frame synchronization, UI presentation and readback.
        sandbox/ — 62 cpp/hpp, 12 shaders — Manifests, passes, reflection, simulation, and asset loading.
        scene/ — 15 cpp/hpp — ECS, hierarchy, TOML serialization, picking, and command history.
      tests/ — 33 cpp/hpp, 1 shaders, 25 other — Editor, scene, and MCP transport tests.

<!-- AUTO-ARCH:END -->

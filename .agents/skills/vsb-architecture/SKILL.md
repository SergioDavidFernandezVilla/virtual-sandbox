---
name: vsb-architecture
description: Current map of virtualSandbox modules and layer boundaries. Read it before exploring the repository or adding directories.
---

# virtualSandbox architecture

- `src/core/` contains the CLI, camera, and reporting without depending on the editor or Vulkan.
- `src/rhi/` owns GPU resources and synchronization. It uses Vulkan 1.3, dynamic rendering without `VkRenderPass`, and Synchronization2. RmlUi uses a dynamic-rendering presentation pass and releases UI resources after all referencing frame slots complete.
- `src/sandbox/` turns experiment manifests, shaders, and assets into passes and GPU resources. Keep experiment execution logic here.
- `src/control/` handles MCP transport and queues actions for the main thread. Use the 15-tool catalog documented in `SANDBOX_SPEC.md`.
- `src/editor/` owns the workspace bars, theme, Inspector, Grid/List Assets and projects. ImGui draws guides on its final UI image. RmlViewport and Gizmo own RmlUi picking and gestures. RmlOverlay composites optional guides into private per-slot images with read-only reverse-Z scene depth. Keep DrawImage clean and bypass guides during playback and headless runs. The default --ui=imgui backend provides the Hub and the full Workspace. The experimental --ui=rmlui module owns the declarative Hub, path forms, panels, gestures, charts and DOM inspection. RmlFiles and LeaveGuard protect scene replacement and saving. RmlWorkspace, RmlOperations and RmlBindings route edits through CommandBus. EditorServices shares experiment discovery and asset assignment across backends. The thumbnail LRU pins uploads and borrowed RmlUi descriptors until their frame slots retire. The executable supplies SDL3 and Vulkan services and loads the module only for a windowed RmlUi session. Keep `AssetOps` and `ProjectManager` independent of ImGui and Vulkan.
- `experiments/` contains manifests, shaders, and assets. Add or iterate on experiments without changing C++.
- `docs/` covers engine flows and reproducible GPU, host, and MCP measurements.
- `src/scene/` isolates EnTT, hierarchy, `.vsb.toml` serialization, picking, and `CommandBus` from ImGui and Vulkan. Use `scene_command` for entity operations.
- Run `python scripts/sync_arch_skill.py` after updating tracked paths in the Git index. Check the generated map with `python -B scripts/sync_arch_skill.py --check`.

<!-- AUTO-ARCH:START -->

## Repository tree

    ./ — 8 other — Engine configuration, documentation, and license.
      .agents/ — 0 files — Agent instructions.
        skills/ — 0 files — Repository skills.
          vsb-architecture/ — 1 other — Engine architecture map.
      assets/ — 0 files — Editor assets.
        ui/ — 0 files — Declarative editor UI assets.
          rml/ — 2 other — Experimental editor shell and stylesheet.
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
        neural_sdf_train/ — 10 shaders, 2 other — GPU training, Adam, signed distance field and isolines.
        pbr_showcase/ — 13 shaders, 4 other — Forward glTF PBR, directional shadows, IBL, bloom, and ACES.
        render_2d_smoke/ — 1 shaders, 1 other — Compute heatmap and blended instanced SDF regression scene.
        sdf_showcase/ — 3 shaders, 1 other — SDF scene with finishing effects and post-processing.
      scripts/ — 3 other — Repository automation.
      shaders/ — 0 files — Shared shader sources.
        lib/ — 1 shaders — Differentiable Slang neural network primitives.
      src/ — 1 cpp/hpp — Entry point and C++20 engine modules.
        control/ — 22 cpp/hpp — MCP protocol, local transports, and command queue.
        core/ — 22 cpp/hpp — CLI, reverse-Z camera, reports, and shared utilities.
        editor/ — 78 cpp/hpp — Project Hub, ImGui Workspace, RmlUi shell, and project operations.
        rhi/ — 35 cpp/hpp, 18 shaders — Vulkan resources, frame synchronization, UI presentation and readback.
        sandbox/ — 57 cpp/hpp, 6 shaders — Manifests, passes, reflection, simulation, and asset loading.
        scene/ — 15 cpp/hpp — ECS, hierarchy, TOML serialization, picking, and command history.
      tests/ — 29 cpp/hpp, 18 other — Editor, scene, and MCP transport tests.

<!-- AUTO-ARCH:END -->

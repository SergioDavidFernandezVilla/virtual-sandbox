---
name: vsb-architecture
description: Current map of virtualSandbox modules and layer boundaries. Read it before exploring the repository or adding directories.
---

# virtualSandbox architecture

- `src/core/` contains the CLI, camera, and reporting without depending on the editor or Vulkan.
- `src/rhi/` owns GPU resources and synchronization. It uses Vulkan 1.3, dynamic rendering without `VkRenderPass`, and Synchronization2.
- `src/sandbox/` turns experiment manifests, shaders, and assets into passes and GPU resources. Keep experiment execution logic here.
- `src/control/` handles MCP transport and queues actions for the main thread. Use the catalog documented in `SANDBOX_SPEC.md`.
- `src/editor/` handles UI and projects. Keep `AssetOps` and `ProjectManager` independent of ImGui and Vulkan.
- `experiments/` contains manifests, shaders, and assets. Add or iterate on experiments without changing C++.
- `docs/` covers engine flows and reproducible GPU, host, and MCP measurements.
- `src/scene/` isolates EnTT, hierarchy, `.vsb.toml` serialization, picking, and `CommandBus` from ImGui and Vulkan. Use `scene_command` for entity operations.
- Run `python scripts/sync_arch_skill.py` after adding, moving, renaming, or removing an engine directory if the build has not already synchronized the map.

<!-- AUTO-ARCH:START -->

## Repository tree

    ./ — 8 other — Engine configuration, documentation, and license.
      .agents/ — 0 files — Agent instructions.
        skills/ — 0 files — Repository skills.
          vsb-architecture/ — 1 other — Engine architecture map.
      cmake/ — 2 cpp/hpp, 2 other — Pinned dependencies, embedded templates, and integration units.
      docs/ — 2 other — Architecture and benchmarks.
      experiments/ — 1 other — Manifests, shaders, and declarative resources.
        ecs_scene/ — 2 shaders, 3 other — Hierarchical ECS scene, lighting, and graphics pipeline.
        gltf_viewer/ — 2 shaders, 2 other — Scene and shaders for the glTF viewer.
        gpu_sim/ — 4 shaders, 1 other — GPU particle simulation.
        hdri_data/ — 2 shaders, 2 other — HDR texture and binary buffer example.
          assets/ — 3 other — HDR experiment textures and data.
        hello_sdf/ — 2 shaders, 1 other — Minimal SDF ray marching example.
        sdf_showcase/ — 3 shaders, 1 other — SDF scene with finishing effects and post-processing.
      scripts/ — 2 other — Repository automation.
      src/ — 1 cpp/hpp — Entry point and C++20 engine modules.
        control/ — 17 cpp/hpp — MCP protocol, local transports, and command queue.
        core/ — 13 cpp/hpp — CLI, reverse-Z camera, reports, and shared utilities.
        editor/ — 30 cpp/hpp — Project Hub, Workspace, project and file operations.
        rhi/ — 18 cpp/hpp — Vulkan resources, synchronization, presentation, and readback.
        sandbox/ — 36 cpp/hpp, 1 other — Manifests, passes, reflection, simulation, and asset loading.
        scene/ — 10 cpp/hpp — ECS, hierarchy, TOML serialization, picking, and command history.
      tests/ — 2 cpp/hpp, 4 other — Editor, scene, and MCP transport tests.

<!-- AUTO-ARCH:END -->

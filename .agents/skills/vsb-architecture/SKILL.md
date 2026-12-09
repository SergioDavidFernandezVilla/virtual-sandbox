---
name: vsb-architecture
description: Mapa vivo de arquitectura, módulos y fronteras de capas de virtualSandbox. Consúltala antes de explorar archivos o añadir carpetas nuevas.
---

# Arquitectura de virtualSandbox

- `src/core/` reúne CLI, cámara e informes sin depender del Editor ni de Vulkan.
- `src/rhi/` posee los recursos GPU y la sincronización. Usa Vulkan 1.3, renderizado dinámico sin `VkRenderPass` y Synchronization2.
- `src/scene/` aísla EnTT, jerarquías, serialización .vsb.toml, picking y CommandBus de ImGui y Vulkan.
- `src/sandbox/` traduce manifiestos, shaders y assets a pases y recursos GPU. Mantén aquí la lógica de ejecución de experimentos.
- `src/control/` gestiona el transporte MCP y encola acciones para el hilo principal. Conserva el catálogo de ocho herramientas. Usa scene_command para operaciones de entidades.
- `src/editor/` gestiona la interfaz y los proyectos. Mantén `AssetOps` y `ProjectManager` libres de ImGui y Vulkan.
- `experiments/` define escenas con manifiestos, shaders y assets. Añade o itera experimentos sin modificar C++.
- `docs/` documenta los flujos del motor y las mediciones reproducibles de GPU, host y MCP.
- Tras crear, mover, renombrar o eliminar una carpeta del motor, ejecuta `python scripts/sync_arch_skill.py` si el build aún no la sincronizó.

<!-- AUTO-ARCH:START -->

## Árbol del repositorio

    ./ — 8 otros — Configuración, documentación y licencia del motor.
      .agents/ — 0 archivos — Instrucciones para agentes.
        skills/ — 0 archivos — Skills del repositorio.
          vsb-architecture/ — 1 otros — Mapa de arquitectura del motor.
      cmake/ — 2 cpp/hpp, 2 otros — Dependencias fijadas, plantillas embebidas y unidades de integración.
      docs/ — 2 otros — TODO: describir módulo
      experiments/ — 1 otros — Manifiestos, shaders y recursos declarativos.
        ecs_scene/ — 2 shaders, 3 otros — Escena ECS jerárquica, luces y pipeline gráfico.
        gltf_viewer/ — 2 shaders, 2 otros — Escena y shaders para el visor glTF.
        gpu_sim/ — 4 shaders, 1 otros — Simulación de partículas en GPU.
        hdri_data/ — 2 shaders, 2 otros — Ejemplo de texturas HDR y buffers binarios.
          assets/ — 3 otros — Texturas y datos del experimento HDR.
        hello_sdf/ — 2 shaders, 1 otros — Ejemplo mínimo de raymarching SDF.
        sdf_showcase/ — 3 shaders, 1 otros — Escena SDF con acabado y posprocesado.
      scripts/ — 2 otros — Automatización del repositorio.
      src/ — 1 cpp/hpp — Punto de entrada y módulos C++20 del motor.
        control/ — 17 cpp/hpp — Protocolo MCP, transportes locales y cola de acciones.
        core/ — 13 cpp/hpp — CLI, cámara Reverse-Z, informes y utilidades comunes.
        editor/ — 29 cpp/hpp — Project Hub, Workspace y operaciones de proyectos y archivos.
        rhi/ — 18 cpp/hpp — Recursos Vulkan, sincronización, presentación y readback.
        sandbox/ — 36 cpp/hpp, 1 otros — Manifiestos, pases, reflexión, simulación y carga de assets.
        scene/ — 10 cpp/hpp — ECS, jerarquía, serialización TOML, picking e historial de comandos.
      tests/ — 2 cpp/hpp, 4 otros — Pruebas del Editor, escenas y transportes MCP.

<!-- AUTO-ARCH:END -->

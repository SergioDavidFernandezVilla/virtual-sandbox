# Arquitectura de virtualSandbox

Esta descripción incluye la revisión ECS auditada localmente. Las referencias a `src/scene/`, `src/control/McpScene.cpp` y al ejemplo `ecs_scene` corresponden a esa revisión.

## Fronteras y propiedad del estado

| Componente | Responsabilidad |
|---|---|
| [CLI y arranque](../src/main.cpp) | Valida argumentos, resuelve proyectos, selecciona modo ventana, headless o MCP y emite el informe. `--mcp-attach` puede actuar como puente sin lanzar otro motor. |
| [Editor](../src/editor) | Project Hub, Workspace, viewport, inspector, jerarquía, exploración de archivos y estado de interfaz. `ProjectManager` y `AssetOps` se compilan en `vsb_project`. |
| Escena (`src/scene/`) | Registro EnTT, IDs externos, transformaciones jerárquicas, picking, guardado TOML e historial. `vsb_scene` se puede probar sin iniciar Vulkan ni ImGui. |
| [Runtime de experimentos](../src/sandbox) | Lee manifiestos, compila shaders a SPIR-V, refleja sus interfaces, carga assets y prepara los pases en orden de declaración. |
| [RHI](../src/rhi) | Posee el contexto Vulkan, comandos, sincronización, swapchain, timestamps, presentación y lectura de imágenes. |
| [Control](../src/control) | Gestiona JSON-RPC por stdio o TCP loopback. Decodifica solicitudes, encola comandos y serializa respuestas. |

## De un manifiesto a un frame

1. `SandboxRuntime` lee un manifiesto de experimento o abre una escena `.vsb.toml` y resuelve su pipeline. Los manifiestos declaran pases, recursos de imagen y buffers. El orden de los pases lo fija el manifiesto. [SandboxRuntime.cpp](../src/sandbox/SandboxRuntime.cpp), [Manifest.cpp](../src/sandbox/Manifest.cpp).
2. `ShaderCompiler` ejecuta `glslc` para GLSL y `slangc` para Slang. La reflexión SPIR-V inspecciona los bindings, parámetros y tamaños de grupo para validar la descripción antes de construir los pipelines. Texturas, mallas y buffers se cargan al preparar el experimento. [ShaderCompiler.cpp](../src/sandbox/ShaderCompiler.cpp), [ShaderReflection.cpp](../src/sandbox/ShaderReflection.cpp), [GpuResources.cpp](../src/sandbox/GpuResources.cpp).
3. `FrameRenderer` espera la fence del slot, prepara el command buffer y registra el trabajo del experimento. El pipeline emplea Synchronization2 para transiciones y dependencias. Los pases gráficos usan renderizado dinámico y comparan profundidad con `GREATER_OR_EQUAL` para Reverse-Z. [FrameRenderer.cpp](../src/rhi/FrameRenderer.cpp), [Frame.cpp](../src/rhi/Frame.cpp), [GraphicsPipeline.cpp](../src/sandbox/GraphicsPipeline.cpp).
4. En ventana, ImGui muestrea `DrawImage` y se presenta sobre el swapchain. Para capturar, el motor copia `DrawImage` a un buffer que puede leer el host y escribe el PNG después de la espera. Headless omite la inicialización de video, la ventana, la superficie y el swapchain. [Engine.cpp](../src/rhi/Engine.cpp), [ImGuiLayer.cpp](../src/rhi/ImGuiLayer.cpp), [ImageUtils.cpp](../src/rhi/ImageUtils.cpp).

El frame de experimento espera la GPU antes de reutilizar descriptores y UBOs que se actualizan en sitio. La sustitución de recursos activos espera al dispositivo y libera el descriptor del viewport antes de reemplazar la imagen. Esto simplifica el tiempo de vida de los recursos y limita el trabajo simultáneo en vuelo. Los timestamps Vulkan cubren los pases instrumentados. El campo `avg_frame_ms` cronometra `draw()` en el host e incluye su espera. [FrameRenderer.cpp](../src/rhi/FrameRenderer.cpp), [GpuProfiler.cpp](../src/rhi/GpuProfiler.cpp), [SandboxRuntime.cpp](../src/sandbox/SandboxRuntime.cpp).

## Recarga y fallos

`SandboxRuntime` construye el nuevo experimento antes de sustituir el actual. Los parámetros compatibles se copian al candidato, y el runtime puede reutilizar texturas y buffers binarios. Un fallo de compilación publica un diagnóstico con archivo, línea y mensaje y deja disponible el experimento anterior. El watcher de ventana compara fecha de modificación y tamaño de los archivos enumerados; los `#include` transitivos quedan fuera de esa lista. F5 o `reload_experiment` fuerzan una nueva compilación. La espera del subprocess del compilador carece de un plazo propio. [SandboxRuntime.cpp](../src/sandbox/SandboxRuntime.cpp), [Experiment.cpp](../src/sandbox/Experiment.cpp), [GpuResources.cpp](../src/sandbox/GpuResources.cpp), [FileWatcher.cpp](../src/sandbox/FileWatcher.cpp), [ShaderCompiler.cpp](../src/sandbox/ShaderCompiler.cpp).

## Edición y persistencia

El editor y `scene_command` usan `CommandBus`. Los IDs de la escena se mantienen al serializar y son el contrato para las operaciones externas. El bus registra una entrada por lote y revierte en orden inverso las operaciones completadas si una operación posterior falla. Se rechazan ciclos de jerarquía. Con `keepWorld`, un cambio de padre requiere que la transformación resultante se pueda expresar como TRS local. El picking intersecta el rayo con los límites de las mallas visibles. Implementación en `src/scene/CommandBus.cpp`, `src/scene/Scene.cpp` y `src/control/McpScene.cpp`.

`src/scene/SceneSave.cpp` escribe TOML en un archivo temporal y lo renombra al destino con `std::filesystem::rename`. El historial y los cambios pendientes viven en memoria. `AssetOps` comprueba rutas canónicas y enlaces dentro del Content Browser. Esa protección se aplica a las operaciones de assets del editor. [AssetOps.cpp](../src/editor/AssetOps.cpp).

## Control local

```mermaid
sequenceDiagram
    participant C as Cliente MCP
    participant T as Transporte stdio o TCP
    participant Q as ControlQueue
    participant E as Motor en el hilo principal
    C->>T: JSON-RPC tools/call
    T->>Q: Decodifica y encola
    Q->>E: Entrega el comando
    E-->>T: Completa el future
    T-->>C: Respuesta JSON-RPC
```

`initialize`, `ping` y `tools/list` se atienden en el transporte. Las acciones sobre el motor pasan por la cola y comparten la escena, la cámara y los recursos de una misma sesión. Un lote de `step_and_capture` ocupa el hilo principal hasta completar sus frames o detectar una solicitud de cierre entre frames. El listener mantiene una solicitud pendiente por cliente, impone un máximo de 64 clientes y limita a 1 MiB la línea TCP. Entre notificaciones de socket puede esperar hasta 40 ms en `poll`. [McpHandler.cpp](../src/control/McpHandler.cpp), [ControlQueue.cpp](../src/control/ControlQueue.cpp), [EngineControl.cpp](../src/rhi/EngineControl.cpp), [TcpControlServer.cpp](../src/control/TcpControlServer.cpp), [LocalSocket.hpp](../src/control/LocalSocket.hpp).

El socket escucha en loopback y el proceso confía en los clientes locales. El protocolo carece de autenticación, aislamiento por sesión y expiración de clientes inactivos. Las herramientas de carga y guardado ejercen los permisos del proceso sobre las rutas solicitadas. La compilación de shaders y la espera de fences ocurren en el camino crítico del motor. Los [benchmarks](BENCHMARKS.md) muestran el coste observado de una carga concreta de frames sobre las solicitudes concurrentes.

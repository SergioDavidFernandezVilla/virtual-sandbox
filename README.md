# virtualSandbox

Motor gráfico de escritorio para ejecutar experimentos Vulkan definidos con TOML, shaders y assets. Abre un experimento en el editor para ajustar parámetros y editar escenas, o ejecuta el mismo pipeline en modo headless para obtener un PNG y un informe JSON. También puedes controlar una sesión local mediante MCP.

> El editor ECS y los benchmarks de esta guía se verificaron en una revisión local en preparación. La rama de documentación publica la guía y el harness. El ejemplo `ecs_scene`, `scene_command` y las comprobaciones ECS requieren el código de esa revisión.

## Inicio rápido en Windows

Abre **Developer PowerShell x64** de Visual Studio con el compilador C++20, CMake 3.24 o posterior y Ninja en `PATH`. Instala el Vulkan SDK con `VK_LAYER_KHRONOS_validation` y confirma que el equipo expone Vulkan 1.3 con dynamic rendering, Synchronization2, buffer device address y descriptor indexing. El primer configure descarga dependencias fijadas desde GitHub.

Desde la raíz del repositorio, comprueba la capa, configura y compila:

```powershell
vulkaninfo --summary | Select-String VK_LAYER_KHRONOS_validation
cmake --preset debug
cmake --build --preset debug
```

Usa el ejecutable que acaba de enlazar CMake. Con el preset Debug y un caché nuevo queda en `build/debug/virtualSandbox.exe`. Si tu caché define `CMAKE_RUNTIME_OUTPUT_DIRECTORY`, ajusta `$exe` al directorio de salida indicado por el build.

```powershell
$exe = './build/debug/virtualSandbox.exe'
& $exe --help
& $exe --run experiments/hello_sdf/experiment.toml --headless --frames 5 `
  --out build/hello_sdf.png --report build/hello_sdf.json --quiet
if ($LASTEXITCODE -ne 0) { throw 'Falló el render headless' }
Get-Content build/hello_sdf.json
```

El resultado esperado es un PNG no uniforme y un JSON con `status: ok`, `frames_rendered: 5`, `shader_errors: []` y `validation_errors: []`. `--out` y `--report` aceptan rutas en directorios existentes. Para Release usa `cmake --preset release` y `cmake --build --preset release`. La capa de validación se habilita en ambas configuraciones.

### Editor y proyectos

Ejecuta `& $exe` para abrir el Project Hub. Puedes abrir una demo directamente con `--run`, o crear un proyecto a partir de una plantilla y renderizar su experimento por defecto. Usa un directorio de proyecto nuevo y un directorio de configuración aislado para el ejemplo:

```powershell
& $exe --create-project build/quickstart-project --name 'Mi laboratorio' `
  --template sdf_lab --config-dir build/quickstart-config
& $exe --project build/quickstart-project --config-dir build/quickstart-config `
  --headless --out build/project.png --report build/project.json --quiet
```

Para abrir el Workspace del proyecto, usa `--project` y `--config-dir` en modo ventana. El viewport muestra `DrawImage`, la misma imagen que se usa para capturas. La captura exporta el render del experimento sin la interfaz del editor.

| Experimento | Qué demuestra |
|---|---|
| [`hello_sdf`](experiments/hello_sdf/experiment.toml) | Raymarching SDF y tonemapping compute |
| [`sdf_showcase`](experiments/sdf_showcase/experiment.toml) | Raymarching, acabado y posprocesado |
| [`gpu_sim`](experiments/gpu_sim/experiment.toml) | Simulación de 65 536 partículas por SSBO y acumulación ping-pong |
| [`gltf_viewer`](experiments/gltf_viewer/experiment.toml) | Carga de glTF y rasterización con profundidad Reverse-Z |
| [`hdri_data`](experiments/hdri_data/experiment.toml) | Texturas HDR y sRGB, mipmaps y buffers binarios |
| `ecs_scene` (revisión ECS) | Jerarquía, picking, luces, gizmo y edición con Undo/Redo |

## Arquitectura

```mermaid
flowchart LR
    CLI[CLI y modos de ejecución] --> Engine[Engine en el hilo principal]
    RPC[MCP por stdio o TCP loopback] --> Queue[ControlQueue]
    Queue --> Engine
    Engine --> Editor[Editor SDL3 e ImGui]
    Engine --> Runtime[SandboxRuntime]
    Editor --> Scene[Escena ECS y CommandBus]
    Engine --> Scene
    Scene --> Runtime
    Files[Manifiesto TOML, shaders y assets] --> Runtime
    Runtime --> Passes[Pases compute y gráficos]
    Passes --> Vulkan[Vulkan 1.3 y DrawImage]
    Vulkan --> Viewport[Viewport y swapchain]
    Vulkan --> Capture[Readback, PNG e informe]
```

- Los pases se ejecutan en el orden del manifiesto. La reflexión SPIR-V vincula parámetros y recursos y permite iterar shaders sin recompilar el ejecutable C++.
- La recarga construye un candidato y conserva los parámetros compatibles. Si falla su compilación, el último experimento válido sigue activo. La GPU se sincroniza antes de sustituir recursos que aún pueden estar en uso.
- El hilo principal ejecuta las acciones del editor y las mutaciones MCP. Eso simplifica la propiedad del estado y hace que una operación larga pueda retrasar las solicitudes siguientes.

Consulta [la arquitectura del motor](docs/ARCHITECTURE.md) y [el contrato de manifiestos y MCP](SANDBOX_SPEC.md) para los flujos y límites de cada capa.

## MCP local

La prueba stdio lista las herramientas, carga un experimento, actualiza parámetros y cámara y guarda una captura:

```powershell
pwsh -NoProfile -File tests/mcp_stdio.ps1 -Executable $exe
```

Para mantener el motor abierto, inicia `& $exe --headless --listen 127.0.0.1:7777` y conecta un cliente mediante `--mcp-attach 127.0.0.1:7777`. [mcp.example.json](mcp.example.json) muestra la configuración de un cliente. JSON-RPC usa una línea UTF-8 por mensaje. El listener comparte escena, cámara y parámetros entre clientes y confía en los procesos locales que se conectan. Ejecuta únicamente experimentos de confianza y elige destinos de captura que puedas sobrescribir.

## Entorno

| Variable o ajuste | Uso |
|---|---|
| `VULKAN_SDK` | CMake busca el SDK. En ejecución, el motor intenta localizar `glslc` o `slangc` en su directorio `Bin` en Windows o `bin` en otros sistemas. |
| `PATH` | Permite encontrar las herramientas de build y los compiladores de shaders cuando el ejecutable correspondiente falta en el SDK indicado. Las demos incluidas usan `glslc`. |
| `SystemRoot` | Windows proporciona esta variable. El editor la usa para intentar cargar Segoe UI. |
| `--config-dir` | Ubicación opcional del estado del editor. Por defecto se usa el directorio de preferencias de SDL. |

La aplicación usa configuración local en TOML. Los experimentos incluyen sus manifiestos y assets de ejemplo.

## Pruebas y mediciones

```powershell
ctest --test-dir build/debug --output-on-failure
ctest --test-dir build/release --output-on-failure
pwsh -NoProfile -File tests/mcp_stdio.ps1 -Executable $exe
python tests/mcp_attach.py $exe
python tests/mcp_assets.py $exe
git diff --check
```

En la revisión ECS, CTest registra dos ejecutables sin GPU. Esa revisión también añade `python tests/mcp_scene.py $exe` y `python scripts/sync_arch_skill.py --check`. Las pruebas MCP requieren Vulkan, Python 3 o PowerShell 7 según el script, y loopback disponible para `mcp_attach.py`. El repositorio ejecuta estas comprobaciones localmente y carece de un workflow de CI configurado. CMake habilita advertencias para los targets propios.

[Benchmarks reproducibles](docs/BENCHMARKS.md) incluye comandos, muestras de referencia, tiempos de GPU por pase, tiempos en host y latencia MCP. Los resultados corresponden a una máquina y una compilación Release con validación Vulkan habilitada.

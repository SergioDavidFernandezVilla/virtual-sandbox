# virtualSandbox

C++20, Vulkan 1.3, target `virtualSandbox`, namespace `vsb`.

## Mapa

- `src/main.cpp` conecta la CLI, el motor y el informe.
- `src/core/` contiene la CLI, la cámara Reverse-Z, el JSON y la destrucción LIFO.
- `src/rhi/` posee los objetos GPU, la sincronización, la presentación y el readback.
- `src/control/` contiene el protocolo MCP, los transportes stdio y TCP local y la cola hacia el hilo principal.
- `src/editor/` contiene Project Hub, Workspace, proyectos y operaciones de archivos.
- `src/sandbox/` contiene reflexión, pases compute y gráficos, simulación, carga glTF, texturas y buffers binarios.
- `experiments/` contiene manifiestos y shaders. Para crear un experimento, basta con [SANDBOX_SPEC.md](SANDBOX_SPEC.md).
- `cmake/Dependencies.cmake` fija las versiones de las dependencias.

## Build y prueba

Desde una terminal con compilador C++20, CMake 3.24+, Ninja y Vulkan SDK instalado.
En Windows, abre Developer PowerShell x64 y comprueba que `cmake` y `ninja` estén en PATH.
Busca `slangc` y `glslc` en `VULKAN_SDK` o PATH. Si falta `slangc`, usa GLSL `.comp` con `glslc`; el ejemplo incluido ya usa GLSL.

```powershell
vulkaninfo --summary | Select-String VK_LAYER_KHRONOS_validation
cmake --preset debug
cmake --build --preset debug
./build/debug/virtualSandbox.exe --headless --frames 3 --out build/m1_test.png --report build/m1_report.json --quiet
if ($LASTEXITCODE -ne 0) { throw 'Falló la prueba del motor' }
Get-Content build/m1_report.json
./build/debug/virtualSandbox.exe --run experiments/hello_sdf/experiment.toml --headless --frames 5 --out build/m2_test.png --report build/m2_report.json --quiet
if ($LASTEXITCODE -ne 0) { throw 'Falló la prueba declarativa' }
Get-Content build/m2_report.json
./build/debug/virtualSandbox.exe --run experiments/gpu_sim/experiment.toml --headless --frames 20 --out build/m3_sim.png --report build/m3_sim.json --quiet
if ($LASTEXITCODE -ne 0) { throw 'Falló la prueba de simulación' }
./build/debug/virtualSandbox.exe --run experiments/gltf_viewer/experiment.toml --headless --frames 3 --out build/m3_gltf.png --report build/m3_gltf.json --quiet
if ($LASTEXITCODE -ne 0) { throw 'Falló la prueba glTF' }
Get-Content build/m3_sim.json, build/m3_gltf.json
```

Las cuatro pruebas pasan con código 0, `status: ok`, `validation_errors: []` y un PNG válido. Los experimentos requieren `shader_errors: []` y contenido no uniforme.
Para Release usa el preset `release` en ambos comandos de CMake.

## Editor y proyectos

- Sin argumentos, la ventana abre el Project Hub. `--project <dir>` abre su Workspace y `--run <toml>` abre un Workspace standalone.
- Usa `--create-project <dir> --name "Mi Proyecto" --template sdf_lab` para crear desde la CLI. `--project <dir> --headless` renderiza el experimento por defecto.
- `--config-dir <dir>` aísla los proyectos recientes y el layout standalone. Ejecuta `ctest --test-dir build/debug --output-on-failure` para probar proyectos y operaciones de archivos.
- El Viewport usa DrawImage como textura ImGui. Libera el descriptor antes de reemplazar la imagen y conserva el readback de DrawImage para las capturas.

## Control en vivo

- Abre la ventana persistente con `./build/debug/virtualSandbox.exe --listen`. Usa `--headless --listen` para servir sin ventana. En ambos modos el listener sigue abierto al desconectar un cliente.
- Usa `mcp.example.json` desde la raíz o configura el ejecutable con una ruta absoluta. El ejemplo usa `--mcp-attach 127.0.0.1:7777 --fallback-headless`. El modo directo `--mcp --headless` sigue disponible.
- Consulta las siete herramientas en [SANDBOX_SPEC.md](SANDBOX_SPEC.md). En MCP, reserva stdout para JSON-RPC y escribe un mensaje por línea. Cierra la ventana o usa Ctrl+C/Ctrl+Break para detener el listener.
- Desde PowerShell 7 ejecuta `./tests/mcp_stdio.ps1` tras compilar Debug. Comprueba el catálogo, los cambios en vivo, `build/m4_mcp.png`, los tiempos GPU y el cierre por EOF.
- Ejecuta `python tests/mcp_attach.py` para probar persistencia, clientes simultáneos y fallback por loopback.
- Ejecuta `python tests/mcp_assets.py` para verificar el catálogo MCP, los metadatos de texturas y SSBOs y la recarga forzada.

## Reglas

- Mantén GPU, CLI y experimentos separados. Los manifiestos y shaders deben poder iterarse sin leer ni recompilar `src/rhi/`.
- Mantén cada archivo centrado en una responsabilidad y por debajo de unas 250–300 líneas.
- Conserva el renderizado dinámico y Synchronization2. Usa DrawImage también en modo ventana.
- Conserva los 32 bytes de `Globals` y los 288 bytes de `Camera`. Los pases gráficos con profundidad usan Reverse-Z.
- En headless, omite SDL, la superficie y el swapchain. Mantén la salida de consola silenciosa con `--quiet`.
- Conserva el esquema del informe sin `--run`. Con `--run`, incluye los tiempos por pase y los errores estructurados de shaders o del manifiesto.
- Espera a la GPU antes de destruir recursos y libera las dependencias en orden inverso.

<!-- postman-cli:installation:start -->
Postman CLI is installed on this device, and can be used for API Engineering work.
<!-- postman-cli:installation:end -->

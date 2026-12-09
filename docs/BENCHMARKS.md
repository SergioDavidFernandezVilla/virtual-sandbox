# Benchmarks de virtualSandbox

**Todas las mediciones Release de esta página corrieron con `VK_LAYER_KHRONOS_validation` habilitada y synchronization validation activa.** El [constructor Vulkan](../src/rhi/VulkanContext.cpp) habilita ambas en Release y Debug. Una ejecución Release de diagnóstico con `VK_LOADER_DEBUG=layer` devolvió código `0` y el loader imprimió `Insert instance layer "VK_LAYER_KHRONOS_validation"`. Las rondas cronometradas se ejecutaron con el diagnóstico adicional del loader desactivado.

## Entorno y reproducción

Medición local del 9 de diciembre de 2026. Se construyó el árbol de trabajo sobre `622e68c`, que incluía cambios locales y archivos de ECS aún sin versionar. SHA-256 del ejecutable Release medido: `b81cfba18512763f17cb79d67f76f9a7c748f618e636068e278e3dbe5800dd50`.

Usa el binario de la revisión auditada para reproducir estas cifras. El commit de documentación aporta el harness y los resultados observados.

| Componente | Valor de la ejecución |
|---|---|
| Sistema y CPU | Windows build `26300`, AMD Ryzen 7 8700G |
| GPU y driver | AMD Radeon 780M Graphics, driver `26.11.2 (LLPC)` |
| SDK y validación | Vulkan SDK `1.4.363.1`, capa `1.4.363`, shaderc `v2026.4` |
| Toolchain | Developer PowerShell x64, MSVC `14.51.36231`, CMake `4.3.1-msvc1`, Ninja `1.13.2`, Python `3.14.2` |
| Configuración de medida | Release, headless, 1280 × 720, hot reload automático desactivado |

Desde la raíz, en Developer PowerShell x64:

```powershell
cmake --preset release
cmake --build --preset release
python scripts/benchmark.py --exe build/release/virtualSandbox.exe --mode gpu
python scripts/benchmark.py --exe build/release/virtualSandbox.exe --mode mcp
```

El [harness](../scripts/benchmark.py) escribe `build/bench/gpu.json` y `build/bench/mcp.json`, con muestras crudas y resúmenes. También conserva los informes de arranque y los PNG en ese directorio. Cada modo terminó con código de salida `0`. Los percentiles usan rango más próximo, `ceil(p × n)`, con `p` expresado como fracción. El modo MCP usa `127.0.0.1:17779` por defecto. La opción `--port` permite elegir otro puerto libre.

## Timestamps GPU por pase

Una sesión MCP stdio por experimento. Tras el frame de carga y 30 frames de calentamiento se registraron 300 frames, solicitados de uno en uno y sin PNG. `total GPU` mide desde el primer timestamp al último. Las filas individuales muestran el intervalo que instrumenta cada pase. El pase `init_particles` tiene `once = true` y se ejecuta al inicio de `gpu_sim`, fuera de la ventana de muestreo.

| Experimento | Intervalo | p50 (ms GPU) | p95 (ms GPU) | p99 (ms GPU) |
|---|---|---:|---:|---:|
| `hello_sdf` | total GPU | 0.472 | 0.491 | 0.505 |
| `hello_sdf` | `sdf_march` | 0.325 | 0.340 | 0.342 |
| `hello_sdf` | `tonemap` | 0.146 | 0.159 | 0.163 |
| `gpu_sim` | total GPU | 0.439 | 0.466 | 0.480 |
| `gpu_sim` | `advance_particles` | 0.038 | 0.054 | 0.055 |
| `gpu_sim` | `update_particles` | 0.259 | 0.269 | 0.279 |
| `gpu_sim` | `tonemap` | 0.142 | 0.148 | 0.154 |

## Tiempo en host y tiempo de pared

Cada celda es la mediana de cinco procesos nuevos por experimento y modalidad. Cada proceso se inicia, carga y compila el experimento, renderiza un frame, escribe un informe y sale. La modalidad con PNG también hace readback y codifica la imagen. Se conservó el estado normal de los cachés del sistema y del driver entre lanzamientos.

**`avg_frame_ms` se mide con el reloj del host dentro de `FrameRenderer::draw`.** Incluye trabajo de CPU como preparación y envío, espera de GPU, recopilación de timestamps y, en la modalidad con captura, la copia del render. El tiempo de pared del proceso incluye además el arranque, la compilación de shaders, el informe y la escritura del PNG cuando corresponde. Cada medida responde a una pregunta distinta. [FrameRenderer.cpp](../src/rhi/FrameRenderer.cpp), [Engine.cpp](../src/rhi/Engine.cpp), [Report.cpp](../src/core/Report.cpp).

| Experimento | Salida | Mediana `avg_frame_ms` (ms host) | Mediana de pared (ms) |
|---|---|---:|---:|
| `hello_sdf` | informe | 1.972 | 456.86 |
| `hello_sdf` | informe y PNG | 2.199 | 516.61 |
| `gpu_sim` | informe | 3.073 | 600.07 |
| `gpu_sim` | informe y PNG | 3.893 | 716.21 |

## Latencia MCP por loopback

`get_state` por TCP directo con una petición en vuelo por cliente. Cada cliente inicializó su sesión, hizo una petición de calentamiento y midió 100 llamadas desde su envío hasta la respuesta JSON-RPC decodificada. En la variante con carga, un cliente auxiliar enviaba lotes sucesivos de 20 frames de `gpu_sim` sin PNG. Cada combinación se midió una vez. Se recibieron las 4 200 respuestas medidas sin errores ni timeouts y el motor devolvió `validation_errors: []`.

| Clientes de lectura | Lotes de 20 completados | Respuestas medidas | p50 RTT (ms) | p95 RTT (ms) | p99 RTT (ms) |
|---:|---:|---:|---:|---:|---:|
| 1 | 0 | 100 | 46.333 | 46.877 | 47.331 |
| 1 | 57 | 100 | 45.438 | 46.594 | 46.752 |
| 4 | 0 | 400 | 0.261 | 0.441 | 0.549 |
| 4 | 62 | 400 | 45.252 | 46.517 | 47.032 |
| 16 | 0 | 1 600 | 0.745 | 1.514 | 1.999 |
| 16 | 64 | 1 600 | 44.435 | 46.820 | 48.143 |

La ronda de un solo cliente sin carga quedó cerca del intervalo de polling del listener. Sockets activos pueden despertar el transporte antes de ese intervalo. Esta ejecución preserva la diferencia observada entre rondas. Atribuirla al polling, a la planificación del hilo principal o al sistema operativo requeriría instrumentar dichos tramos y repetir las rondas en distinto orden. [TcpControlServer.cpp](../src/control/TcpControlServer.cpp), [Engine.cpp](../src/rhi/Engine.cpp).

## Recuperación de recarga

Antes de las rondas TCP, el harness copió `hello_sdf` a un directorio temporal bajo `build/bench/`, insertó un error deliberado en la copia y ejecutó `reload_experiment`. El motor devolvió un diagnóstico de shader y conservó el experimento, su contador y sus pases. Después de restaurar el archivo, recargó y renderizó el frame `1` de la nueva instancia sin errores de validación. La sonda comprueba recuperación tras un error de compilación. La recuperación ante pérdida del dispositivo GPU queda **[FALTA MEDIR]**.

## Del configure Debug al primer PNG

Se midió el mismo árbol local, con la toolchain ya instalada, a partir de un directorio de build nuevo. Las tres primeras etapas sumaron **65.978 s** hasta generar el PNG. Se incluye la descarga de dependencias durante `configure`. El clonado del repositorio y la instalación del SDK y Visual Studio quedan fuera de ese tiempo.

```powershell
cmake --preset debug -B build/quickstart-verify
cmake --build build/quickstart-verify
& ./build/quickstart-verify/virtualSandbox.exe --run experiments/hello_sdf/experiment.toml `
  --headless --frames 5 --out build/hello_sdf.png --report build/hello_sdf.json --quiet
```

| Etapa | Directorio nuevo (s) | Repetición en el mismo directorio (s) |
|---|---:|---:|
| Configure | 41.762 | 8.338 |
| Build | 23.483 | 5.564 |
| Inicio, render de 5 frames, informe y PNG | 0.733 | 0.707 |

Las seis invocaciones terminaron con código `0`. Los dos informes registraron `status: ok`, 5 frames y arreglos vacíos de errores de shader y validación. La repetición reutilizó las fuentes descargadas; Ninja volvió a compilar parte de SDL.

## Alcance de los resultados

Valores de una máquina y una corrida por combinación, con validación activa. Las medidas headless omiten la composición de ImGui y la presentación del swapchain. La variante TCP usa un experimento compartido en un solo proceso. Las cifras de tiempo de pared incluyen cachés que pueden variar con el estado del sistema. Los resultados describen las cargas y resoluciones de las tablas.

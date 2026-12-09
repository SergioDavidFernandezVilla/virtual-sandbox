# virtualSandbox

Motor gráfico de escritorio C++20 y Vulkan 1.3. El Hito 1 limpia una imagen GPU con un color animado determinista. El modo ventana la presenta mediante SDL3 y el modo headless permite exportar el último frame a PNG.

## Requisitos

- Compilador C++20, CMake 3.24 o superior y Ninja.
- Vulkan SDK con `VK_LAYER_KHRONOS_validation` y una GPU con Vulkan 1.3, renderizado dinámico, Synchronization2, Buffer Device Address y Descriptor Indexing.
- Acceso a GitHub en la primera configuración para descargar las dependencias fijadas.
- En Windows, ejecuta los comandos desde Developer PowerShell x64 para Visual Studio con CMake y Ninja en PATH.

## Inicio rápido

```powershell
cmake --preset debug
cmake --build --preset debug
./build/debug/virtualSandbox.exe
```

Pulsa Esc o cierra la ventana para salir. El preset `release` genera el ejecutable en `build/release`.

## Prueba headless

```powershell
./build/debug/virtualSandbox.exe --headless --frames 3 --out build/m1_test.png --report build/m1_report.json --quiet
$LASTEXITCODE
Get-Content build/m1_report.json
```

Headless renderiza un frame por defecto. Usa `--width` y `--height` para ajustar la resolución inicial de 1280 × 720. `--out` y `--report` son opcionales y aceptan rutas en directorios existentes. El informe registra `status: error` y el proceso devuelve un código distinto de cero si falla la ejecución o se detectan diagnósticos de validación. En modo ventana, `--frames N` permite cerrar automáticamente tras N frames.

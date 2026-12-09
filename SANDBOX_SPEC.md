# Contrato de experimentos

Cada experimento se define con TOML, shaders y opcionalmente geometría en `experiments/<nombre>/`.

## Escena y cámara

```toml
[scene]
name = "ejemplo"
resolution = [1280, 720]

[scene.camera]
mode = "orbit"
pos = [0.0, 1.5, 4.0]
target = [0.0, 0.0, 0.0]
fov = 60.0
near = 0.05
far = 200.0
```

`resolution` contiene dos enteros positivos. En headless, `--width` y `--height` pueden reemplazar cada dimensión. En el editor fijan el tamaño inicial de la ventana y el Viewport determina el tamaño de render. La cámara es opcional y usa los valores del ejemplo por defecto. `mode` admite `orbit` y `free`. `fov` es vertical y se expresa en grados. En headless la cámara usa los valores del TOML. `--camera x,y,z:tx,ty,tz` reemplaza posición y objetivo.

En ventana, arrastra con clic izquierdo para orbitar, con clic medio o Shift+izquierdo para desplazar el objetivo, y usa la rueda para acercar. En modo libre, mantén el botón derecho y usa WASD y Q/E. Shift acelera. C cambia de modo y R reinicia la cámara. En ImGui también están el selector y el botón de reinicio. La cámara recibe input sobre el Viewport o durante un arrastre que empezó dentro de él.

## Recursos persistentes

```toml
[resources]
trail = { format = "rgba16f", scale = 1.0, ping_pong = true }
hdr_out = { format = "rgba16f" }

[buffers]
particles = { count = 65536, stride = 32, init = "zero" }

[meshes]
cube = { path = "cube.gltf" }
```

- Las imágenes admiten `rgba8` y `rgba16f`. `scale` vale 1 por defecto. Se redondea al entero más cercano con un mínimo de un píxel. `final` es una imagen reservada con formato `rgba8` y tamaño de la escena. Al menos un pase debe escribirla.
- `ping_pong = true` reserva dos imágenes, ambas limpias a cero. Solo entrada lee la actual. Solo salida escribe la actual. Entrada y salida juntas leen la actual, escriben la alterna y la convierten en actual para el siguiente pase o frame. Puedes nombrar esos bindings, por ejemplo, `trail_in` y `trail_out`.
- Los SSBO usan `count` elementos con `stride` positivo y múltiplo de cuatro bytes, igual al stride del shader. `init = "zero"` (por defecto) los limpia en la GPU. Con `init = "none"`, un pase debe escribir antes de la primera lectura.
- Ctrl+R o **Reset Sim** limpia los recursos inicializados, vuelve a la primera imagen ping-pong y reinicia el contador, el tiempo y los pases `once`. La recarga aplica el mismo reinicio y conserva los parámetros compatibles.
- Las mallas cargan primitivas de triángulos del glTF 2.0 o GLB con posiciones, normales, UV0 e índices. Se aplican las transformaciones de la escena. Si faltan normales se generan y si faltan UV se usan ceros.

### Texturas e inicialización binaria

```toml
[textures]
albedo = { path = "assets/albedo.png", srgb = true, mipmaps = true, filter = "linear", wrap = "repeat" }
env_map = { path = "assets/studio.hdr", mipmaps = true, filter = "linear", wrap = "clamp" }

[buffers]
spheres = { init_file = "assets/spheres.bin", stride = 32 }
```

- PNG/JPG usa sRGB y `wrap = "repeat"` por defecto. HDR Radiance usa color lineal, `rgba16f` y `wrap = "clamp"`. Puedes elegir `format = "rgba32f"` en HDR. Ambos usan mipmaps y filtrado lineal por defecto. También se admite `filter = "nearest"`.
- Si el formato no admite blit lineal, se conserva solo el nivel base. Si tampoco admite muestreo lineal, se usa filtrado nearest. Para un HDRI equirectangular, el shader convierte la dirección a UV.
- Declara las texturas en `inputs` junto con imágenes de almacenamiento y SSBOs. GLSL admite `sampler2D`. Para descriptores separados de Slang, declara `Texture2D` con el nombre de la textura y `SamplerState` con el sufijo `_sampler` o `Sampler`. Sin coincidencia de nombre, se usa el orden de entradas por tipo.
- `init_file` inicializa el SSBO desde un archivo binario no vacío. Si omites `count`, se infiere de `file_size / stride`. Si lo declaras, el tamaño debe ser exactamente `count * stride`. `init_file` y `init = "zero"` son excluyentes.
- Usa `buffer.data.length()` en GLSL o `GetDimensions()` en Slang. También puedes pasar `count` en `Params`. El layout de `Globals` sigue siendo el mismo.
- Una recarga conserva las texturas y el contenido GPU de los SSBOs de archivo vigentes cuando no cambian la ruta, la configuración, el tamaño ni la fecha de modificación. `reset_sim` restaura el contenido inicial y `once` vuelve a ejecutarse. En ventana, los archivos de texturas y de inicialización también se vigilan.

## Pases compute

```toml
[[pass]]
name = "init_particles"
type = "compute"
shader = "init_particles.comp"
once = true
dispatch = "buffer:particles"
outputs = ["particles"]

[[pass]]
name = "draw_trail"
type = "compute"
shader = "trail.comp"
inputs = ["particles", "trail"]
outputs = ["trail"]
params = { decay = 0.92 }
```

Los pases tienen nombres únicos y se ejecutan en orden. `once = true` solo ejecuta el pase al iniciar la simulación y tras reinicio o recarga. Las entradas deben estar inicializadas o escritas por un pase anterior. Si un SSBO figura en entradas y salidas del mismo pase, usa un único binding de lectura y escritura.

Si se omite `dispatch`, el número de grupos se obtiene de la primera salida de imagen redondeando hacia arriba. Las salidas de imagen deben tener el mismo tamaño y `local_size_z` debe ser 1. Con `dispatch = "buffer:<nombre>"`, X se calcula con `count / local_size_x` redondeado hacia arriba, e Y y Z son 1. El shader declara `local_size_y = local_size_z = 1`. `dispatch = [X, Y, Z]` fija el **número de grupos**. Si declaras `workgroup_size`, debe coincidir con el tamaño local fijo reflejado.

## Pases gráficos

```toml
[[pass]]
name = "draw_mesh"
type = "graphics"
vertex = "mesh.vert"
fragment = "mesh.frag"
mesh = "cube"
depth = true
cull = "back"
clear_color = [0.05, 0.06, 0.08, 1.0]
outputs = ["final"]
params = { light_dir = [0.5, 1.0, 0.6], roughness = 0.4 }
```

Un pase gráfico tiene una salida de color `rgba8` o `rgba16f`. Esa salida se vincula como attachment. Con `clear_color` se limpia. Si se omite, se carga el contenido previamente inicializado. `depth` vale `true` por defecto y activa Reverse-Z con D32, borrado a 0 y comparación `GREATER_OR_EQUAL`. `cull` admite `back` (por defecto), `front` y `none`.

Cada vértice ocupa 32 bytes. Los atributos disponibles son posición `vec3` (location 0, offset 0), normal `vec3` (location 1, offset 16), `u` float (location 2, offset 12) y `v` float (location 3, offset 28). El fragment shader escribe el color en location 0.

## Convenciones de shaders

Todas las rutas son relativas al manifiesto. GLSL usa `main` en `.comp`, `.vert` o `.frag` con `glslc`. Slang usa `computeMain`, `vertexMain` o `fragmentMain` con `slangc`. El runtime vigila el TOML, los shaders y las mallas referenciadas. F5 también vuelve a cargar sus dependencias.

**Bindings.** Usa descriptores individuales en el set 0. Las imágenes de almacenamiento son 2D con formato explícito. En GLSL usa `readonly` para entradas, `writeonly` para salidas y `std430` para SSBOs. En Slang usa `RWTexture2D` con `[[vk::image_format("rgba8")]]` o `rgba16f`, y accede según el rol declarado. El motor enlaza primero los nombres coincidentes y luego asigna los recursos restantes en orden de inputs y outputs por binding ascendente. Protege los accesos fuera de rango. Los bindings compartidos por vertex y fragment deben tener tipos, formatos y layouts compatibles.

**Globals.** Push constants opcionales de 32 bytes. `resolution` es la extensión de salida del pase o la de escena para un pase solo de buffers. El primer frame vale 0 y el tiempo headless avanza en pasos de 1/60 s.

```glsl
layout(push_constant) uniform Globals {
    uvec2 resolution;
    float time;
    float delta_time;
    uint frame;
    uint _pad0, _pad1, _pad2;
} globals;
```

**Camera.** Bloque uniforme opcional de 288 bytes. En Slang usa `ConstantBuffer<Camera>` con los mismos miembros y matrices columna mayor.

```glsl
layout(std140, set = 0, binding = 0) uniform Camera {
    mat4 view;
    mat4 proj;
    mat4 view_proj;
    mat4 inv_view_proj;
    vec4 position_fov;  // xyz posición, w FOV en radianes
    vec4 forward_near;  // xyz dirección, w near
} camera;
```

**Params.** Bloque uniforme opcional `std140` o `ConstantBuffer<Params>` en Slang. Los valores iniciales se declaran por nombre en `params`. Admite `float`, `int`, `uint`, `bool` y vectores float de 2 a 4 componentes. Los valores omitidos empiezan en cero. Usa un inicializador TOML `true` o `false` para distinguir un booleano de su representación entera compilada.

## Proyectos del editor

Abre el Project Hub sin argumentos, `--project <dir>` para abrir el proyecto directamente o `--run <toml>` para editar un experimento standalone. Puedes crear un proyecto desde la CLI sin abrir el editor.

```powershell
./build/debug/virtualSandbox.exe --create-project build/demo --name "Mi Proyecto" --template sdf_lab
./build/debug/virtualSandbox.exe --project build/demo --headless --frames 3 --out build/demo.png
```

```toml
[project]
name = "Mi Proyecto"
engine_version = "0.6.0"
default_experiment = "experiments/main/experiment.toml"
```

Guarda ese TOML como `project.vsb.toml` en la raíz del proyecto. Usa una ruta relativa al proyecto para el experimento por defecto. Las plantillas `blank_compute`, `sdf_lab`, `gpu_sim` y `scene_3d` incluyen un experimento autocontenido en `experiments/main/`. Los directorios `assets/textures/`, `assets/meshes/` y `assets/models/` sirven para archivos del proyecto. El editor guarda capturas en `captures/` y el docking en `.vsb/layout.ini`.

Los proyectos recientes y `standalone_layout.ini` se guardan en el directorio de preferencias de SDL. `--config-dir <dir>` permite usar otro directorio. Las capturas standalone van a `captures/` dentro de ese directorio. Cuando cambia el tamaño del Viewport, se reconstruyen los recursos y se conservan la cámara y los parámetros compatibles. Se reinicia el estado de simulación.

## Pruebas headless

```powershell
./build/debug/virtualSandbox.exe --run experiments/gpu_sim/experiment.toml --headless --frames 20 --out build/m3_sim.png --report build/m3_sim.json --quiet
./build/debug/virtualSandbox.exe --run experiments/gltf_viewer/experiment.toml --headless --frames 3 --out build/m3_gltf.png --report build/m3_gltf.json --quiet
```

Los comandos pasan con código 0, un PNG válido, `shader_errors: []` y `validation_errors: []`. Un diagnóstico de carga registra `file`, `line` y `message`. La línea 0 indica que no hay una línea de código asociada.

## MCP local

Lanza `./build/debug/virtualSandbox.exe --mcp --headless` desde la raíz. Omite `--headless` para control en ventana. El transporte usa JSON-RPC 2.0 en UTF-8, una línea por mensaje. Envía `initialize` con `protocolVersion: "2024-11-05"` y luego `notifications/initialized`. Cierra stdin para terminar.

Tras `tools/list`, invoca `tools/call` con `params: {"name":"…","arguments":{…}}`. Decodifica el JSON compacto de `result.content[0].text`. `result.isError` indica un error de ejecución. Las rutas relativas de `load_experiment` se resuelven desde la raíz del proyecto activo, o desde el directorio de trabajo si no hay proyecto.

| Herramienta | Argumentos y resultado |
|---|---|
| `load_experiment` | `{"path":"experiments/gltf_viewer/experiment.toml"}` → nombre, pases y errores. En headless renderiza un frame al cargar. |
| `reload_experiment` | `{"reload_assets":false}` → recompila y conserva valores compatibles. Con `true`, vuelve a cargar todos los assets. Si falla, sigue activo el último experimento válido. |
| `get_state` | `{}` → experimento, resolución, contador, cámara, parámetros, metadatos de assets y `project` (`{"name":"…","root":"…"}` o `null`). |
| `set_params` | `{"pass":"draw_mesh","values":{"roughness":0.75}}` → `applied` e `invalid`. Aplica las entradas válidas aunque otras fallen. |
| `set_camera` | `{"pos":[0,2,5],"target":[0,0,0],"fov":55,"mode":"orbit"}` → cámara actualizada. Todos los campos son opcionales. |
| `step_and_capture` | `{"frames":3,"out":"build/m4_mcp.png","reset_sim":false}` → contador, PNG, tiempos GPU y diagnósticos. `frames` vale 1 por defecto, `out` es opcional. |
| `get_gpu_timings` | `{}` → `last` y `avg_30`, con total y tiempos por pase en ms, y `samples` en la ventana de medición. |

En headless solo se avanza al cargar o llamar a `step_and_capture`. `reset_sim: true` reinicia la simulación antes de avanzar los frames pedidos. En ventana, los frames interactivos avanzan el contador mientras la simulación está en Play. Pause permite avanzar con Step +1. Una captura siempre lee `DrawImage` sin la superposición ImGui.

Las métricas miden el trabajo de los pases en GPU. En el promedio móvil, los pases `once` omitidos aportan cero en esos frames. Si la cola no admite timestamps, los tiempos son cero. El informe CLI conserva la media por ejecución de cada pase.

`get_state.textures` devuelve `name`, `size`, `format` y `mipmaps` (número de niveles reales). `get_state.buffers` devuelve `name`, `count`, `stride` y `source` para SSBOs de archivo. Los errores de assets aparecen en `shader_errors` con la fila del manifiesto.

### Ventana persistente

```powershell
./build/debug/virtualSandbox.exe --listen 127.0.0.1:7777
```

Conecta el cliente stdio con `--mcp-attach 127.0.0.1:7777`. Ambas opciones usan ese destino por defecto y aceptan `localhost` como alias. Añade `--headless` al listener para servir sin ventana. Cada cliente usa las mismas siete herramientas. La escena, los parámetros y la cámara se comparten entre sesiones.

Cerrar stdin de un puente deja el listener activo. Cierra la ventana o usa Ctrl+C/Ctrl+Break para detenerlo. Si el puente arranca con `--fallback-headless` y el puerto está cerrado, abre una sesión stdio headless y escribe un aviso en stderr.

# Experiment specification

Define each experiment with TOML, shaders, and optional geometry under `experiments/<name>/`.

## Scene and camera

```toml
[scene]
name = "example"
resolution = [1280, 720]

[scene.camera]
mode = "orbit"
pos = [0.0, 1.5, 4.0]
target = [0.0, 0.0, 0.0]
fov = 60.0
near = 0.05
far = 200.0
```

`resolution` contains two positive integers. In headless mode, `--width` and `--height` can override either dimension. In the editor, they set the initial window size and the viewport determines the render size. The optional camera uses the example's values by default. `mode` accepts `orbit` and `free`. `fov` specifies the vertical field of view in degrees. Headless runs use the camera values from TOML. `--camera x,y,z:tx,ty,tz` overrides the position and target.

In windowed mode, drag with the left mouse button to orbit, use the middle button or Shift+left to pan the target, and scroll to zoom. In free mode, hold the right mouse button and use WASD and Q/E. Hold Shift to move faster. Press C to switch modes and R to reset the camera in experiments without ECS. ImGui also provides a mode selector and a reset button. Camera controls receive input over the viewport or during a drag that began inside it.

## ECS scenes (`.vsb.toml`)

Open a scene with `--run experiments/ecs_scene/scene.vsb.toml`, from the Content Browser, or with `load_experiment`. `[scene]` requires `name`. The default resolution is 1280×720, and the camera uses the fields above. `pipeline` points to a TOML file relative to the scene. If omitted, declare resources and passes in the scene file.

```toml
[scene]
name = "scene"
pipeline = "pipeline.toml"

[[entity]]
id = "base"
mesh = "cube"
scale = [2.0, 0.25, 2.0]

[[entity]]
id = "object"
name = "Object"
parent = "base"
pos = [0.0, 3.0, 0.0]
rot = [0.0, 35.0, 0.0]
mesh = "cube"
color = [0.85, 0.35, 0.2, 1.0]
```

Each `id` is unique and stable. An empty `parent` marks a root entity. The world matrix multiplies the parent's world matrix by the local TRS with XYZ Euler rotations in degrees. `mesh` accepts a `[meshes]` alias or a scene-relative GLB or glTF path. `visible` defaults to `true`, and `color` is linear RGBA. `light` accepts `type` (`directional` or `point`), RGB `color`, `intensity`, and `range`. A directional light points along its local negative Z axis.

Use **Hierarchy** to select, duplicate, rename, delete, or drag an entity onto a new parent. Drop it in the area below the hierarchy to make it a root entity. Use **Inspector** to edit TRS and components. Click in the viewport to select the nearest mesh. Q selects without a gizmo, W translates, E rotates, and R scales. Use **Local / World** to change spaces, Ctrl+Z to undo, Ctrl+Y or Ctrl+Shift+Z to redo, and Ctrl+S to save. Each TRS drag adds one entry to the history shared with MCP.

An ECS graphics pass uses `source = "scene"` or omits `mesh`. It draws all visible meshes and exposes the object index in `Globals.object_index` at byte offset 20. `SceneObjects` is an automatic `std430` SSBO with 160-byte elements (`mat4 model`, `mat4 inv_model`, `vec4 base_color`, `uvec4 meta`). `meta.x` is the entity index and `meta.y` is the active light count. `SceneLights` is an automatic `std140` UBO with eight 48-byte elements (`vec4 position_type`, `vec4 color_intensity`, `vec4 range`). `position_type.w` is 0 for a directional light and 1 for a point light. `color_intensity.w` stores intensity and `range.x` stores range.

## Persistent resources

```toml
[resources]
trail = { format = "rgba16f", scale = 1.0, ping_pong = true }
hdr_out = { format = "rgba16f" }

[buffers]
particles = { count = 65536, stride = 32, init = "zero" }

[meshes]
cube = { path = "cube.gltf" }
```

- Images support `rgba8` and `rgba16f`. `scale` defaults to 1. Scaled dimensions are rounded to the nearest integer, with a minimum of one pixel. `final` is a reserved scene-sized `rgba8` image. At least one pass must write it.
- `ping_pong = true` allocates two images and clears both to zero. An input-only binding reads the current image. An output-only binding writes the current image. When a resource is both an input and an output, the pass reads the current image, writes the alternate image, and makes it current for the next pass or frame. You can name the bindings `trail_in` and `trail_out`, for example.
- SSBOs contain `count` elements. `stride` must be positive, a multiple of four bytes, and equal to the shader stride. `init = "zero"` clears the buffer on the GPU by default. With `init = "none"`, a pass must write the buffer before its first read.
- Ctrl+R or **Reset Sim** clears initialized resources, returns to the first ping-pong image, and resets the frame counter, time, and `once` passes. Reload also resets the simulation and preserves compatible parameters.
- Mesh loading supports triangle primitives from glTF 2.0 or GLB with positions, normals, UV0 coordinates, and indices. The loader applies scene transforms, generates missing normals, and uses zeros for missing UVs.

### Textures and binary initialization

```toml
[textures]
albedo = { path = "assets/albedo.png", srgb = true, mipmaps = true, filter = "linear", wrap = "repeat" }
env_map = { path = "assets/studio.hdr", mipmaps = true, filter = "linear", wrap = "clamp" }

[buffers]
spheres = { init_file = "assets/spheres.bin", stride = 32 }
```

- PNG and JPG textures default to sRGB and `wrap = "repeat"`. Radiance HDR textures default to linear color, `rgba16f`, and `wrap = "clamp"`. HDR textures also support `format = "rgba32f"`. Both texture types default to mipmaps and linear filtering. `filter = "nearest"` is also available.
- Formats without linear blit support keep only the base level. The engine falls back to nearest filtering if the format also lacks linear sampling support. For an equirectangular HDRI, the shader converts a direction to UV coordinates.
- Declare textures in `inputs` alongside storage images and SSBOs. GLSL supports `sampler2D`. For separate Slang descriptors, declare a `Texture2D` with the texture name and a `SamplerState` with the suffix `_sampler` or `Sampler`. Unmatched names use input order by resource type.
- `init_file` initializes an SSBO from a non-empty binary file. If `count` is omitted, the engine infers it from `file_size / stride`. If supplied, the file size must equal `count * stride`. `init_file` and `init = "zero"` are mutually exclusive.
- Use `buffer.data.length()` in GLSL or `GetDimensions()` in Slang. You can also pass `count` in `Params`. The `Globals` layout stays the same.
- Reload reuses textures and GPU contents of file-backed SSBOs when their path, settings, size, and modification time match. `reset_sim` restores the initial contents and runs `once` passes again. Windowed mode also watches texture and initialization files.

## Compute passes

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

Pass names are unique, and passes run in declaration order. `once = true` runs the pass when the simulation starts and after a reset or reload. Inputs must be initialized or written by an earlier pass. If a pass lists an SSBO as both input and output, use one read-write binding.

When `dispatch` is omitted, the engine derives the workgroup counts from the first image output, rounding up. Image outputs must have matching dimensions and `local_size_z` must be 1. With `dispatch = "buffer:<name>"`, X is `count / local_size_x` rounded up, and Y and Z are 1. The shader must declare `local_size_y = local_size_z = 1`. `dispatch = [X, Y, Z]` sets the **number of workgroups**. If specified, `workgroup_size` must match the reflected fixed local size.

## Graphics passes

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

A graphics pass binds one `rgba8` or `rgba16f` color output as an attachment. `clear_color` clears it. If omitted, the pass loads the previously initialized contents. `depth` defaults to `true` and enables reverse-Z with a D32 attachment, a clear value of 0, and `GREATER_OR_EQUAL` comparison. `cull` accepts `back` (the default), `front`, and `none`.

Each vertex occupies 32 bytes. Available attributes are `vec3` position (location 0, offset 0), `vec3` normal (location 1, offset 16), `float` U (location 2, offset 12), and `float` V (location 3, offset 28). The fragment shader writes color at location 0.

## Shader conventions

All paths are relative to the manifest. GLSL uses `main` in `.comp`, `.vert`, or `.frag` files compiled with `glslc`. Slang uses `computeMain`, `vertexMain`, or `fragmentMain` with `slangc`. The runtime watches the TOML, shaders, and referenced meshes. Press F5 to reload their dependencies as well.

**Bindings.** Use individual descriptors in set 0. Storage images are 2D and require an explicit format. In GLSL, use `readonly` for inputs, `writeonly` for outputs, and `std430` for SSBOs. In Slang, use `RWTexture2D` with `[[vk::image_format("rgba8")]]` or `rgba16f` and access it according to its declared role. The engine binds matching names first, then assigns remaining resources in input and output order by ascending binding number. Guard against out-of-bounds access. Bindings shared by vertex and fragment stages must have compatible types, formats, and layouts.

**Globals.** Optional 32-byte push constants. `resolution` is the pass output extent, or the scene extent for a buffer-only pass. The first frame is 0, and headless time advances in 1/60 s steps.

```glsl
layout(push_constant) uniform Globals {
    uvec2 resolution;
    float time;
    float delta_time;
    uint frame;
    uint object_index, _pad1, _pad2;
} globals;
```

**Camera.** Optional 288-byte uniform block. In Slang, use `ConstantBuffer<Camera>` with the same members and column-major matrices.

```glsl
layout(std140, set = 0, binding = 0) uniform Camera {
    mat4 view;
    mat4 proj;
    mat4 view_proj;
    mat4 inv_view_proj;
    vec4 position_fov;  // xyz: position; w: FOV in radians
    vec4 forward_near;  // xyz: forward direction; w: near plane
} camera;
```

**Params.** Optional `std140` uniform block, or `ConstantBuffer<Params>` in Slang. Declare initial values by name in `params`. Supported types are `float`, `int`, `uint`, `bool`, and two- to four-component float vectors. Omitted values start at zero. Use TOML `true` or `false` to distinguish a Boolean from its compiled integer representation.

## Editor projects

Run without arguments to open the Project Hub. Use `--project <dir>` to open a project directly, or `--run <toml>` to edit a standalone experiment. The CLI can create a project without opening the editor.

```powershell
./build/debug/virtualSandbox.exe --create-project build/demo --name "My Project" --template sdf_lab
./build/debug/virtualSandbox.exe --project build/demo --headless --frames 3 --out build/demo.png
```

```toml
[project]
name = "My Project"
engine_version = "0.6.0"
default_experiment = "experiments/main/experiment.toml"
```

Save this TOML as `project.vsb.toml` at the project root. Use a project-relative path for the default experiment. The `blank_compute`, `sdf_lab`, `gpu_sim`, and `scene_3d` templates include a self-contained experiment under `experiments/main/`. Store project assets in `assets/textures/`, `assets/meshes/`, or `assets/models/`. The editor saves captures under `captures/` and its docking layout in `.vsb/layout.ini`.

Recent projects and `standalone_layout.ini` are stored in the SDL preference directory. `--config-dir <dir>` overrides it. Standalone captures go to `captures/` inside that directory. Resizing the viewport rebuilds resources and resets simulation state while preserving the camera and compatible parameters.

## Headless tests

```powershell
./build/debug/virtualSandbox.exe --run experiments/gpu_sim/experiment.toml --headless --frames 20 --out build/m3_sim.png --report build/m3_sim.json --quiet
./build/debug/virtualSandbox.exe --run experiments/gltf_viewer/experiment.toml --headless --frames 3 --out build/m3_gltf.png --report build/m3_gltf.json --quiet
```

Expect exit code 0, a valid PNG, `shader_errors: []`, and `validation_errors: []`. A load diagnostic reports `file`, `line`, and `message`. Line 0 indicates the diagnostic has no associated source line.

## Local MCP

Start `./build/debug/virtualSandbox.exe --mcp --headless` from the repository root. Omit `--headless` for windowed control. The transport uses UTF-8 JSON-RPC 2.0 with one line per message. Send `initialize` with `protocolVersion: "2024-11-05"`, then send `notifications/initialized`. Close stdin to exit.

After `tools/list`, call `tools/call` with `params: {"name":"…","arguments":{…}}`. Decode the compact JSON in `result.content[0].text`. `result.isError` indicates a tool execution error. `load_experiment` resolves relative paths against the active project root or the working directory if no project is active.

| Tool | Arguments and result |
|---|---|
| `load_experiment` | `{"path":"experiments/gltf_viewer/experiment.toml"}` → name, passes, and errors. Accepts `.vsb.toml` scenes. Headless mode renders one frame on load. |
| `reload_experiment` | `{"reload_assets":false}` → recompiles and preserves compatible values. Set it to `true` to reload all assets. A failure leaves the last valid experiment active. |
| `get_state` | `{}` → experiment, resolution, frame counter, camera, parameters, asset metadata, `scene` with `{"include_scene":true}`, and `project` (`{"name":"…","root":"…"}` or `null`). |
| `set_params` | `{"pass":"draw_mesh","values":{"roughness":0.75}}` → `applied` and `invalid`. Valid entries are applied even if other entries fail. |
| `set_camera` | `{"pos":[0,2,5],"target":[0,0,0],"fov":55,"mode":"orbit"}` → updated camera. All fields are optional. |
| `step_and_capture` | `{"frames":3,"out":"build/m4_mcp.png","reset_sim":false}` → frame counter, PNG, GPU timings, and diagnostics. `frames` defaults to 1 and `out` is optional. |
| `get_gpu_timings` | `{}` → `last` and `avg_30` with total and per-pass timings in ms, plus `samples` in the measurement window. |
| `scene_command` | `{"ops":[{"op":"create","parent":"object","mesh":"cube"}]}` → `created`, `dirty`, `undo_depth`, and `redo_depth`. |

`get_state.scene` includes `path`, `dirty`, history depth, and `entities`. Each entity contains `id`, `name`, `parent`, `pos`, `rot`, `scale`, `world_pos`, and `mesh`.

`scene_command.ops` applies a batch atomically and records one history entry. `create` accepts the TOML entity fields and generates an ID if omitted. `delete` removes the subtree. `reparent` accepts `parent: ""` to make an entity a root and `keep_world: true` when the world matrix can be expressed as local TRS. `set_transform` edits `pos`, `rot`, or `scale`, and `set_metadata` edits `name`. `set_mesh` accepts `mesh`, `color`, and `visible`. `mesh: null` removes the component. `set_light` accepts `light` as an object with partial fields or `null` to remove the component. Send `undo`, `redo`, or `save` as the only operation in a batch. `save` accepts an optional `path` relative to the project or working directory.

Headless mode advances only when loading or calling `step_and_capture`. `reset_sim: true` resets the simulation before stepping the requested frames. In windowed mode, interactive frames advance the counter while the simulation is playing. While paused, **Step +1** advances one frame. ECS scenes also redraw when entities are edited or the camera moves. Captures read `DrawImage` without the ImGui overlay.

GPU timings measure pass execution. Skipped `once` passes contribute zero in those frames to the moving average. If the queue lacks timestamp support, timings are zero. The CLI report preserves the average per execution of each pass.

`get_state.textures` returns `name`, `size`, `format`, and `mipmaps` (the actual number of levels). `get_state.buffers` returns `name`, `count`, `stride`, and `source` for file-backed SSBOs. Asset errors appear under `shader_errors` with the manifest line.

### Persistent window

```powershell
./build/debug/virtualSandbox.exe --listen 127.0.0.1:7777
```

Connect the stdio client with `--mcp-attach 127.0.0.1:7777`. Both options use this address by default and accept `localhost` as an alias. Add `--headless` to the listener to serve without a window. Each client can use the same eight tools. The scene, parameters, and camera are shared across sessions.

Closing a bridge's stdin leaves the listener active. Close the window or press Ctrl+C or Ctrl+Break to stop it. If the bridge starts with `--fallback-headless` and the port is closed, it opens a headless stdio session and writes a notice to stderr.

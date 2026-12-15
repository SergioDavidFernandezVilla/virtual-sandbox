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

Drag inside the viewport to orbit, use the middle button or Shift+left to pan and scroll to zoom. Use Reset to restore the camera. Inspector fields support numeric edits and horizontal scrubbing.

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

In **Outliner**, filter by name or ID. Matching rows retain their ancestors. Choose Edit and select a new parent or Root. The editor preserves the world transform and rejects cycles or local shear. Ctrl+D duplicates the selected subtree, remaps internal IDs and keeps the original parent. Delete removes the subtree. Each operation or completed transform gesture creates one undo entry. Ctrl+Z undoes, Ctrl+Y or Ctrl+Shift+Z redoes, and Ctrl+S saves in Edit. Existing files can omit `parent`.

The Overlays switch controls viewport guides in Edit. The 3D picker tests triangles after mesh bounds. The 2D picker checks the top visible sprite using layer, Z and traversal order. Empty space clears selection. See [viewport controls](#backend-capabilities).

The editor starts in **Edit**. **Play** starts a temporary copy at frame zero. **Pause** permits camera navigation and **Step +1** advances one frame at 1/60 s. **Resume** continues playback. **Stop** restores the original selection, scene, cameras, parameters, undo/redo and saved revision and resets simulation resources. Session controls and viewport navigation add no TOML fields. During Play and Pause, saving and reloading are disabled. MCP reads observe the temporary state. Experiment loads and reloads, camera or parameter changes, all scene commands, render jobs and synchronous captures return `play_active`. Finish or cancel queued jobs before entering Play.

An ECS graphics pass uses `source = "scene"` or omits `mesh`. It draws all visible meshes and exposes the object index in `Globals.object_index` at byte offset 20. `SceneObjects` is an automatic `std430` SSBO with 160-byte elements (`mat4 model`, `mat4 inv_model`, `vec4 base_color`, `uvec4 meta`). `meta.x` is the entity index and `meta.y` is the active light count. `SceneLights` is an automatic `std140` UBO with eight 48-byte elements (`vec4 position_type`, `vec4 color_intensity`, `vec4 range`). `position_type.w` is 0 for a directional light and 1 for a point light. `color_intensity.w` stores intensity and `range.x` stores range.

Use **+ Add Component** in Inspector to add a missing Mesh, Light or Sprite2D. A mesh requires a valid alias or file reference. Remove actions apply only to optional components. Undo restores all previous values. Component edits are disabled during playback. The 2D camera remains a scene setting.

## Render graph resources

```toml
[resources]
trail = { format = "rgba16f", scale = 1.0, ping_pong = true }
hdr_out = { format = "rgba16f" }

[buffers]
particles = { count = 65536, stride = 32, init = "zero" }

[meshes]
cube = { path = "cube.gltf" }
```

- Images support `rgba8`, `rgba16f` and `r32f`. Match the storage image qualifier to its declared format. `scale` defaults to 1. Scaled dimensions are rounded to the nearest integer, with a minimum of one pixel. `final` is a reserved scene-sized `rgba8` image. At least one pass must write it.
- Ordinary targets are transient. The graph validates their contents against the producers in the frame. SSBOs, ping-pong images, and outputs from `once` passes retain contents for later frames. File textures are imported in shader-read-only layout with valid contents. The executor carries layout and access history for each physical image across frames, including both sides of ping-pong.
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

### Neural SDF training and VSBN v2

Run `virtualSandbox --run experiments/neural_sdf_train/experiment.toml --headless --frames 1024 --save-model trained.vsbnn --out trained.png --telemetry-dir telemetry` with the Vulkan SDK's `slangc`. In the editor, select Play to train, Pause to inspect a stable field, Step +1 to update once and Stop to return to the initial weights. Set parameters in Edit through the Inspector or MCP `set_params`. The defaults are `objective.lambda_eikonal = 0.1` (0–1), `objective.eikonal_eps = 0.0078125` (spatial step h, clamped to 1/1024…1/32), `optimizer.learning_rate = 0.01` (0–0.1) and `render.spacing = 0.105` (minimum 0.02). Set `render.view_mode` to 0 for isolines or 1 for the spatial error map. The map uses pixel differences scaled to world units, centered inside the image and one-sided at edges. Dark blue indicates zero error, turquoise 0.05 and orange at least 0.15. Blank margins are outside the domain. Choose `View: field` for signed R32F mapped to gray with zero at 0.5, or `final` for isolines. The outer margins continue the boundary value radially beyond the training square.

Use `init_file = "initial.vsbnn", stride = 4` for little-endian VSBN files. All offsets count bytes. The loader validates the version and bounds before decoding. Version 2 has a fixed 128-byte header. All scalar fields are u32 unless indicated.

| Byte offsets | VSBN v2 field |
|---|---|
| 0, 4, 8 | ASCII `VSBN`, version 2, header length 128 |
| 12, 16, 20 | `spatial_dim` 2 or 3, `fourier_bands` 0–8, `activation_id` 0–3 shared by hidden layers |
| 24, 28 | `weight_dtype` 1 for IEEE FP32 or 2 for IEEE FP16, `layer_count` L from 1 to 8 |
| 32–67 | Nine widths, starting with spatial_dim × (1 + 2 × bands), followed by L output widths. Unused entries are zero. The last layer is linear. A single layer requires activation 0. |
| 68–79, 80–91 | AABB minimum and maximum, each three finite FP32 coordinates with min < max on active axes. In 2D both Z coordinates are positive zero. |
| 92, 96 | Exact payload size in bytes, CRC-32/ISO-HDLC of the complete file with bytes 96–99 zeroed. Reflected polynomial 0xedb88320, initial and final XOR 0xffffffff. |
| 100–127 | Reserved zero bytes |
| 128 onward | Contiguous dense layers. Each has one row per output followed by a single bias vector. Pad each row and vector separately with zeros to a multiple of 16 bytes. |

For a layer a→b with element size s, consume b × align16(a × s) + align16(b × s) bytes. Conversion to FP16 rounds ties to even and rejects overflow. Training accepts only the XY profile below with domain [−1,1]². The format can store 3D metadata. GPU staging expands FP16 and generates the same FP32 descriptors as v1. The serialized CRC never enters the mutable weight buffer.

`--save-model <file.vsbnn>` exports the final weights in FP32 by default or FP16 with `--model-dtype fp16` of a headless `--run` batch to a separate path. The export omits Adam state and step. Load it through `weights.init_file` to start from those predictions with zero moments. Headless MCP reads the current weights through evaluation without exporting them.

#### VSBN v1 compatibility

The v1 file remains readable and is also the canonical GPU layout. Offsets below refer to the FP32 representation.

| Offset | Contents |
|---|---|
| 0 | Four ASCII bytes `VSBN`, then u32 version 1 |
| 8 | u32 header bytes (32 + 16 × layer count), u32 dense layer count (1–8) |
| 16 | u32 raw input width, u32 Fourier bands (0–8) |
| 24 | u32 exact payload bytes, u32 reserved zero |
| 32 | One 16-byte record per layer, four u32 values for input width, output width, activation and payload-relative offset |
| End of header | Contiguous FP32 rows in output order followed by the bias vector for each layer. Pad each row and bias vector with zero bytes to the next multiple of 16. |

Widths must be 1–128 and adjacent layers must agree. Keep raw inputs first, then append sine and cosine per axis for each frequency π·2^k with k starting at zero. The first layer consumes raw width × (1 + 2 × bands). Activation IDs are 0 linear, 1 ReLU, 2 SiLU and 3 sine in radians. Nonfinite values, gaps and trailing bytes are invalid. For generic XY inference call `inferXY` in [neural_mlp.slang](shaders/lib/neural_mlp.slang) from all lanes with a valid output index, uniform model and group size.

The top-level `neural_sdf = true` profile uses the [example buffer sizes and bindings](experiments/neural_sdf_train/experiment.toml), two Fourier bands, a 10→16→16→1 SiLU network with linear output and a full-size R32F field. Mark only training compute passes with `training = true`. They run once per advancing frame, including headless jobs. Evaluation, summary and rendering can refresh in Edit and Paused. Loading via headless MCP evaluates step zero. Data MSE D covers 256 centers of a 16×16 grid in [−1,1]² plus 64 points on the zero contour of the circle centered at (0.13, −0.09) with radius 0.56. The Eikonal penalty E averages (n−1)² over 256 stratified points within [−1+h,1−h]². The first step and evaluation use cell centers. Subsequent training steps jitter each cell using a deterministic integer hash seeded with 6 and indexed by step and axis. For each axis i, gᵢ = (f(x+h eᵢ) − f(x−h eᵢ))/(2h) and n = sqrt(dot(g,g)+1e−8). Total loss is D + lambda_eikonal × E. Evaluation always reports both components, including for a zero coefficient.

#### Neural PBR surfaces

Use the [scene](experiments/neural_pbr_showcase/scene.vsb.toml) and [Forward HDR pipeline](experiments/neural_pbr_showcase/pipeline.toml) together. Render a neural surface on a separate entity from a mesh or Sprite2D.

~~~toml
[[entity]]
id = "ring"
neural_sdf = { model = "torus.vsbnn", visible = true, max_steps = 64, hit_epsilon = 0.003, step_relaxation = 0.75, cast_shadows = true }
material = { base_color = [0.92, 0.32, 0.095, 1.0], metallic = 0.72, roughness = 0.26, ao = 1.0, emissive = [0.0, 0.0, 0.0] }
~~~

Resolve `model` relative to the source scene. The component accepts CRC-checked VSBN v2 3D FP16 or FP32 with the four-band 27→32→32→1 SiLU profile and domain [−1,1]³. Tracing defaults are shown above. Use 1–512 steps, local epsilon in (0,1] and relaxation in (0,1.5], and AO in [0,1]. Material defaults are opaque white, metallic 0, roughness 0.5, AO 1 and zero emission. The shadow budget is min(max_steps, 36). The showcase sets relaxation to 1.3. Above 1, a failed sphere overlap or sign change rejects the trial before hit testing and resumes at 0.75 of the previous radius. An extrapolation outside the box also switches to 0.75. This guard assumes a distance bound, which learned fields can violate. Forward uses half the local angular pixel footprint times ray distance, clamped to 1–1.25 times the local epsilon. Shadows clamp 2.5 divided by map height to that same interval. Hidden surfaces skip rendering and picking.

`get_state(include_scene=true)` includes a flat `neural_sdf` object with these properties and material factors. In a `scene_command` batch, pass this object to `create` or replace it with `set_neural_sdf` and the entity ID. Pass null to the latter to remove the component. Use the complete object to preserve unspecified factors. Existing undo, redo, save and Play restrictions apply.

### 3D training

The [XYZ example](experiments/neural_sdf_3d_train/experiment.toml) adds `[neural_3d]` to `neural_sdf = true`. Use `target = "csg"` for a hollow torus. For a closed triangle mesh replace that table with the following.

```toml
[neural_3d]
target = "gltf"
mesh = "../gltf_viewer/cube.gltf"
```

The domain is [−1,1]³. Analytic distance is max(q−0.29, 0.13−q) where q = hypot(hypot(x,z)−0.53,y). Mesh vertices use the loader's world transform, centering and a uniform scale to a longest side of 1.6. Use a consistently oriented watertight surface with matching seam positions. The sign comes from the magnitude of the sum of oriented solid angles divided by 4π. Values above 0.5 are inside. Open edges, repeated directed edges, degenerate triangles and nonfinite coordinates are rejected. Self-intersections are outside the supported input contract.

Four Fourier bands append sin and cos per axis after XYZ at π, 2π, 4π and 8π. The 27 → 32 → 32 → 1 model uses two SiLU hidden layers and linear output. VSBN v2 stores spatial_dim 3, four active dimensions and five reserved zeros. FP16 affects disk precision only. `--model-dtype fp32|fp16` requires `--save-model`. Load either file via `weights.init_file` with fresh moments and step zero. Use zero learning rate to freeze predictions.

Each update uses 64 surface samples, 128 near-surface samples and 64 volume samples plus 256 independent uniform Eikonal samples. A fixed evaluation batch follows the last update. For the four signed directions (+−−), (−−+), (−+−), (+++), g = Σ k f(x + h k)/(4h). The loss adds the data MSE to λ times the mean squared deviation of sqrt(g·g + 1e−8) from one. The reported mean Eikonal error is the mean absolute deviation. The existing 64-byte layout applies.

| Inspector or MCP parameter | Default | Meaning |
|---|---:|---|
| objective.lambda_eikonal | 0.04 | λ in [0,1] |
| objective.eikonal_eps | 0.0078125 | h in [1/1024,1/32] |
| optimizer.learning_rate | 0.003 | Base rate in [0,0.1], scaled by min(1,8192/t) at update t ≥ 1 |
| objective.steps_per_frame | 1 | Integer clamped to 1…8. Play, Step +1 and headless advance one frame of K updates |
| objective.view_mode | 1 | 0 orbit preview, 1 SDF isolines at spacing 0.1, 2 absolute gradient error |
| field.slice_axis | 1 | 0 X, 1 Y, 2 Z |
| field.slice_pos | 0 | Coordinate in [−1,1] |

Edit parameters before Play. A paused redraw leaves the weights unchanged. The diagnostic R32F field contains shading with −1 for a miss in mode 0, signed distance in mode 1 and gradient error in mode 2. The error map clamps centers to the stencil interior and uses the 2D color scale. The preview uses the existing camera and a bounded 64-iteration ray march in the cube. It writes no scene depth.

#### NeuralReadback

The 64-byte `summary` is a std430 array of 16 words with 16-byte host alignment. All loss and norm fields use FP32 bits. Evaluation follows Adam and the parameter gradient precedes that update. The readback describes the visible step, including step zero.

| Byte offsets | Fields |
|---|---|
| 0, 4, 8 | u32 step, total_loss (also loss), parameter grad_norm |
| 12, 16, 20, 24, 28 | field min, max, u32 nan_count and inf_count, initial total loss |
| 32, 36, 40, 44 | data_loss, eikonal_loss, mean_grad_norm, mean_eikonal_err (mean absolute deviation from 1) |
| 48, 52–63 | u32 has_nan_inf (0/1), three reserved zero words |

The profiler uses a rolling logarithmic plot of up to 2048 total loss samples. The spatial norm and error use fixed evaluation points, independently of the viewport resolution.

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

Pass names are unique. The graph preserves declaration order when dependencies permit it. `once = true` runs the pass when the simulation starts and after a reset or reload. Legacy inputs must be initialized or written by an earlier pass. If a pass lists an SSBO as both input and output, use one read-write binding.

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

A graphics pass binds `outputs` as an ordered list of distinct `rgba8`, `rgba16f` or `r32f` color attachments. For example, `outputs = ["hdr_color", "ldr_color"]` assigns those resources to fragment output locations 0 and 1. A single entry such as `outputs = ["final"]` still binds location 0. Attachments may have different formats but must have equal pixel dimensions. The number of attachments must fit the GPU's `maxColorAttachments` limit.

`clear_color` clears every color attachment to the given value. If omitted, every attachment must have initialized contents for `LOAD`. Subsequent passes may declare any of the color images in `inputs` and read them through matching storage image bindings. `depth` defaults to `true` and enables reverse-Z with a D32 attachment, a clear value of 0, and `GREATER_OR_EQUAL` comparison. `cull` accepts `back` (the default), `front`, and `none`.

The legacy vertex attributes are `vec3` position (location 0, offset 0), `vec3` normal (location 1, offset 16), `float` U (location 2, offset 12), and `float` V (location 3, offset 28). PBR adds texture coordinates at locations 4–8 in base, metallic-roughness, normal, occlusion, and emissive order. It also adds a tangent at location 9 and linear vertex color at location 10. Use `layout(location = N)` in GLSL or `SV_TargetN` in Slang for the corresponding fragment output.

### Forward glTF PBR

Set `pbr_environment = true` at the root of a pipeline used by a `.vsb.toml` scene.
See [pbr_showcase](experiments/pbr_showcase/scene.vsb.toml) for the complete pipeline.
PBR reads the glTF core metallic-roughness material per primitive, including sRGB
base-color and emissive images, linear factors, normals and occlusion, and alpha modes.
The scene `color` continues to tint the material in linear space.

Optional entity material overrides replace individual glTF factors and retain the textures.

```toml
material = { base_color = [0.88, 0.45, 0.24, 1.0], metallic = 1.0, roughness = 0.16, emissive = [0.0, 0.0, 0.0] }
light = { type = "directional", casts_shadow = true, shadow_bias = 0.001, normal_bias = 0.02 }
```

One positive-intensity directional light with `casts_shadow = true` projects
a shadow. The active caster is selected by stable ID among the active lights.
`shadow_bias` is expressed in reverse-Z depth units and `normal_bias` in world units.
Point lights retain the `range` field.

```toml
[environment]
mode = "procedural" # "hdr" requires hdr = "scene-relative.hdr"
intensity = 1.0

[post_processing]
exposure = 1.0
bloom_threshold = 1.0
bloom_knee = 0.5
bloom_intensity = 0.12
```

`pbr_environment` makes `environment_cube`, `environment_diffuse`,
`environment_specular` and `environment_brdf` available as sampled inputs.
A scene graphics pass with depth and `clear_color` can supply `sky_vertex`
and `sky_fragment` for a fullscreen skybox drawn before the mesh primitives.

An image can specify either relative `scale` or a fixed `extent = [width, height]`.
Declare a sampled depth attachment as `{ format = "d32f", extent = [2048, 2048] }`.
A graphics pass binds it with `depth_target` and can use `outputs = []` for
depth-only rendering. Consumers declare the target as an input with
`accesses = { shadow_map = ["sampled_read"] }`. The View selector shows the
distance remap for named orthographic depth, and captures read `final` even
when the viewport shows a different target.

## Pass dependencies and access types

`inputs` and `outputs` define resource bindings and retain their existing order. The engine assigns `storage_read` and `storage_write` to storage descriptors, `sampled_read` to imported textures, `color_write` to color attachments, and `depth_write` to internal depth attachments. Reset, readback, and other engine transfers use `transfer_src` or `transfer_dst` as appropriate. Reflection supplies the shader stages. The graph inserts resource barriers and layout transitions before recording each pass.

Passes can add `depends_on = ["producer"]` and an `accesses` table keyed by resource. An entry lists the uses that agree with that pass's bindings. For example, `accesses = { field = ["sampled_read"], final = ["color_write"] }` uses a generated image as a sampled input to a graphics pass. Bind `field` as a matching `sampler2D` (or a separate image and sampler), with nearest filtering and clamp addressing for generated images. `render_2d` samples all its image inputs by default. When a pass opts into explicit accesses, the graph can place a later, unique producer ahead of a read that has neither initial contents nor an earlier writer. It reports unknown resources, missing or ambiguous writers, incompatible access types, and dependency cycles.

## Instanced 2D passes and scenes

An optional `sprite2d.texture_file` points to a PNG, JPEG or HDR file relative to the scene. It is mutually exclusive with `texture`, which still selects a declared pass input. For example, `sprite2d = { kind = "quad", size = [64, 64], texture_file = "art/Tile 01.png" }` registers an external sampled image for the 2D passes. Save As rebases the path. No changes to an external pipeline are needed.


```toml
[scene]
name = "field"
pipeline = "pipeline.toml"

[scene.camera2d]
pos = [0, 0]
zoom = 1.0

[[entity]]
id = "field"
sprite2d = { kind = "heatmap", texture = "field", size = [256, 144], layer = -1 }

[[entity]]
id = "marker"
pos = [25, 10, 0]
sprite2d = { kind = "ring", size = [32, 32], thickness = 3, color = [1, 1, 1, 0.5], layer = 2 }
```

Use the following pass in the scene's pipeline after a producer of `field` and `final`. The pipeline can also be declared inline in the `.vsb.toml`.

```toml
[[pass]]
name = "draw_2d"
type = "render_2d"
inputs = ["field"]
outputs = ["final"]
```

- A 2D pass draws the visible `sprite2d` components to one color target. Specify `clear_color` to clear it, or omit the field to load contents from its producer. The target cannot also appear in the 2D inputs. A graphics pass can supply the background. The 2D pass uses the engine's vertex and fragment shaders.
- The orthographic camera centers `pos` in the target. World X points right and world Y points up. At zoom 1, one world unit spans one target pixel. Zoom scales both axes evenly. The editor and headless renderer use the same projection and `DrawImage` path at equal target sizes. The editor viewport can resize the target. The camera and sprite positions use world units, and each sprite inherits its entity's XY transform, including its parent.
- Sprite kinds are `quad` (optional `texture`), `heatmap` (required `texture`), `rounded_rect`, `circle`, `line`, and `ring`. Textures name image inputs or file textures. `size` gives the local width and height around the origin. `uv = [u0, v0, u1, v1]` defaults to `[0, 0, 1, 1]`, with V increasing down the image. `radius` sets rounded corners. Circles and rings use half the smaller dimension as the outer radius. `line` runs from the local origin to `end = [x, y]`. `thickness` sets the stroke width of lines and rings. The heatmap takes the red channel from the same frame and maps 0 to blue and 1 to orange.
- `layer` and `z_order` default to 0. Lower values render first. Ties preserve the scene's stable entity traversal order. Consecutive matching texture and material instances share a draw. A texture or material change starts a new draw in place. Instances are packed in bounded storage buffer pages. The previous experiment submission completes before the CPU modifies those buffers or descriptors.
- `color` is linear RGBA and defaults to opaque white. The fragment shader multiplies RGB by the final alpha after combining tint, texture, and analytic SDF edge coverage. For both RGB and alpha, blending uses `ADD`, source factor `ONE`, and destination factor `ONE_MINUS_SRC_ALPHA`. Thus `out.rgb = src.rgb + dst.rgb * (1 - src.a)` and `out.a = src.a + dst.a * (1 - src.a)` for premultiplied color. A 2D clear premultiplies its RGB. A background loaded from an earlier pass should be opaque or already premultiplied. Captures retain the RGBA bytes of `DrawImage`, and the editor composites the premultiplied 2D image over its background.

## Shader conventions

All manifest paths are relative to the manifest. GLSL uses `main` in `.comp`, `.vert`, or `.frag` files compiled with `glslc`. Slang uses `computeMain`, `vertexMain`, or `fragmentMain` with `slangc`. In windowed mode, the runtime watches the TOML, shaders, referenced assets, and transitive shader files reported by the compiler through `#include` and `import`. Editing a shared header recompiles its dependent shader stages together. If compilation fails, the last valid pipeline stays active and the existing dependencies remain watched so fixing the header can trigger recovery. Press F5 to force a full shader rebuild.

**Bindings.** Use individual descriptors in set 0. PBR scene fragments can bind the five glTF material textures at set 1 bindings 0–4 and GltfMaterial at binding 5. Storage images are 2D and require an explicit format. In GLSL, use `readonly` for inputs, `writeonly` for outputs, and `std430` for SSBOs. In Slang, use `RWTexture2D` with `[[vk::image_format("rgba8")]]` or `rgba16f` and access it according to its declared role. The engine binds matching names first, then assigns remaining resources in input and output order by ascending binding number. Guard against out-of-bounds access. Bindings shared by vertex and fragment stages must have compatible types, formats, and layouts.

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

Run without arguments for the RmlUi Project Hub, with `--project <dir>` for a project or with `--run <toml>` for a standalone Workspace. The CLI can create a project without opening the editor. The compatibility alias `--ui=rmlui` has no effect. Any other UI value is rejected before startup. Omit the selector to use the default.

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

Save this TOML as `project.vsb.toml` at the project root. Use a project-relative path for the default experiment. The `blank_compute`, `sdf_lab`, `gpu_sim`, and `scene_3d` templates include a self-contained experiment under `experiments/main/`. Store project assets in `assets/textures/`, `assets/meshes/`, or `assets/models/`.

Recent projects live in the SDL preference directory. Use `--config-dir <dir>` to isolate them. Resizing the viewport rebuilds resources and resets simulation state while preserving the camera and compatible parameters.

### Backend capabilities

| Capability | RmlUi window | `--headless` |
|---|---|---|
| Startup | Project Hub with templates and recent projects, direct `--run` and `--project` | CLI render or MCP session |
| Window and presentation | SDL3, dynamic `vsb_rmlui` module, Vulkan | No SDL video, surface, swapchain or RmlUi module |
| Workspace | Split panels, reloadable RML/RCSS, optional DOM inspection | None |
| Scene editing | Typed creation, rename, duplicate, reparent, components, asset references and undoable gestures | MCP `scene_command` |
| Save a scene | File menu, Ctrl+S, Save As, pending changes dialog or MCP | MCP |
| Viewport | Target selection, 2D/3D picking, camera axes, default Vulkan guides and Local/World gizmos | Final image readback |
| Playback | Play, Pause, Step, Stop | Advance using frames or jobs |
| Assets | Grid/list, filter, thumbnails, open, assign and instantiate | Manifest resources and MCP metadata |
| Diagnostics | Console, shader errors, GPU bars, neural loss chart and MCP status | Reports, MCP and optional telemetry |
| Native MCP and captures | 15 tools, DrawImage | 15 tools, DrawImage and CLI PNG |

RmlUi loads its module only for an interactive window. RmlUi uses declarative path forms. New Scene (Ctrl+N) creates a file before editing. Open (Ctrl+O), Back to Project Hub and Exit offer Save, Discard or Cancel for modified scenes. Save As (Ctrl+Shift+S) accepts a new .vsb.toml destination. F2 renames the selection and Ctrl+D duplicates its subtree. The camera is global. Scene persistence via MCP uses `scene_command` with a single `save` operation in Edit. Play and Paused restrict mutation.

In the RmlUi Workspace, click the final image to pick a visible mesh or the top sprite. Click empty space to clear selection. An orbit or pan consumes the drag. Use **Overlays** (`viewport-overlays`, on by default in Edit) to toggle the XZ grid, selection outline and camera axes in 3D. Sprites use a 2D frame. Click an axis tip to align the view, or **Reset** to restore the camera. Move is the initial tool. Q selects, W moves, E rotates, R scales and X switches Local/World. Choosing a transform tool enables guides. Drag a handle to preview the edit, release to record one undo step or press Esc to cancel. A world edit that would require shear retains the last representable transform. Play and Pause hide guides. The preference returns in Edit. PNG and MCP captures always read the unmodified final image.

### Workspace tools

- **Assets** indexes the active project, or the experiment directory in standalone mode. Enter a filename or extension, open a scene, or select a model or texture and choose **Assign** or **Instantiate**. Assigning a texture uses a quad in a scene with a 2D pass. Opening a scene uses the existing unsaved-changes prompt.
- The viewport **View** selector lists produced images in graph order. Intermediate views use opaque RGB for RGBA8, positive `x/(1+x)` for RGBA16F and grayscale clamped to [0,1] for R32F and reverse-Z depth. Guides and picking belong to `final`. A missing target falls back to `final`. PNG captures always read `final`.
- **Pipeline & Profiler** displays GPU timings and the neural loss chart. The status bar shows memory use. **MCP** displays connection status. Use `get_job` and `cancel_job` for asynchronous renders.

## Headless tests

The window regression suite includes an isolated executable test with `--headless` and its `--ui=rmlui` compatibility variant and no adjacent editor module. At 697 x 456, frame 4, compare decoded RGBA rows for `render_2d_smoke` and `pbr_showcase` against the hashes in [editor_rmlui_panels.py](tests/editor_rmlui_panels.py).

```powershell
./build/debug/virtualSandbox.exe --run experiments/gpu_sim/experiment.toml --headless --frames 20 --out build/m3_sim.png --report build/m3_sim.json --quiet
./build/debug/virtualSandbox.exe --run experiments/gltf_viewer/experiment.toml --headless --frames 3 --out build/m3_gltf.png --report build/m3_gltf.json --quiet
```

Expect exit code 0, a valid PNG, `shader_errors: []`, and `validation_errors: []`. A load diagnostic reports `file`, `line`, and `message`. Line 0 indicates the diagnostic has no associated source line.

`experiments/mrt_smoke/experiment.toml` writes an HDR `rgba16f` image and an `rgba8` image in one graphics pass. A compute pass reads both and combines them into `final`. The CTest render smoke test checks the combined pixel values and validation output.

`experiments/render_2d_smoke/scene.vsb.toml` generates a field in compute and samples it in the 2D pass. The CTest render smoke test checks its alternating field over four consecutive frames, SDF edge coverage, layer overlap, alpha, and both `LOAD` and `CLEAR`. It confirms that the loader inserted `VK_LAYER_KHRONOS_validation`.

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
| `get_neural_metrics` | `{}` → `step`, post-update `loss`, preceding gradient L2 norm `grad_norm`, field `min` and `max`, `nan_count`, `inf_count` and `nan_inf_count`. Adds `total_loss` (same as `loss`), `data_loss`, `eikonal_loss`, `mean_grad_norm`, `mean_eikonal_err`, its alias `mean_eikonal_abs_err` and boolean `has_nan_inf`. Read-only in Edit, Play, Paused and headless. Returns `no_neural_model` outside the profile. |
| `get_gpu_timings` | `{}` → `last` and `avg_30` with total and per-pass timings in ms, plus `samples` in the measurement window. |
| `get_render_graph` | `{}` → active generation, initial frame pass order, resources and barrier counts. Use `verbose: true` for individual barriers. |
| `scene_command` | `{"ops":[{"op":"create","parent":"object","mesh":"cube"}]}` → `created`, `dirty`, `undo_depth`, and `redo_depth`. |
| `start_render_job` | `{"frames":120,"out":"build/job.png","reset_sim":true}` → `job_id`, `state`, `completed_frames`, and `total_frames`. |
| `get_job` | `{"job_id":"1"}` → progress and optional final `result` or `error`. |
| `cancel_job` | `{"job_id":"1"}` → terminal state and final progress. |
| `set_session_context` | `{"session_id":"agent-1","model_id":"model-name","task_id":"test-1"}` → `status`. Omit fields to clear their values for this connection. |
| `get_session_metrics` | `{}` → engine session ID, JSONL path, export status, and aggregate MCP, model, GPU, and host metrics. |

`get_state.scene` includes `path`, `dirty`, history depth, and `entities`. Each entity contains `id`, `name`, `parent`, `pos`, `rot`, `scale`, `world_pos`, and `mesh`. Entities with a 2D component also include `sprite2d`.

`scene_command.ops` applies a batch atomically and records one history entry. `create` accepts the TOML entity fields and generates an ID if omitted. `delete` removes the subtree. `reparent` accepts `parent: ""` to make an entity a root and `keep_world: true` when the world matrix can be expressed as local TRS. `set_transform` edits `pos`, `rot`, or `scale`, and `set_metadata` edits `name`. `set_mesh` accepts `mesh`, `color`, and `visible`. `mesh: null` removes the component. `set_light` accepts `light` as an object with partial fields or `null` to remove the component. Send `undo`, `redo`, or `save` as the only operation in a batch. `save` accepts an optional `path` relative to the project or working directory.

Headless mode advances when loading an experiment or running a render job. `reset_sim: true` resets the simulation before stepping the requested frames. In windowed mode, interactive frames advance the counter while the simulation is playing. While paused, **Step +1** advances one frame. ECS scenes also redraw when entities are edited or the camera moves. Captures read `DrawImage` before either editor is composited.

GPU timings measure pass execution. Skipped `once` passes contribute zero in those frames to the moving average. If the queue lacks timestamp support, timings are zero. The CLI report preserves the average per execution of each pass.

`get_state.textures` returns `name`, `size`, `format`, and `mipmaps` (the actual number of levels). `get_state.buffers` returns `name`, `count`, `stride`, and `source` for file-backed SSBOs. Asset errors appear under `shader_errors` with the manifest line.

### Jobs and cancellation

Jobs advance one experiment frame per engine tick. States are `queued`, `running`, `completed`, `cancelled`, and `failed`. The queue accepts up to 32 pending or running jobs and retains the most recent 128 terminal results. A queued job belongs to the experiment generation present at submission. Reload, replacement, resize, or an interactive edit during execution may fail the job rather than mix frames from different inputs. The editor continues to handle input and present the last rendered image during a batch.

Use `sweep: [{"pass":"sdf_march","values":{"speed":0.5},"frames":12}]` in place of `frames` to apply ordered parameter steps. A sweep accepts up to 128 steps. Parameters are checked before rendering the first step. While a job owns the experiment, competing MCP mutations return `code: "job_busy"` and the owning `job_id`. Read requests, cancellation, and queueing new jobs remain available.

Cancellation takes effect after the current frame finishes and its Vulkan fence signals. Completed simulation frames and applied parameter steps remain in the experiment. A cancelled job produces no new final PNG. A cancellation received after completion returns the existing terminal state. Asynchronous jobs persist across client disconnects while the listener runs. `step_and_capture` uses the same queue and sends the original final response. On stdio, use `start_render_job` if the same connection needs to issue progress or cancellation requests during the batch.

### Compact diagnostics and incremental state

`get_render_graph` describes the initial frame, including resource reset and all declared passes. The counts exclude optional presentation and capture. `offset` pages the ordered pass and resource lists with `limit` (default 8, maximum 32). Resources are arrays of name, kind, lifetime, and optional `"ping_pong"`. Pass entries list the resource and use type for each access, with `use_count` when the preview is shortened. With `verbose: true`, `barrier_details` uses `barrier_offset` and the same limit, and reports source and destination stages/accesses, image layouts, and physical side. Use the applicable `next_passes`, `next_resources`, or `next_barrier_details` cursor to continue. The reply bounds label length and size. A failed reload leaves the active generation and summary available.

Tool arguments accept `verbose: true` for retained diagnostic detail. Compact shader entries contain `file`, `line`, and a short `message`, with `code` and `pass` when known, and `fallback_active` when reporting a failed replacement. The compatibility `validation_errors` list contains a short message or VUID. `validation_diagnostics` provides structured `code` and `message` entries. Compact output shows up to eight entries per category and up to 240 UTF-8 bytes per essential message. Output that omits text or entries marks `truncated` and reports the omitted entry count when applicable. Verbose output uses up to 32 entries of up to 4096 UTF-8 bytes per message. A response above 1 MiB returns a small JSON-RPC error, so the connection can continue.

`get_state` accepts `sections` with `params`, `scene`, `camera`, `assets`, or `project`, plus optional `passes` and `entities` filters. For incremental reads, send `revision: true` for a baseline, then pass its returned `revision` as `since_revision` with the same filters. `diff.params` maps pass and parameter names to changed values. `diff.scene.upsert` contains new or updated entities and `diff.scene.removed` contains deleted IDs. Revisions are connection-local. The server retains up to eight snapshots of up to 512 KiB. For `resync_required`, request a fresh baseline, narrowing the selection if needed. Use `set_params.values` or `scene_command.ops` to send partial changes.

### Local session telemetry

For neural batches, `render_batch.gpu.neural` adds the compact metrics, `loss_initial` for the initial model, `loss_final`, batch `steps` and the advertised `cooperative_matrix` device flag. The cumulative step is `step`. Per-pass timestamps remain in `gpu.passes_ms`. The flat MCP catalog includes all 15 tools.

Set `--telemetry-dir DIR` on the process running the engine. The server writes a separate JSONL file per engine session and flushes one complete object per line. Each object has `schema_version`, `event`, `ts_utc`, and `engine_session_id`. Client events add `client_id` and `request_id`; job events also include `job_id`. `model` holds optional `session_id`, `model_id`, and `task_id` copied from the originating connection. `get_session_metrics` returns `enabled: false` if export was not configured. When configured, it reports `jsonl_path`, `write_error`, and `dropped_events` alongside the aggregate fields.

| Event | Measurements |
|---|---|
| `mcp_call` | Tool name, input/output bytes excluding the line delimiter, estimated input/output tokens using `ceil(bytes / 4)`, duration through reply serialization, status, and compile retries. An accepted job and its terminal batch are distinct events. |
| `model_iteration` | Attempt number and iterations to the first clean render of the current sequence. A compile rejection counts as an attempt. Several patches before a frame count as one render attempt. |
| `render_batch` | Completed and requested frames, terminal state, latest pass timings, and nearest-rank p50/p95 for GPU and host frame time. Statistics retain the first 8192 samples and mark larger sampled batches. `vram` contains device-local heap capacity and, when supported, usage and budget. |
| `shader_compile`, `scene_load`, `resource_load`, `candidate_build` | Elapsed duration and status per phase. Process samples include `rss_bytes`, `cpu_ms`, and `cpu_percent` when the platform provides them. CPU percentage uses 100% per logical core. |

The four aggregate blocks are present for a CLI render as well. A standalone render records zero MCP calls. Missing GPU timestamp or budget data uses `null` for unavailable measurements and a false availability flag for the budget. The writer keeps a bounded event queue and reports dropped events if it cannot keep up.

### Persistent window

The default listener opens the RmlUi Project Hub. Add `--run experiments/pbr_showcase/scene.vsb.toml` for a windowed experiment or `--headless` for a session without the editor.

```powershell
./build/debug/virtualSandbox.exe --listen 127.0.0.1:7777
```

Connect the stdio client with `--mcp-attach 127.0.0.1:7777`. Both options use this address by default and accept `localhost` as an alias. Add `--headless` to the listener to serve without a window. The scene, parameters, camera, and render job queue are shared across connections. Model context and state revisions are local to each connection.

Closing a bridge's stdin leaves the listener active. Close the window or press Ctrl+C or Ctrl+Break to stop it. If the bridge starts with `--fallback-headless` and the port is closed, it opens a headless stdio session and writes a notice to stderr.

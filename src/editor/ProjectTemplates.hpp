#pragma once
#include <array>
#include <string_view>

namespace vsb {
enum class ProjectTemplate { blank_compute, sdf_lab, gpu_sim, scene_3d, ecs_scene };

struct TemplateInfo {
    ProjectTemplate type;
    std::string_view id;
    const char* label;
    const char* description;
};

inline constexpr std::array projectTemplates{
    TemplateInfo{ProjectTemplate::blank_compute, "blank_compute", "Blank Compute", "One compute pass that writes directly to the viewport."},
    TemplateInfo{ProjectTemplate::sdf_lab, "sdf_lab", "SDF Lab", "Ray march with camera controls, HDR color and ACES tonemapping."},
    TemplateInfo{ProjectTemplate::gpu_sim, "gpu_sim", "GPU Simulation", "Particles, a one-time SSBO initializer and ping-pong trails."},
    TemplateInfo{ProjectTemplate::scene_3d, "scene_3d", "3D Scene", "A self-contained glTF mesh rendered with Reverse-Z depth."},
    TemplateInfo{ProjectTemplate::ecs_scene, "ecs_scene", "ECS Scene", "An editable entity hierarchy with meshes and lights."},
};

inline constexpr std::string_view blankShader = R"GLSL(#version 450
layout(local_size_x = 16, local_size_y = 16) in;
layout(rgba8, set = 0, binding = 0) uniform writeonly image2D finalImage;

void main() {
    ivec2 pixel = ivec2(gl_GlobalInvocationID.xy);
    ivec2 size = imageSize(finalImage);
    if (any(greaterThanEqual(pixel, size))) return;
    vec2 uv = (vec2(pixel) + 0.5) / vec2(size);
    imageStore(finalImage, pixel, vec4(0.10 + uv.x * 0.25, 0.16 + uv.y * 0.32, 0.54, 1.0));
}
)GLSL";

inline constexpr std::string_view blankExperiment = R"TOML([scene]
name = "blank_compute"
resolution = [1280, 720]

[[pass]]
name = "draw"
type = "compute"
shader = "main.comp"
outputs = ["final"]
)TOML";
}

#version 450
#include "scene.glsl"
#include "geometry.glsl"
layout(location = 0) in vec3 position;
layout(location = 4) in vec2 baseUv;
layout(location = 10) in vec4 vertexColor;
layout(location = 0) out vec2 uv;
layout(location = 1) flat out uint objectIndex;
layout(location = 2) out vec4 tint;
layout(location = 3) flat out uint mirrored;

void main() {
    uv = baseUv;
    objectIndex = globals.object_index;
    SceneObject object = objects[objectIndex];
    tint = object.tint * vertexColor;
    mirrored = object.meta.z;
    gl_Position = pbr.shadow.z < 0.0 ? vec4(0, 0, -1, 1) :
        pbr.lightSpace * object.model * vec4(position, 1);
}

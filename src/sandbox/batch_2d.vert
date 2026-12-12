#version 450

struct Instance {
    vec4 originSize;
    vec4 axes;
    vec4 color;
    vec4 uv;
    vec4 form;
};
layout(std430, set = 0, binding = 0) readonly buffer Instances {
    Instance entries[];
} instances;
layout(push_constant) uniform View2D {
    vec2 center;
    vec2 pixelToClip;
    float inverseZoom;
} view;

layout(location = 0) out vec2 localPosition;
layout(location = 1) out vec2 uv;
layout(location = 2) flat out vec4 tint;
layout(location = 3) flat out vec4 form;
layout(location = 4) flat out vec2 halfSize;

const vec2 corners[6] = vec2[6](vec2(-1, -1), vec2(1, -1), vec2(1, 1),
                               vec2(-1, -1), vec2(1, 1), vec2(-1, 1));
void main() {
    Instance item = instances.entries[gl_InstanceIndex];
    vec2 corner = corners[gl_VertexIndex];
    halfSize = item.originSize.zw * 0.5;
    form = item.form;
    tint = item.color;
    vec2 axisX = item.axes.xy;
    vec2 axisY = item.axes.zw;
    vec2 aaMargin = vec2(0);
    if (form.x > 0 && form.x < 5) {
        float area = max(abs(determinant(mat2(axisX, axisY))), 0.000001);
        aaMargin = 2.0 * view.inverseZoom * vec2(length(axisY), length(axisX)) / area;
    }
    localPosition = corner * (halfSize + aaMargin);
    vec2 world = item.originSize.xy + localPosition.x * axisX + localPosition.y * axisY;
    gl_Position = vec4((world - view.center) * view.pixelToClip, 0, 1);
    vec2 imageCorner = corner * vec2(0.5, -0.5) + 0.5;
    uv = mix(item.uv.xy, item.uv.zw, imageCorner);
}

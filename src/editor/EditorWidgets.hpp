#pragma once
namespace vsb {
struct SceneEditor;
struct SceneEntity;
namespace widgets {
inline bool resetAxis(float& value, bool scale) {
    const float target = scale ? 1.f : 0.f;
    if (value==target) return false;
    value = target;
    return true;
}
inline const char* numberFormat(float em) {
    return em < 3.5f ? "%.3g" : "%.3f";
}
struct Properties {
    explicit Properties(const char* id);
    ~Properties();
    bool open;
};
void field(const char* label);
void renderSettings(SceneEditor& editor);
void transform(SceneEditor& editor, SceneEntity& entity);
}
}

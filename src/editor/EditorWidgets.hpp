#pragma once
namespace vsb {
struct SceneEditor;
class Experiment;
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
struct Gesture { bool changed = false, finish = false; };
Gesture axes(const char* label, float* vector, float speed, bool scale=false);
bool card(const char* title, bool* keep=nullptr);
void outline();
void experimentControls(SceneEditor&, Experiment&, const char* pass);
void field(const char* label);
void renderSettings(SceneEditor& editor);
void transform(SceneEditor& editor, SceneEntity& entity);
}
}

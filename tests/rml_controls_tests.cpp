#include "editor/RmlControls.hpp"
#include "editor/Thumbnail.hpp"
#include "editor/AssetIndex.hpp"
#include "scene/CommandBus.hpp"
#include "core/LogBuffer.hpp"
#include <stdexcept>
#include <iostream>
using namespace vsb;
using namespace vsb::rml;
namespace {
void check(bool condition) {
    if (!condition)
        throw std::runtime_error("Control invariant failed");
}
void gesture() {
    DragFloat f{0, 0, .1, -2, 2};
    check(!f.move(2, false) && f.move(3, false) && f.value == .5);
    check(f.move(10, true) && std::abs(f.value - .6) < 1e-7);
    check(!f.parse("nan") && !f.parse("inf") && !f.parse("3m") && f.parse("20") && f.value == 2);
    Scene scene;
    SceneEntity e{};
    e.identity = {"stable", "Test"};
    scene.insert(e);
    CommandBus bus(scene);
    auto t = e.transform;
    for (int j = 1; j <= 20; ++j) {
        t.position.x = float(j);
        bus.preview(PreviewSource::inspector, "stable", t);
        check(!bus.can_undo());
    }
    bus.finishPreview(PreviewSource::inspector);
    check(bus.undoDepth() == 1 && bus.undo() && !bus.dirty_since_save() && scene.entity("stable") == e);
    check(bus.redo() && scene.entity("stable").transform == t);
    bus.preview(PreviewSource::inspector, "stable", e.transform);
    bus.cancelPreview();
    check(scene.entity("stable").transform == t && bus.undoDepth() == 1);
    double value = 1;
    for (int i = 2; i < 10; ++i)
        bus.previewSession("gain", [&, start = value] { value = start; }, [&, i] { value = i; });
    bus.finishPreview(PreviewSource::inspector);
    check(bus.undoDepth() == 2 && bus.undo() && value == 1 && bus.redo() && value == 9);
}
void colors() {
    for (auto color : {Values{1, 0, 0, .8}, Values{0, 0, 0, 0}, Values{.45, 2.2, 6, 1}, Values{.2, .7, .4, 1}}) {
        auto normalized = color;
        auto gain = intensity(color);
        for (int i = 0; i < 3; ++i)
            normalized[i] /= gain;
        auto result = rgb(hsv(normalized));
        for (int i = 0; i < 3; ++i)
            check(std::abs(result[i] * gain - color[i]) < 1e-6);
        check(result[3] == color[3]);
    }
    check(hsv({.5, .5, .5, 1}, 90)[0] == 90 && number(.0001) == "0.0001");
}
void assets() {
    check(assetKind("a.vsbnn") == AssetKind::neural && std::string(neuralBadge) == "MLP");
    check(assetKind("a.glb") == AssetKind::model && assetKind("A.SLANG") == AssetKind::shader);
    ThumbnailUse use;
    use.touch(1, 1);
    use.touch(2, 2);
    use.complete(1);
    check(!use.olderThan(nullptr));
    use.complete(2);
    check(use.olderThan(nullptr));
    LogBuffer logs;
    for (int i = 0; i < 260; ++i)
        logs.push(LogLevel::info, "repeated");
    check(logs.snapshot().size() == 256 && logs.snapshot(258).size() == 2 && logs.snapshot(260).empty());
}
} // namespace
int main(int argc, char** argv) {
    try {
        check(argc == 2);
        std::string test = argv[1];
        if (test == "gesture")
            gesture();
        else if (test == "colors")
            colors();
        else
            assets();
    } catch (const std::exception& e) {
        std::cerr << e.what();
        return 1;
    }
}

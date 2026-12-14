#include "editor/EditorLayout.hpp"
#include "scene/CommandBus.hpp"
#include "editor/RmlLayout.hpp"
#include <stdexcept>

namespace {
void require(bool value) {
    if (!value) throw std::runtime_error("Editor layout regression");
}
}

int main() {
    using namespace vsb;
    const auto normal = rml::layout({1280, 720}, 1, {});
    require(1280 - normal.left - normal.right - 2 * normal.gap == 816);
    const auto scaled = rml::layout({2560, 1440}, 2, {});
    require(scaled.left == normal.left * 2 && scaled.bottom == normal.bottom * 2);
    const auto compact = rml::layout({580, 400}, 1, {1000, 1000, 1000});
    require(580 - compact.left - compact.right - 2 * compact.gap >= 220);
    require(compact.bottom <= 400 - 115 - compact.gap - 160);
    CameraConfig config;
    config.target = {1,2,3};
    for (int axis=0;axis<3;++axis) for (float sign : {-1.f,1.f}) {
        const auto next = alignedCamera(config,axis,sign);
        const auto view = Camera(next).view();
        require(std::isfinite(glm::determinant(view)) && next.target==config.target);
        require(std::abs(glm::distance(next.target,next.position)-glm::distance(config.target,config.position))<1e-5f);
        require(std::abs(view[axis].z-sign)<1e-5f && next.fovDegrees==config.fovDegrees);
    }
    Scene scene;
    CommandBus bus(scene);
    int value = 0;
    for (int i=1;i<=5;++i)
        bus.previewSession("Camera",[&,old=value]{ value=old; },[&,i]{ value=i; });
    bus.finishPreview(PreviewSource::inspector);
    require(value==5 && bus.undoDepth()==1 && !bus.dirty_since_save());
    require(bus.undo() && value==0 && bus.redo() && value==5);
    bus.previewSession("Parameter",[&]{ value=5; },[&]{ value=8; });
    bus.cancelPreview();
    require(value==5 && bus.undoDepth()==1);
}

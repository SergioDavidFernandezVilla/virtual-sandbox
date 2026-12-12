#include "editor/EditorLayout.hpp"
#include "scene/CommandBus.hpp"
#include <stdexcept>

namespace {
void require(bool value) {
    if (!value) throw std::runtime_error("Editor layout regression");
}
}

int main() {
    using namespace vsb;
    AssetView assets;
    require(assets.columns(10,1)==1 && assets.columns(408,1)==4 && assets.columns(408,2)==2);
    assets.card = 180;
    require(assets.columns(408,1)==2);
    assets.grid = false;
    require(assets.columns(408,1)==1);
    assets.grid = true;
    require(assets.columns(408,1)==2);
    const auto chain = crumbs("experiments","experiments/My Scene/models");
    require(chain.size()==2 && chain[0]=="experiments/My Scene" && chain.back()=="experiments/My Scene/models");
    require(crumbs("experiments","other").empty() && crumbs("","../outside").empty());
    require(crumbs("","one/two").size()==2 && crumbs("experiments","experiments").empty());

    OverlayOptions overlays;
    require(overlays.showGrid(false) && overlays.showHud(false));
    require(!overlays.showGrid(true) && !overlays.showHud(true));
    overlays.grid = false;
    require(!overlays.showGrid(false) && overlays.showHud(false));
    overlays.hud = false;
    require(!overlays.showHud(false));
    glm::vec4 a{0,0,2,-1}, b{0,0,.2f,1};
    require(clipGrid(a,b) && a.w>0 && std::abs(a.z-a.w)<1e-5f);
    a = b = {0,0,2,1};
    require(!clipGrid(a,b));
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

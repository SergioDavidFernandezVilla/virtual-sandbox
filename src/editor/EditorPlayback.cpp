#include "editor/EditorWorkspace.hpp"
#include "sandbox/SandboxRuntime.hpp"

namespace vsb {
void EditorWorkspace::transport(SandboxRuntime& runtime, Transport command) {
    if (command == Transport::start) {
        if (viewport.jobBusy || runtime.scene() != scene_.document)
            throw std::logic_error("Wait for the editor to finish the current operation");
        runtime.play(scene_.selected, scene_.view2D);
        if (!scene_.document && runtime.experiment().neural())
            neuralEditHistory_ = std::move(scene_.standalone);
    } else if (command == Transport::stop) {
        auto snapshot = runtime.stop();
        if (neuralEditHistory_) {
            scene_.standalone = std::move(neuralEditHistory_);
            scene_.generation = runtime.generation();
        }
        scene_.selected = std::move(snapshot.selection);
        scene_.view2D = snapshot.view2D;
    } else {
        runtime.playback().transport(command);
    }
    viewport.mode = runtime.playback().mode();
    if (command == Transport::start || command == Transport::stop) {
        scene_.temporary = runtime.playback().active();
        scene_.document = runtime.scene();
        scene_.error.clear();
        viewportPanel_.resetSceneInput();
        inspector_ = {};
    }
}
}

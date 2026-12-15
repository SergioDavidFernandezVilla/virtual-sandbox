#include "sandbox/SandboxRuntime.hpp"

namespace vsb {
void SandboxRuntime::play(std::string selection, bool view2D) {
    if (!current_ || playback_.active())
        throw std::logic_error("Play requires an active experiment in Edit");
    auto temporary = PlaySession::copy(scene_.get());
    EditSnapshot snapshot{{}, current_->camera.state(), current_->view2D, std::move(selection), view2D};
    for (const auto& pass : current_->passes)
        for (const auto& member : pass->layout.members)
            snapshot.parameters[pass->name][member.name] = pass->value(member);

    ShaderCompiler compiler(&compiled_, {}, report_.telemetry);
    auto next = std::make_unique<Experiment>(gpu_, *activeManifest_, current_->draw.extent, snapshot.camera,
        textures_, nullptr, false, temporary.get(), compiler, report_.telemetry);
    next->view2D = snapshot.view;
    for (const auto& pass : next->passes)
        for (const auto& member : pass->layout.members)
            if (!pass->set(member, snapshot.parameters.at(pass->name).at(member.name)))
                throw std::runtime_error("Incompatible Play parameter: " + member.name);
    if (temporary)
        temporary->commands.validateSprite([this](const auto& sprite) {
            current_->prepareSprite(gpu_, textures_, *scene_, sprite);
        });
    if (temporary) {
        temporary->commands.validateMesh([this](const auto& name) { current_->sceneGpu()->prepareMesh(name); });
        temporary->commands.validateNeural([this](const auto& name) { current_->sceneGpu()->prepareNeural(name); });
    }
    VK_CHECK(vkDeviceWaitIdle(gpu_.device));
    if (beforeReplace_)
        beforeReplace_();
    playback_.start(scene_, std::move(temporary), std::move(snapshot));
    editExperiment_ = std::move(current_);
    current_ = std::move(next);
    ++generation_;
}

EditSnapshot SandboxRuntime::stop() {
    if (!playback_.active())
        throw std::logic_error("No active Play session");
    VK_CHECK(vkDeviceWaitIdle(gpu_.device));
    if (beforeReplace_)
        beforeReplace_();
    current_.reset(); // Destroy temporary GPU bindings before their scene.
    auto snapshot = playback_.stop(scene_);
    current_ = std::move(editExperiment_);
    // The original mapped uniform bytes and both cameras stayed exclusively in Edit.
    current_->resetSimulation();
    ++generation_;
    return snapshot;
}
}

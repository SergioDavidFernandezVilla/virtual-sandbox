#include "editor/RmlEditor.hpp"
#include <fstream>
#include <SDL3/SDL.h>
#include "core/PathText.hpp"
#include "sandbox/SandboxRuntime.hpp"
#include <nlohmann/json.hpp>

namespace vsb {
// Opt-in local test input. The driver publishes one immutable batch at a time
// and waits for its sequence number in the post-layout inspection snapshot.
void RmlEditor::inspectInput() {
    auto path = inputFile_;
    path += "." + std::to_string(acknowledged_ + 1);
    std::ifstream stream(path, std::ios::binary);
    if (!stream)
        return;
    const auto batch = nlohmann::json::parse(stream);
    const auto sequence = batch.at("sequence").get<uint64_t>();
    if (sequence != acknowledged_ + 1)
        return;
    for (const auto &item : batch.at("events")) {
        SDL_Event event{};
        const auto kind = item.at("type").get<std::string>();
        const auto x = item.value("x", 0.f), y = item.value("y", 0.f);
        const unsigned mods = item.value("ctrl", false) ? SDL_KMOD_CTRL : 0;
        if (kind == "key") {
            event.type = SDL_EVENT_KEY_DOWN;
            event.key.key = SDL_GetKeyFromName(item.at("name").get_ref<const std::string &>().c_str());
            document_->process(event, mods);
            event.type = SDL_EVENT_KEY_UP;
        } else if (kind == "text") {
            event.type = SDL_EVENT_TEXT_INPUT;
            event.text.text = item.at("text").get_ref<const std::string &>().c_str();
        } else if (kind == "move") {
            event.type = SDL_EVENT_MOUSE_MOTION;
            event.motion.x = x;
            event.motion.y = y;
        } else if (kind == "wheel") {
            event.type = SDL_EVENT_MOUSE_WHEEL;
            event.wheel.mouse_x = x;
            event.wheel.mouse_y = y;
            event.wheel.y = item.value("delta", 1.f);
        } else if (kind == "down" || kind == "up") {
            event.type = kind == "down" ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
            event.button.x = x;
            event.button.y = y;
            event.button.button = item.value("middle", false) ? SDL_BUTTON_MIDDLE : SDL_BUTTON_LEFT;
        } else {
            throw std::runtime_error("Unknown inspection input");
        }
        document_->process(event, mods);
    }
    acknowledged_ = sequence;
}

void RmlEditor::publishInspection() {
    if (inspection_.empty() || Clock::now() < nextInspection_)
        return;
    nextInspection_ = Clock::now() + std::chrono::milliseconds(33);
    nlohmann::json elements = nlohmann::json::object();
    auto add = [&](const char *id) {
        const auto item = document_->inspect(id);
        const auto &r = item.bounds;
        elements[id] = {{"text", item.text},
                        {"classes", item.classes},
                        {"visible", item.visible},
                        {"disabled", item.disabled},
                        {"rect", {r.x, r.y, r.width, r.height}}};
    };
    for (auto id : rml::inspectedIds)
        add(id);
    for (auto id : rml::tools)
        add(id);
    for (auto &id : document_->ids())
        add(id.c_str());
    auto &bus = scene_.history();
    auto vector = [](glm::vec3 v) { return nlohmann::json::array({v.x, v.y, v.z}); };
    nlohmann::json viewport{{"overlays", visibleGuides()},
                            {"tool", int(gizmo_.tool)},
                            {"local", gizmo_.local},
                            {"hover", hover_},
                            {"active", interaction_.handle}};
    if (runtime_.active()) {
        const auto &experiment = runtime_.experiment();
        viewport["camera"] = vector(experiment.camera.state().position);
        viewport["extent"] = {experiment.draw.extent.width, experiment.draw.extent.height};
    }
    if (auto *doc = runtime_.scene(); doc && doc->scene.contains(scene_.selected)) {
        const auto t = doc->scene.entity(scene_.selected).transform;
        viewport["transform"] = {vector(t.position), vector(t.rotation_deg), vector(t.scale)};
        if (visibleGuides() && gizmo_.radius > 0) {
            const glm::vec3 origin(gizmo_.world[3]);
            for (int i = -1; i < 3; ++i) {
                const auto p = gizmo_.project(i < 0 ? origin : origin + gizmo_.basis[i] * gizmo_.radius) * scale_;
                viewport["points"].push_back({p.x, p.y});
            }
        }
    }
    auto temp = inspection_;
    temp += ".tmp";
    {
        std::ofstream output(temp, std::ios::binary);
        output << nlohmann::json{{"ack", acknowledged_},
                                 {"targets", viewport_.target.choices},
                                 {"revision", document_->revision()},
                                 {"target", viewport_.target.name},
                                 {"viewport", viewport},
                                 {"undo", bus.undoDepth()},
                                 {"redo", bus.redoDepth()},
                                 {"dirty", runtime_.playback().active() ? editDirty_ : bus.dirty_since_save()},
                                 {"hub", !runtime_.active()},
                                 {"path", pathText(runtime_.path())},
                                 {"selected", scene_.selected},
                                 {"vram", viewport_.status.memory.used},
                                 {"resources", render_.counts()},
                                 {"elements", std::move(elements)}}
                      .dump();
        output.close();
        if (!output)
            return;
    }
    std::error_code error;
    std::filesystem::rename(temp, inspection_, error);
}
} // namespace vsb

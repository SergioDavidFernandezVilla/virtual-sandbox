#include "editor/RmlEditor.hpp"
#include <fstream>
#include <nlohmann/json.hpp>

namespace vsb {
void RmlEditor::publishInspection() {
    if (inspection_.empty() || Clock::now() < nextInspection_)
        return;
    nextInspection_ = Clock::now() + std::chrono::milliseconds(33);
    nlohmann::json elements = nlohmann::json::object();
    auto add = [&](const char* id) {
        const auto item = document_->inspect(id);
        const auto& r = item.bounds;
        elements[id] = {{"text", item.text},
                        {"classes", item.classes},
                        {"visible", item.visible},
                        {"disabled", item.disabled},
                        {"rect", {r.x, r.y, r.width, r.height}}};
    };
    for (auto id : rml::inspectedIds)
        add(id);
    for (auto& id : document_->ids())
        add(id.c_str());
    auto& bus = scene_.history();
    auto temp = inspection_;
    temp += ".tmp";
    {
        std::ofstream output(temp, std::ios::binary);
        output << nlohmann::json{{"revision", document_->revision()},
                                 {"target", viewport_.target.name},
                                 {"undo", bus.undoDepth()},
                                 {"redo", bus.redoDepth()},
                                 {"dirty", bus.dirty_since_save()},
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

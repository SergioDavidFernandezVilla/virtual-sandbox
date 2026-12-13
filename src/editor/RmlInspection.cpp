#include "editor/RmlEditor.hpp"
#include <fstream>
#include <nlohmann/json.hpp>

namespace vsb {
void RmlEditor::publishInspection() {
    if (inspection_.empty() || Clock::now() < nextInspection_)
        return;
    nextInspection_ = Clock::now() + std::chrono::milliseconds(33);
    nlohmann::json elements = nlohmann::json::object();
    for (const auto id : rml::inspectedIds) {
        const auto item = document_->inspect(id);
        const auto& r = item.bounds;
        elements[id] = {{"text", item.text}, {"classes", item.classes}, {"visible", item.visible},
                        {"disabled", item.disabled}, {"rect", {r.x, r.y, r.width, r.height}}};
    }
    auto temp = inspection_;
    temp += ".tmp";
    {
        std::ofstream output(temp, std::ios::binary);
        output << nlohmann::json{{"revision", document_->revision()}, {"target", viewport_.target.name},
                                  {"elements", std::move(elements)}}.dump();
        output.close();
        if (!output)
            return;
    }
    std::error_code error;
    std::filesystem::rename(temp, inspection_, error);
}
}

#include "editor/RmlDocument.hpp"
namespace vsb::rml {
void ShellDocument::inspector() {
    std::string group, html;
    controls_.clear();
    groups_.clear();
    for (auto f : data_.fields) {
        const auto binding = f.id;
        f.id = safe(f.id);
        if (f.group != group) {
            group = f.group;
            auto id = "section-" + safe(group);
            groups_[id] = group;
            ids_.push_back(id);
            html += "<button class='section' id='" + id + "'>" + (folded_.contains(group) ? "+  " : "-  ") + group +
                    "</button>";
            if (group == "Camera" && !folded_.contains(group)) {
                html += "<button class='reset' id='reset-camera'>Reset Camera</button>";
                ids_.push_back("reset-camera");
            }
        }
        if (folded_.contains(group))
            continue;
        auto row = [&](std::string label) {
            html += "<div class='row'><div class='label'>" + escape(label) + "</div><div class='axes'>";
        };
        row(f.label);
        auto shown = f.value;
        double gain = 1;
        if (f.color) {
            ids_.push_back(f.id);
            html += "<button class='swatch' id='" + f.id + "'></button><button id='mode-" + f.id + "'>" +
                    (hsv_.contains(f.id) ? "HSV" : "RGB") + "</button></div></div>";
            ids_.push_back("mode-" + f.id);
            if (!expanded_.contains(f.id))
                continue;
            if (f.hdr) {
                gain = gains_.try_emplace(f.id, intensity(shown)).first->second;
                if (intensity(shown) > gain + .00001)
                    gain = gains_[f.id] = intensity(shown);
                for (int j = 0; j < 3; ++j)
                    shown[j] /= gain;
            }
            if (hsv_.contains(f.id))
                shown = hsv(shown, hues_[f.id]);
            html += "<div class='row'><div class='axes'>";
        }
        for (int j = 0; j < f.count + int(f.hdr); ++j) {
            bool hdr = j == f.count;
            if (hdr) {
                html += "</div></div>";
                row("HDR");
            }
            std::string axis =
                hdr ? "hdr" : std::string(1, (f.color ? (hsv_.contains(f.id) ? "hsva" : "rgba") : "xyzw")[j]);
            auto id = f.id + (f.count == 1 ? "" : "-" + axis);
            auto spec = f;
            spec.id = binding;
            if (hdr) {
                spec.low = 1;
                spec.high = 10000;
                spec.step = .05;
            }
            if (axis == "h") {
                spec.high = 360;
                spec.step = 1;
            }
            controls_[id] = {spec, j, shown, gain};
            ids_.push_back(id);
            html += "<button class='" + (f.count == 1 || hdr ? std::string("scalar") : std::string(1, "xyzw"[j])) +
                    "' id='" + id + "'></button>";
        }
        html += "</div></div>";
    }
    markup("inspector-fields", schema_, html);
    if (auto reset = element("reset-camera"))
        enabled(*reset, !data_.locked);
    for (auto& f : data_.fields)
        if (f.color)
            if (auto node = get(f.id)) {
                auto color = f.value;
                auto channel = [&](int j) { return int(255 * std::clamp(color[j] / intensity(color), 0., 1.)); };
                auto style = std::format("rgb({},{},{})", channel(0), channel(1), channel(2));
                if (node->GetAttribute<std::string>("sample", "") != style) {
                    node->SetAttribute("sample", style);
                    node->SetProperty("background-color", style);
                }
                enabled(*node, !data_.locked);
                enabled(*get("mode-" + f.id), !data_.locked);
            }
    for (auto& [id, c] : controls_) {
        auto* node = get(id);
        enabled(*node, !data_.locked);
        bool editing = active_ == id && typing_;
        node->SetClass("editing", editing);
        auto label =
            c.field.count > 1 && c.axis < c.field.count ? std::string(1, char(std::toupper(id.back()))) + " " : "";
        text(*node, editing ? input_ : label + number(c.axis == c.field.count ? c.gain : c.displayed[c.axis]));
    }
}

} // namespace vsb::rml

#include "editor/RmlDocument.hpp"
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
namespace vsb::rml {
static std::string filter(Rml::Element* node) {
    return static_cast<Rml::ElementFormControlInput*>(node)->GetValue();
}
std::string safe(std::string_view name) {
    std::string id;
    for (size_t i = 0; i < name.size(); ++i) {
        const auto c = static_cast<unsigned char>(name[i]);
        const bool escapesHex = c == '_' && i + 2 < name.size() &&
                                std::isxdigit(static_cast<unsigned char>(name[i + 1])) &&
                                std::isxdigit(static_cast<unsigned char>(name[i + 2]));
        if (std::isalnum(c) || c == '-' || (c == '_' && !escapesHex))
            id += char(c);
        else
            id += std::format("_{:02x}", c);
    }
    return id;
}
std::string escape(const std::string& s) {
    return Rml::StringUtilities::EncodeRml(s);
}
void ShellDocument::markup(const char* name, std::string& previous, const std::string& html) {
    if (previous != html) {
        element(name)->SetInnerRML(html);
        previous = html;
    }
}

void ShellDocument::refresh(const Model& model) {
    if (!model.panels) {
        text(*element("status-message"), model.name);
        return;
    }
    auto& p = *model.panels;
    if (p.hub) {
        data_ = p;
        ids_.clear();
        return;
    }
    if (data_.generation != p.generation || data_.selection != p.selection || p.locked != data_.locked) {
        cancel();
        gains_.clear();
        hues_.clear();
        if (data_.generation != p.generation) {
            samples_.clear();
            dirtyChart_ = true;
        }
    }
    auto treeFilter = filter(element("outliner-search"));
    auto assetFilter = filter(element("assets-search"));
    bool rebuildLists = listsDirty_ || data_.tree != p.tree || data_.selection != p.selection ||
                        data_.locked != p.locked || data_.scene != p.scene || data_.listing != p.listing ||
                        data_.asset != p.asset || data_.crumbs != p.crumbs || treeFilter != treeFilter_ ||
                        assetFilter != assetFilter_;
    data_ = p;
    ids_.clear();
    auto* view = element("view-target");
    element("view-wrap")->SetClass("hot", view->IsPseudoClassSet("hover") || view->IsPseudoClassSet("focus"));
    text(*element("status-message"), model.notice.empty() ? model.name : model.notice);
    text(*element("status-resolution"), p.status[0]);
    text(*element("status-memory"), p.status[3]);
    text(*element("status-mcp"), p.status[4]);
    // Keep the status meters readable without invalidating text layout on every frame.
    // Timing samples and the profiler continue to advance at the render rate.
    if (listsDirty_ || host_.elapsed() >= nextMeterUpdate_) {
        text(*element("status-fps"), p.status[1]);
        text(*element("status-gpu"), p.status[2]);
        nextMeterUpdate_ = host_.elapsed() + .25;
    }
    for (auto name : {"assets", "console", "shader-errors", "profiler", "mcp"}) {
        get(std::string("tab-") + name)->SetClass("selected", tab_ == name);
        element(name)->SetClass("hidden", tab_ != name);
    }
    if (rebuildLists) {
        listsDirty_ = false;
        treeFilter_ = std::move(treeFilter);
        assetFilter_ = std::move(assetFilter);
        links_.clear();
        previews_.clear();
        lists();
        listIds_ = ids_;
    } else
        ids_ = listIds_;
    inspector();
    telemetry();
}

void ShellDocument::lists() {
    auto& p = data_;
    enabled(*element("tree-create"), p.scene && !p.locked);
    enabled(*element("tree-delete"), !p.selection.empty() && !p.locked);
    const auto& query = treeFilter_;
    std::set<std::string> visible, parents, hidden;
    std::map<std::string, int> depth;
    for (auto it = p.tree.rbegin(); it != p.tree.rend(); ++it) {
        if (!it->parent.empty())
            parents.insert(it->parent);
        if (matches(it->title, query) || visible.contains(it->id)) {
            visible.insert(it->id);
            visible.insert(it->parent);
        }
    }
    std::string tree;
    for (auto& row : p.tree) {
        if (hidden.contains(row.parent)) {
            hidden.insert(row.id);
            continue;
        }
        if (!visible.contains(row.id))
            continue;
        auto id = safe(row.id);
        int level = depth[row.id] = row.parent.empty() ? 0 : depth[row.parent] + 1;
        tree += std::format("<div class='tree{}' style='padding-left: {}dp;'>",
                            p.selection == row.id ? " selected" : "", level * 15 + (parents.contains(row.id) ? 0 : 22));
        if (parents.contains(row.id)) {
            bool closed = collapsed_.contains(row.id) && query.empty();
            if (closed)
                hidden.insert(row.id);
            tree += "<button id='fold-" + id + "'>" + (closed ? "+" : "-") + "</button>";
            links_["fold-" + id] = {Op::select, row.id};
        }
        tree += std::string(p.selection == row.id ? "<button class='grow selected'" : "<button class='grow'") + " id='entity-" + id + "'>" + escape(row.title) + "</button>";
        links_["entity-" + id] = {Op::select, row.id};
        if (row.visibility >= 0) {
            tree += "<button class='eye' id='visible-" + id + "'>" + (row.visibility ? "On" : "Off") + "</button>";
            links_["visible-" + id] = {Op::visible, row.id};
        }
        tree += "</div>";
    }
    markup("outliner-rows", treeMarkup_, tree);
    for (auto& [id, action] : links_) {
        ids_.push_back(id);
        enabled(*get(id), !p.locked || id.starts_with("fold-"));
    }
    element("assets-grid")->SetClass("selected", !list_);
    element("assets-list")->SetClass("selected", list_);
    std::string path;
    for (auto& a : p.crumbs) {
        auto id = "crumb-" + safe(a.id);
        links_[id] = {Op::asset, a.id};
        ids_.push_back(id);
        path += "<button id='" + id + "'>/ " + escape(a.title) + "</button>";
    }
    markup("asset-path", pathMarkup_, path);
    std::string html;

    for (auto& a : p.files) {
        if (!matches(a.title, assetFilter_))
            continue;
        auto id = "asset-" + safe(a.id);
        if (a.preview)
            previews_.push_back(id);
        links_[id] = {p.asset == a.id ? Op::open : Op::asset, a.id};
        ids_.push_back(id);
        html += "<button class='tile" + std::string(list_ ? " list" : "") + (p.asset == a.id ? " selected" : "") +
                "' id='" + id + "'><div>" + escape(a.badge) + "</div>" + escape(a.title) + "</button>";
    }
    markup("asset-rows", assetsMarkup_, html);
}

void ShellDocument::telemetry() {
    auto& p = data_;
    text(*element("mcp"), p.mcp);
    text(*element("shader-errors"), p.diagnostics);
    for (auto& entry : p.logs) {
        if (logs_.empty() || entry.serial > logs_.back().serial)
            logs_.push_back(std::move(entry));
    }
    while (logs_.size() > 256 || (!logs_.empty() && logs_.front().serial <= clear_))
        logs_.pop_front();
    auto* list = element("console-rows");
    auto query = filter(element("console-search"));
    for (int i = 0; i < 3; ++i)
        get("log-" + std::to_string(i))->SetClass("selected", levels_[i]);
    while (!logIds_.empty() &&
           (logIds_.front() <= clear_ || logs_.empty() || logIds_.front() < logs_.front().serial)) {
        list->RemoveChild(list->GetFirstChild());
        logIds_.pop_front();
    }
    bool refilter = logFilter_ != query || previousLevels_ != levels_;
    logFilter_ = query;
    previousLevels_ = levels_;
    int index = 0;
    for (auto& log : logs_)
        if (log.serial > clear_) {
            const bool fresh = logIds_.empty() || log.serial > logIds_.back();
            if (fresh) {
                auto item = document_->CreateElement("p");
                item->SetClassNames(log.level == 2 ? "error" : log.level == 1 ? "warn" : "info");
                text(*item, log.text);
                list->AppendChild(std::move(item));
                logIds_.push_back(log.serial);
            }
            if (fresh || refilter)
                list->GetChild(index)->SetClass("hidden", !levels_[log.level] || !matches(log.text, query));
            ++index;
        }
    text(*element("profiler-metrics"), p.status[3] + "    " + p.metrics);
    std::string html;
    for (size_t i = 0; i < p.passes.size(); ++i) {
        auto id = std::to_string(i);
        html += "<div class='timing'>" + escape(p.passes[i].first) + "<span id='bar-" + id + "'></span><p id='time-" +
                id + "'></p></div>";
    }
    markup("gpu-bars", bars_, html);
    for (size_t i = 0; i < p.passes.size(); ++i) {
        auto id = std::to_string(i);
        auto ms = p.passes[i].second;
        auto percent = p.total > 0 ? std::clamp(ms / p.total, 0., 1.) : 0.;
        auto bar = get("bar-" + id);
        auto width = std::format("{:.2f}%", percent * 36);
        if (bar->GetAttribute<std::string>("amount", "") != width) {
            bar->SetAttribute("amount", width);
            bar->SetProperty("width", width);
        }
        text(*get("time-" + id), std::format("{:.3f} ms   {:.1f}%", ms, percent * 100));
        ids_.push_back("bar-" + id);
    }
    if (p.neural && std::isfinite(p.loss) && (samples_.empty() || p.step != lastStep_)) {
        if (p.step < lastStep_)
            samples_.clear();
        lastStep_ = p.step;
        samples_.push_back(p.loss);
        if (samples_.size() > 2048)
            samples_.pop_front();
        dirtyChart_ = true;
    }
    element("loss-sparkline")->SetClass("hidden", !p.neural);
    text(*element("loss-sparkline"), std::format("Total loss (log)   /   {} samples", samples_.size()));
}
} // namespace vsb::rml

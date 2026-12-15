#include "editor/RmlDocument.hpp"
#include "editor/ProjectTemplates.hpp"
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
namespace vsb::rml {
using InputField = Rml::ElementFormControlInput;
void ShellDocument::submit(std::string action, std::string arg, std::string extra) {
    host_.edit({Op::workflow,
                std::move(action),
                {double(templateIndex_)},
                data_.generation,
                data_.listing,
                std::move(arg),
                std::move(extra)});
}
void ShellDocument::forms(const Model &model) {
    auto &p = data_;
    auto show = [&](const char *id, bool yes) { element(id)->SetClass("hidden", !yes); };
    show("workspace", !p.hub);
    show("project-hub", p.hub);
    show("modal-unsaved-changes", p.unsaved);
    if (p.unsaved)
        form_.clear();
    show("modal-form", !form_.empty());
    text(*element("dirty-title"), p.dirty ? "* Modified" : "");
    text(*element("hub-error"), p.hub ? model.notice : "");
    text(*element("save-error"), p.unsaved ? model.notice : "");
    formLinks_.clear();
    auto add = [&](std::string &html, std::string id, Asset item) {
        html += "<button id='" + id + "'>" + escape(item.title) + "</button>";
        ids_.push_back(id);
        formLinks_[id] = std::move(item);
    };
    if (p.hub) {
        auto query = static_cast<InputField *>(element("hub-search"))->GetValue();
        std::string results, templates;
        for (auto &item : p.catalog)
            if (matches(item.title + item.id, query))
                add(results, "entry-" + safe(item.id), {"hub-load", item.badge + "   /   " + item.title, item.id});
        markup("hub-results", catalogHtml_, results);
        for (size_t i = 0; i < projectTemplates.size(); ++i) {
            auto &t = projectTemplates[i];
            add(templates, "template-" + std::string(t.id), {"template", t.label, std::to_string(i)});
        }
        markup("hub-templates", templatesHtml_, templates);
        for (size_t i = 0; i < projectTemplates.size(); ++i)
            get("template-" + std::string(projectTemplates[i].id))->SetClass("selected", i == templateIndex_);
        text(*element("template-detail"), projectTemplates[templateIndex_].description);
    } else {
        for (auto id : {"file-new", "file-open", "file-hub"})
            enabled(*element(id), !p.locked);
        for (auto id : {"file-save", "file-save-as", "tree-types"})
            enabled(*element(id), p.scene && !p.locked);
        enabled(*element("tree-edit"), !p.locked);
        enabled(*element("btn-add-component"), !p.selection.empty() && !p.locked);
        bool resource = !p.assetAction.empty() && p.assetAction != "open";
        show("asset-create", resource);
        show("asset-assign", resource);
        show("asset-open", p.assetAction == "open");
        enabled(*element("asset-create"), !p.locked);
        enabled(*element("asset-assign"), !p.locked && !p.selection.empty());
        enabled(*element("asset-open"), !p.locked);
        std::string html;
        for (auto &item : p.components)
            add(html, item.id, item);
        bool mesh = std::ranges::any_of(p.components, [](auto &item) { return item.id == "models"; });
        mesh = mesh && std::ranges::none_of(p.components, [](auto &item) { return item.id == "light-type" || item.id == "neural-shadow"; });
        markup("component-actions", componentsHtml_, mesh ? "" : html);
        markup("mesh-actions", meshHtml_, mesh ? html : "");
        for (auto &item : p.components)
            enabled(*get(item.id), !p.locked);
    }
    if (form_.empty())
        return;
    bool entry = form_.starts_with("file-") || form_ == "hub-open" || form_ == "rename";
    show("form-path", entry);
    show("form-confirm", entry);
    show("form-pipeline", form_ == "file-new");
    std::string options;
    if (form_ == "edit") {
        add(options, "tree-camera", {"camera", "Global camera", {}});
        if (!p.selection.empty()) {
            add(options, "tree-rename", {"rename", "Rename   F2", {}});
            add(options, "tree-duplicate", {"duplicate", "Duplicate   Ctrl+D", {}});
            add(options, "tree-parent", {"parents", "Change parent", {}});
        }
    }
    for (auto &item : p.choices) {
        if (item.menu != form_)
            continue;
        auto &arg = item.argument;
        add(options, "option-" + item.id + (arg.empty() ? "" : "-" + safe(arg)), {item.id, item.title, arg});
    }
    if (!entry && options.empty())
        options = "<p>No compatible options available.</p>";
    markup("form-options", optionsHtml_, options);
}
void ShellDocument::formClick(const std::string &id) {
    auto input = [&](const char *name) { return static_cast<InputField *>(element(name)); };
    if (data_.unsaved) {
        if (id.starts_with("btn-unsaved-"))
            submit(id);
        return;
    }
    auto open = [&](std::string key, std::string title) {
        form_ = std::move(key);
        text(*element("form-title"), title);
        input("form-path")->SetValue(form_ == "rename" ? data_.entityName : "");
        input("form-pipeline")->SetValue("");
        element("modal-form")->SetClass("hidden", false);
        if (form_ == "rename" || form_.starts_with("file-") || form_ == "hub-open") {
            input("form-path")->SetClass("hidden", false);
            input("form-path")->Focus();
        }
    };
    if (id == "form-confirm" || id == "form-cancel") {
        if (id == "form-confirm" && !form_.empty())
            submit(form_, input("form-path")->GetValue(), input("form-pipeline")->GetValue());
        input("form-path")->Blur();
        input("form-pipeline")->Blur();
        form_.clear();
        return;
    }
    if (id == "file-new")
        open(id, "New scene / name or path");
    if (id == "file-open" || id == "hub-open")
        open(id, "Open project, scene or experiment");
    if (id == "file-save-as")
        open(id, "Save scene as / new .vsb.toml path");
    if (id == "file-save" || id == "file-hub")
        submit(id);
    if (id == "hub-create")
        submit(id, input("hub-folder")->GetValue(), input("hub-name")->GetValue());
    if (id == "tree-types")
        open("create", "Create entity");
    if (id == "tree-edit")
        open("edit", "Edit hierarchy");
    if (id == "btn-add-component")
        open("add", "Add component");
    if (id == "asset-open")
        submit(id, data_.asset);
    if (id == "asset-create" || id == "asset-assign")
        submit(id == "asset-create" ? "instantiate" : "assign", data_.asset);
    if (id == "rename")
        open(id, "Rename entity");
    auto found = formLinks_.find(id);
    if (found == formLinks_.end())
        return;
    auto &item = found->second;
    auto &key = item.id;
    if (key == "template") {
        templateIndex_ = std::stoul(item.badge);
        return;
    }
    if (key == "rename") {
        open(key, "Rename entity");
        return;
    }
    if (key == "parents" || key == "models" || key == "textures" || key == "shapes") {
        open(key, key == "parents" ? "Choose parent" : "Choose " + key);
        return;
    }
    if (key == "camera") {
        folded_.erase("Camera");
        if (!data_.scene) {
            form_.clear();
            return;
        }
    }
    submit(key, item.badge);
    form_.clear();
}
bool ShellDocument::formKey(SDL_Keycode code, int mods) {
    if (data_.unsaved) {
        if (code == SDLK_ESCAPE)
            submit("btn-unsaved-cancel");
        return true;
    }
    if (!form_.empty()) {
        if (code == SDLK_ESCAPE) {
            formClick("form-cancel");
            return true;
        }
        if (code == SDLK_RETURN && element("form-confirm")->IsVisible(true)) {
            formClick("form-confirm");
            return true;
        }
        return false;
    }
    if (data_.locked || system_.editing() || !active_.empty())
        return false;
    if (code == SDLK_F2 && !data_.selection.empty()) {
        formClick("rename");
        return true;
    }
    if (mods & Rml::Input::KM_CTRL) {
        if (code == SDLK_O) {
            formClick(data_.hub ? "hub-open" : "file-open");
            return true;
        }
        if (code == SDLK_N && !data_.hub) {
            formClick("file-new");
            return true;
        }
        if (code == SDLK_S && data_.scene) {
            formClick(mods & Rml::Input::KM_SHIFT ? "file-save-as" : "file-save");
            return true;
        }
        if (code == SDLK_D && !data_.selection.empty()) {
            submit("duplicate");
            return true;
        }
    }
    return false;
}
} // namespace vsb::rml

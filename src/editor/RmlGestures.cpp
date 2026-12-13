#include "editor/RmlDocument.hpp"
namespace vsb::rml {
void ShellDocument::send(Op op, std::string id, Values value) {
    if (!data_.locked)
        host_.edit({op, std::move(id), value, data_.generation, data_.listing});
}
void ShellDocument::panelClick(std::string id) {
    auto toggle = [](auto& set, const auto& name) {
        if (!set.erase(name))
            set.insert(name);
    };
    if (id.starts_with("tab-"))
        tab_ = id.substr(4);
    if (id == "assets-grid" || id == "assets-list" || id.starts_with("fold-"))
        listsDirty_ = true;
    if (id == "assets-grid")
        list_ = false;
    if (id == "assets-list")
        list_ = true;
    if (id == "console-clear" && !logs_.empty())
        clear_ = logs_.back().serial;
    for (int i = 0; i < 3; ++i)
        if (id == "log-" + std::to_string(i))
            levels_[i] = !levels_[i];
    if (id == "tree-create")
        send(Op::create);
    if (id == "tree-delete")
        send(Op::remove, data_.selection);
    if (id == "reset-camera")
        send(Op::reset, "Reset Camera");
    if (auto it = links_.find(id); it != links_.end()) {
        if (id.starts_with("fold-"))
            toggle(collapsed_, it->second.id);
        else
            send(it->second.op, it->second.id);
    }
    if (auto group = groups_.find(id); group != groups_.end())
        toggle(folded_, group->second);
    for (auto& f : data_.fields)
        if (f.color) {
            if (id == f.id)
                toggle(expanded_, id);
            if (id == "mode-" + f.id) {
                expanded_.insert(f.id);
                toggle(hsv_, f.id);
            }
        }
}

bool ShellDocument::press(const Rml::Element* node) {
    if (!active_.empty())
        cancel();
    if (data_.locked)
        return false;
    while (node && node->GetId().empty())
        node = node->GetParentNode();
    if (!node)
        return false;
    auto it = controls_.find(node->GetId());
    if (it == controls_.end())
        return false;
    if (auto* focus = context_->GetFocusElement())
        focus->Blur();
    active_ = it->first;
    control_ = it->second;
    auto& c = control_;
    const auto value = c.axis == c.field.count ? c.gain : c.displayed[c.axis];
    drag_ = {value, value, c.field.step, c.field.low, c.field.high};
    return true;
}
void ShellDocument::preview() {
    auto& c = control_;
    auto v = c.displayed;
    if (c.axis < c.field.count)
        v[c.axis] = drag_.value;
    if (c.field.color) {
        if (hsv_.contains(c.field.id)) {
            hues_[c.field.id] = v[0];
            v = rgb(v);
        }
        if (c.field.hdr) {
            double gain = c.axis == c.field.count ? drag_.value : c.gain;
            gains_[c.field.id] = gain;
            for (int i = 0; i < 3; ++i)
                v[i] *= gain;
        }
    }
    send(Op::preview, c.field.id, v);
}
bool ShellDocument::scrub(float previous, int modifiers) {
    if (active_.empty())
        return false;
    if (!typing_ && drag_.move((pointer_.x - previous) / scale_, modifiers & Rml::Input::KM_SHIFT))
        preview();
    return true;
}
bool ShellDocument::release() {
    if (active_.empty())
        return false;
    if (drag_.dragging) {
        if (drag_.initial == drag_.value)
            cancel();
        else {
            send(Op::finish);
            active_.clear();
        }
    } else {
        typing_ = replace_ = true;
        input_ = number(drag_.value);
        host_.textInput(true);
    }
    return true;
}
void ShellDocument::cancel() {
    if (active_.empty())
        return;
    send(Op::cancel);
    if (typing_)
        host_.textInput(false);
    gains_.erase(control_.field.id);
    active_.clear();
    typing_ = false;
}
bool ShellDocument::key(SDL_Keycode code, int mods, bool repeat) {
    if (!active_.empty() && code == SDLK_ESCAPE) {
        cancel();
        return true;
    }
    if (typing_) {
        if (code == SDLK_RETURN || code == SDLK_KP_ENTER) {
            if (replace_) {
                cancel();
                return true;
            }
            if (drag_.parse(input_)) {
                if (drag_.value != drag_.initial) {
                    preview();
                    send(Op::finish);
                }
                active_.clear();
                typing_ = false;
                host_.textInput(false);
            }
        } else if (code == SDLK_BACKSPACE || code == SDLK_DELETE) {
            if (replace_)
                input_.clear();
            else if (!input_.empty())
                input_.pop_back();
            replace_ = false;
        } else if (mods & Rml::Input::KM_CTRL) {
            if (code == SDLK_A)
                replace_ = true;
            if (code == SDLK_V) {
                input_ = host_.clipboard();
                replace_ = false;
            }
        }
        return true;
    }
    if (active_.empty() && !system_.editing() && !repeat && (mods & Rml::Input::KM_CTRL)) {
        if (code == SDLK_Z || code == SDLK_Y) {
            gains_.clear();
            send(code == SDLK_Z ? Op::undo : Op::redo);
            return true;
        }
    }
    return false;
}
} // namespace vsb::rml

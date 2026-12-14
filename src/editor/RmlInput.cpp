#include "editor/RmlDocument.hpp"
#include <RmlUi/Core/Elements/ElementFormControlSelect.h>
#include <SDL3/SDL_mouse.h>

namespace vsb::rml {
namespace {
int mouseButton(unsigned button) {
    switch (button) {
    case SDL_BUTTON_LEFT:
        return 0;
    case SDL_BUTTON_RIGHT:
        return 1;
    case SDL_BUTTON_MIDDLE:
        return 2;
    default:
        return -1;
    }
}
} // namespace

bool ShellDocument::pointerOnViewport() const {
    if (data_.unsaved || !form_.empty() || !active_.empty() || system_.editing() || split_ != Split::none ||
        !image_.contains(pointer_.x, pointer_.y))
        return false;
    const auto *host = element("viewport-host");
    for (auto *hovered = context_->GetHoverElement(); hovered; hovered = hovered->GetParentNode())
        if (hovered == host)
            return true;
    return false;
}

void ShellDocument::viewportEvent(Pointer event, Point delta, float wheel) {
    const Point uv{(pointer_.x - image_.x) / std::max(image_.width, 1),
                   (pointer_.y - image_.y) / std::max(image_.height, 1)};
    host_.pointer({event, uv, delta, cameraButton_, wheel, image_.contains(pointer_.x, pointer_.y)});
}

void ShellDocument::move(Point position, int modifiers) {
    const Point previous = pointer_;
    pointer_ = position;
    if (cameraButton_ >= 0) {
        viewportEvent(Pointer::move, {(position.x - previous.x) / scale_, (position.y - previous.y) / scale_});
        return;
    }
    context_->ProcessMouseMove(static_cast<int>(position.x), static_cast<int>(position.y), modifiers);
    if (scrub(previous.x, modifiers))
        return;
    if (split_ != Split::none) {
        if (split_ == Split::left)
            splits_.left = splitStart_ + (position.x - splitPress_.x) / scale_;
        if (split_ == Split::right)
            splits_.right = splitStart_ + (splitPress_.x - position.x) / scale_;
        if (split_ == Split::bottom)
            splits_.bottom = splitStart_ + (splitPress_.y - position.y) / scale_;
        layoutDirty_ = true;
    } else if (pointerOnViewport())
        viewportEvent(Pointer::move);
    else
        host_.pointer({Pointer::move, {}, {}, -1, 0, false});
}

void ShellDocument::process(const SDL_Event &event, unsigned sdlModifiers) {
    const auto modifiers = RmlSdlSystemInterface::modifiers(sdlModifiers);
    switch (event.type) {
    case SDL_EVENT_MOUSE_MOTION:
        move({event.motion.x * density_.x, event.motion.y * density_.y}, modifiers);
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN: {
        move({event.button.x * density_.x, event.button.y * density_.y}, modifiers);
        const int button = mouseButton(event.button.button);
        if (button < 0 || cameraButton_ >= 0)
            break;
        if (button == 0) {
            const auto *hovered = context_->GetHoverElement();
            if (press(hovered))
                break;
            const auto current = layout(size_, scale_, splits_);
            splitPress_ = pointer_;
            if (hovered == element("split-left")) {
                split_ = Split::left;
                splitStart_ = current.left / scale_;
            } else if (hovered == element("split-right")) {
                split_ = Split::right;
                splitStart_ = current.right / scale_;
            } else if (hovered == element("split-bottom")) {
                split_ = Split::bottom;
                splitStart_ = current.bottom / scale_;
            }
        }
        if (pointerOnViewport()) {
            cameraButton_ = button;
            const Point uv{(pointer_.x - image_.x) / image_.width, (pointer_.y - image_.y) / image_.height};
            host_.pointer({Pointer::down, uv, {}, button, 0, true, bool(modifiers & Rml::Input::KM_SHIFT)});
            break;
        }
        context_->ProcessMouseButtonDown(button, modifiers);
        break;
    }
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        move({event.button.x * density_.x, event.button.y * density_.y}, modifiers);
        const int button = mouseButton(event.button.button);
        if (cameraButton_ >= 0) {
            if (button == cameraButton_) {
                viewportEvent(Pointer::up);
                cameraButton_ = -1;
                move(pointer_, modifiers);
            }
            break;
        }
        if (button == 0 && release())
            break;
        if (button >= 0)
            context_->ProcessMouseButtonUp(button, modifiers);
        if (button == 0 && split_ != Split::none) {
            const auto current = layout(size_, scale_, splits_);
            splits_ = {current.left / scale_, current.right / scale_, current.bottom / scale_};
            split_ = Split::none;
        }
        break;
    }
    case SDL_EVENT_MOUSE_WHEEL: {
        move({event.wheel.mouse_x * density_.x, event.wheel.mouse_y * density_.y}, modifiers);
        if (cameraButton_ >= 0)
            break;
        const float direction = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.f : 1.f;
        if (pointerOnViewport())
            viewportEvent(Pointer::wheel, {}, direction * event.wheel.y);
        else
            context_->ProcessMouseWheel({-direction * event.wheel.x, -direction * event.wheel.y}, modifiers);
        break;
    }
    case SDL_EVENT_KEY_DOWN:
        if (cameraButton_ >= 0) {
            if (event.key.key == SDLK_ESCAPE)
                viewportEvent(Pointer::cancel);
            break;
        }
        if (!event.key.repeat && !typing_ && formKey(event.key.key, modifiers))
            break;
        if (data_.unsaved)
            break;
        if (!form_.empty()) {
            context_->ProcessKeyDown(RmlSdlSystemInterface::key(event.key.key), modifiers);
            break;
        }
        if (!event.key.repeat && !typing_ && active_.empty() && !system_.editing() && !data_.locked &&
            !(modifiers & (Rml::Input::KM_CTRL | Rml::Input::KM_ALT))) {
            constexpr std::array keys{SDLK_Q, SDLK_W, SDLK_E, SDLK_R, SDLK_X};
            const auto found = std::ranges::find(keys, event.key.key);
            if (found != keys.end()) {
                host_.tool(int(found - keys.begin()));
                break;
            }
        }
        if (key(event.key.key, modifiers, event.key.repeat))
            break;
        if (!system_.editing() && !event.key.repeat && event.key.key == SDLK_R && (modifiers & Rml::Input::KM_CTRL)) {
            reloadRequested_ = true;
        } else {
            context_->ProcessKeyDown(RmlSdlSystemInterface::key(event.key.key), modifiers);
        }
        break;
    case SDL_EVENT_KEY_UP:
        context_->ProcessKeyUp(RmlSdlSystemInterface::key(event.key.key), modifiers);
        break;
    case SDL_EVENT_TEXT_INPUT:
        if (typing_) {
            if (replace_) {
                input_.clear();
                replace_ = false;
            }
            input_ += event.text.text;
            break;
        }
        context_->ProcessTextInput(Rml::String(event.text.text));
        break;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        if (cameraButton_ >= 0)
            break; // SDL auto-capture keeps routing the owning button until release.
        [[fallthrough]];
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        suspend();
        break;
    default:
        break;
    }
}

void ShellDocument::suspend() {
    cancel();
    if (cameraButton_ >= 0)
        viewportEvent(Pointer::cancel);
    if (split_ != Split::none)
        for (const int button : {0, 1, 2})
            context_->ProcessMouseButtonUp(button, 0);
    cameraButton_ = -1;
    split_ = Split::none;
    context_->ProcessMouseLeave();
}

void ShellDocument::ProcessEvent(Rml::Event &event) {
    if (event.GetId() == Rml::EventId::Change) {
        auto *target = static_cast<Rml::ElementFormControlSelect *>(element("view-target"));
        const auto value = target->GetValue();
        if (!value.empty())
            host_.select(value);
    } else {
        for (auto *node = event.GetTargetElement(); node; node = node->GetParentNode())
            if (!node->GetId().empty()) {
                click(*node);
                break;
            }
    }
}

void ShellDocument::click(Rml::Element &node) {
    if (data_.unsaved && !node.GetId().starts_with("btn-unsaved-"))
        return;
    if (!data_.unsaved && !form_.empty()) {
        auto *parent = &node;
        while (parent && parent != element("modal-form"))
            parent = parent->GetParentNode();
        if (!parent)
            return;
    }
    if (node.HasAttribute("disabled"))
        return;
    const auto &id = node.GetId();
    for (int i = 0; i < int(tools.size()); ++i)
        if (id == tools[i])
            host_.tool(i);
    constexpr std::pair<std::string_view, Action> transport[]{{"btn-play", Action::play},
                                                              {"btn-pause", Action::pause},
                                                              {"btn-step", Action::step},
                                                              {"btn-stop", Action::stop},
                                                              {"file-exit", Action::exit}};
    for (const auto &[name, action] : transport)
        if (id == name)
            host_.action(action);

    auto *file = element("file-menu");
    auto *view = element("reload-ui");
    const bool openFile = id == "menu-file" && !file->IsClassSet("open");
    const bool openView = id == "menu-view" && !view->IsClassSet("open");
    file->SetClass("open", openFile);
    view->SetClass("open", openView);
    if (id == "reload-ui")
        reloadRequested_ = true;

    formClick(id);
    panelClick(id);
}
} // namespace vsb::rml

#include "editor/RmlDocument.hpp"
#include "core/PathText.hpp"
#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/Elements/ElementFormControlSelect.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <stdexcept>

namespace vsb::rml {
void px(Rml::Element *node, const char *property, int value) {
    node->SetProperty(property, std::to_string(value) + "px");
}
void text(Rml::Element &node, std::string_view value) {
    if (auto *existing = rmlui_dynamic_cast<Rml::ElementText *>(node.GetFirstChild())) {
        if (existing->GetText() != value)
            existing->SetText(Rml::String(value));
    } else {
        node.SetInnerRML("");
        node.AppendChild(node.GetOwnerDocument()->CreateTextNode(Rml::String(value)));
    }
}
void appendText(Rml::Element &node, std::string &value) {
    if (const auto *leaf = rmlui_dynamic_cast<const Rml::ElementText *>(&node))
        value += leaf->GetText();
    for (int i = 0; i < node.GetNumChildren(); ++i)
        appendText(*node.GetChild(i), value);
}
Rect bounds(Rml::Element &node) {
    const auto start = node.GetAbsoluteOffset(Rml::BoxArea::Border);
    const auto size = node.GetBox().GetSize(Rml::BoxArea::Border);
    return {static_cast<int>(std::round(start.x)), static_cast<int>(std::round(start.y)),
            static_cast<int>(std::round(size.x)), static_cast<int>(std::round(size.y))};
}
void enabled(Rml::Element &node, bool value) {
    node.SetPseudoClass("disabled", !value);
    if (value)
        node.RemoveAttribute("disabled");
    else if (!node.HasAttribute("disabled"))
        node.SetAttribute("disabled", true);
}

ShellDocument::ShellDocument(SystemHost &host, const char *root)
    : host_(host), root_(pathFromText(root)), render_(host.renderer()), system_(host) {
    Rml::SetRenderInterface(&render_);
    Rml::SetSystemInterface(&system_);
    Rml::SetFileInterface(&files_);
    Rml::SetTextInputHandler(&system_);
    if (!Rml::Initialise())
        throw std::runtime_error("Could not initialize RmlUi");
    try {
        context_ = Rml::CreateContext("virtualSandbox", {size_.width, size_.height});
        if (!context_)
            throw std::runtime_error("Could not create the RmlUi context");
        for (const auto name : {"IBMPlexSans-Regular.ttf", "IBMPlexSans-SemiBold.ttf", "IBMPlexMono-Regular.ttf"})
            if (!Rml::LoadFontFace(pathText(root_ / "fonts" / name)))
                throw std::runtime_error(std::string("Could not load RmlUi font ") + name);
        if (!reload())
            throw std::runtime_error("Could not load editor.rml and editor.rcss");
    } catch (...) {
        shutdown();
        throw;
    }
}
ShellDocument::~ShellDocument() { shutdown(); }
void ShellDocument::shutdown() noexcept {
    releaseCharts();
    Rml::Shutdown();
    Rml::SetRenderInterface(nullptr);
    Rml::SetSystemInterface(nullptr);
    Rml::SetFileInterface(nullptr);
    Rml::SetTextInputHandler(nullptr);
}

bool ShellDocument::reload() {
    const auto before = system_.diagnostics();
    Rml::Factory::ClearStyleSheetCache();
    Rml::Factory::ClearTemplateCache();
    auto *candidate = context_->LoadDocument(pathText(root_ / "editor.rml"));
    constexpr std::array controls{"menu-file", "menu-view", "file-exit",  "reload-ui",   "btn-play",     "btn-pause",
                                  "btn-step",  "btn-stop",  "tab-assets", "tab-console", "tab-profiler", "tab-mcp"};
    const auto missing = [&](const char *id) { return !candidate->GetElementById(id); };
    auto input = [&](const char *id) {
        return rmlui_dynamic_cast<Rml::ElementFormControlInput *>(candidate->GetElementById(id));
    };
    const bool valid = candidate && system_.diagnostics() == before && !std::ranges::any_of(inspectedIds, missing) &&
                       !std::ranges::any_of(tools, missing) && !std::ranges::any_of(controls, missing) &&
                       input("outliner-search") && input("assets-search") && input("console-search") &&
                       !missing("center-panel") && !missing("view-wrap") && !missing("status-resolution") &&
                       !missing("status-fps") && !missing("status-gpu") && !missing("status-memory") &&
                       !missing("mesh-actions") && input("hub-name") && input("hub-folder") && input("hub-search") &&
                       input("form-path") && input("form-pipeline") &&
                       rmlui_dynamic_cast<Rml::ElementFormControlSelect *>(candidate->GetElementById("view-target"));
    if (!valid) {
        if (candidate)
            candidate->Close();
        host_.log(true, "Reload UI failed. Check editor.rml, editor.rcss and the required element IDs.");
        return false;
    }
    auto *previous = document_;
    auto previousNodes = std::move(mounted_);
    mounted_.clear();
    document_ = candidate;
    for (auto id : tools) mounted_.emplace(id,candidate->GetElementById(id));
    for (auto id : inspectedIds)
        mounted_.emplace(id, candidate->GetElementById(id));
    for (auto id : {"center-panel", "view-wrap", "mesh-actions", "status-resolution", "status-fps", "status-gpu",
                    "status-memory"})
        mounted_.emplace(id, candidate->GetElementById(id));
    applyLayout();
    candidate->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
    const auto host = inspect("viewport-host");
    if (!host.visible || host.bounds.width <= 0 || host.bounds.height <= 0) {
        document_ = previous;
        mounted_ = std::move(previousNodes);
        candidate->Close();
        layoutDirty_ = true;
        host_.log(true, "Reload UI failed because the viewport has no area.");
        return false;
    }
    if (previous) {
        suspend();
        listsDirty_ = true;
        schema_.clear();
        catalogHtml_.clear();
        optionsHtml_.clear();
        componentsHtml_.clear();
        meshHtml_.clear();
        templatesHtml_.clear();
        treeMarkup_.clear();
        pathMarkup_.clear();
        assetsMarkup_.clear();
        bars_.clear();
        logIds_.clear();
        releaseCharts();
        previous->Close();
        Rml::ReleaseTextures(&render_);
    }
    document_->AddEventListener("click", this);
    element("view-target")->AddEventListener("change", this);
    imageSize_ = {}; // The replacement image node still needs its first fit.
    targets_.clear();
    ++revision_;
    return true;
}

void ShellDocument::dimensions(Size pixels, Point density, float scale) {
    density_ = density;
    if (pixels.width == size_.width && pixels.height == size_.height && scale == scale_)
        return;
    size_ = pixels;
    scale_ = scale;
    context_->SetDimensions({size_.width, size_.height});
    context_->SetDensityIndependentPixelRatio(scale_);
    layoutDirty_ = true;
}

void ShellDocument::applyLayout() {
    const auto [left, right, bottom, gap] = layout(size_, scale_, splits_);
    const auto status = static_cast<int>(std::round(27 * scale_));
    px(document_, "width", size_.width);
    px(document_, "height", size_.height);
    auto *center = element("center-panel");
    auto *leftSplit = element("split-left");
    auto *rightSplit = element("split-right");
    auto *traySplit = element("split-bottom");
    px(element("panel-outliner"), "width", left);
    px(element("panel-inspector"), "width", right);
    px(center, "left", left + gap);
    px(center, "right", right + gap);
    px(leftSplit, "left", left);
    px(rightSplit, "right", right);
    px(leftSplit, "width", gap);
    px(rightSplit, "width", gap);
    px(traySplit, "height", gap);
    px(traySplit, "bottom", status + bottom);
    px(element("panel-bottom"), "height", bottom);
    for (auto *node : {center, leftSplit, rightSplit, element("panel-outliner"), element("panel-inspector")})
        px(node, "bottom", status + bottom + gap);
    layoutDirty_ = false;
}
void ShellDocument::fit(Size image) {
    const auto host = bounds(*element("viewport-host"));
    auto *node = element("viewport-image");
    image_ = {};
    if (image.width > 0 && image.height > 0) {
        const auto ratio =
            std::min(static_cast<float>(host.width) / image.width, static_cast<float>(host.height) / image.height);
        const auto width = static_cast<int>(std::floor(image.width * ratio));
        const auto height = static_cast<int>(std::floor(image.height * ratio));
        if (width >= minimumViewportPixels && height >= minimumViewportPixels)
            image_ = {host.x + (host.width - width) / 2, host.y + (host.height - height) / 2, width, height};
    }
    node->SetProperty("display", image_.width ? "block" : "none");
    if (image_.width) {
        px(node, "left", image_.x - host.x);
        px(node, "top", image_.y - host.y);
        px(node, "width", image_.width);
        px(node, "height", image_.height);
    }
    imageSize_ = image;
}

void ShellDocument::update(const Model &model) {
    if (std::exchange(reloadRequested_, false))
        reload();
    text(*element("experiment-name"), model.name);
    text(*element("experiment-detail"), model.detail);
    auto *timings = model.timings;
    using Clock = UiTimings::Clock;
    auto start = timings ? Clock::now() : Clock::time_point{};
    if (model.panels && data_.hub != model.panels->hub) {
        suspend();
        form_.clear();
        releaseCharts();
        listsDirty_ = true;
        if (auto *focus = context_->GetFocusElement())
            focus->Blur();
        layoutDirty_ = true;
    }
    if (model.panels && (model.panels->locked != data_.locked || model.panels->unsaved != data_.unsaved)) {
        form_.clear();
        if (auto *focus = context_->GetFocusElement())
            focus->Blur();
    }
    refresh(model);
    forms(model);
    if (timings)
        timings->refresh = UiTimings::elapsed(start);
    text(*element("ui-notice"), model.notice);
    auto &mode = *element("playback-status");
    constexpr std::array labels{"Edit", "Play", "Paused"};
    text(mode, labels[static_cast<unsigned>(model.mode)]);
    mode.SetClass("playing", model.mode == Mode::play);
    mode.SetClass("paused", model.mode == Mode::paused);
    const bool active = model.image.width > 0 && !model.busy;
    enabled(*element("btn-play"), active && model.mode != Mode::play);
    enabled(*element("btn-pause"), active && model.mode == Mode::play);
    enabled(*element("btn-step"), active && model.mode == Mode::paused);
    enabled(*element("btn-stop"), active && model.mode != Mode::edit);
    for (int i = 0; i < int(tools.size()); ++i) {
        auto *button = element(tools[i]);
        enabled(*button, active && model.mode == Mode::edit && model.target == "final" &&
                             (i == 6 || (model.panels && model.panels->scene)));
        button->SetClass("chosen", i < 4 ? model.tool == i : i == 5 && model.guides);
        if (i == 4)
            text(*button, model.local ? "Local" : "World");
    }
    auto *targets = static_cast<Rml::ElementFormControlSelect *>(element("view-target"));
    if (!std::ranges::equal(targets_, model.targets)) {
        targets_.assign(model.targets.begin(), model.targets.end());
        targets->RemoveAll();
        for (const auto &name : targets_)
            targets->Add(Rml::StringUtilities::EncodeRml(name), name);
    }
    if (targets->GetValue() != model.target)
        targets->SetValue(Rml::String(model.target));
    if (timings)
        start = Clock::now();
    const bool layoutChanged = layoutDirty_;
    if (layoutChanged)
        applyLayout();
    if (timings) {
        timings->layout = UiTimings::elapsed(start);
        start = Clock::now();
    }
    context_->Update();
    if (timings) {
        timings->update = UiTimings::elapsed(start);
        ++timings->updates;
    }
    if (!data_.hub &&
        (layoutChanged || model.image.width != imageSize_.width || model.image.height != imageSize_.height)) {
        if (timings) {
            const bool resized = model.image.width != imageSize_.width || model.image.height != imageSize_.height;
            timings->fitReasons =
                (layoutChanged ? 1u : 0u) | (resized ? 2u : 0u) | (!element("viewport-image")->IsVisible() ? 4u : 0u);
            start = Clock::now();
        }
        fit(model.image);
        if (timings) {
            timings->layout += UiTimings::elapsed(start);
            start = Clock::now();
        }
        context_->Update();
        if (timings) {
            timings->second = UiTimings::elapsed(start);
            ++timings->updates;
        }
    }
}

DomElement ShellDocument::inspect(const char *id) const {
    auto *node = element(id);
    if (!node)
        return {};
    DomElement result;
    if (auto *field = rmlui_dynamic_cast<Rml::ElementFormControlInput *>(node))
        result.text = field->GetValue();
    else
        appendText(*node, result.text);
    result.classes = node->GetClassNames();
    result.bounds = bounds(*node);
    result.visible = node->IsVisible(true);
    result.disabled = node->HasAttribute("disabled");
    return result;
}
} // namespace vsb::rml

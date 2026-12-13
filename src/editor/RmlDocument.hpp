#pragma once

#include "editor/RmlInterfaces.hpp"
#include "editor/RmlLayout.hpp"
#include <array>
#include <filesystem>
#include <vector>

namespace vsb::rml {
class ShellDocument final : public Document, public Rml::EventListener {
public:
    ShellDocument(SystemHost& host, const char* root);
    ~ShellDocument();
    void destroy() noexcept override { delete this; }
    void dimensions(Size pixels, Point density, float scale) override;
    void process(const SDL_Event& event, unsigned modifiers) override;
    void suspend() override;
    void update(const Model& model) override;
    void render() override { context_->Render(); }
    DomElement inspect(const char* id) const override;
    bool resizing() const override { return split_ != Split::none; }
    unsigned revision() const override { return revision_; }
    void ProcessEvent(Rml::Event& event) override;

private:
    enum class Split { none, left, right, bottom };
    bool reload();
    Rml::Element* element(const char* id) const { return document_->GetElementById(id); }
    void applyLayout();
    void fit(Size image);
    void move(Point position, int modifiers);
    bool pointerOnViewport() const;
    void click(Rml::Element& element);
    void shutdown() noexcept;

    SystemHost& host_;
    std::filesystem::path root_;
    RmlDrawInterface render_;
    RmlSdlSystemInterface system_;
    NativeFiles files_;
    Rml::Context* context_ = nullptr;
    Rml::ElementDocument* document_ = nullptr;
    Size size_{1280, 720};
    Point density_{1, 1}, pointer_, splitPress_;
    float scale_ = 1, splitStart_ = 0;
    Splits splits_;
    Rect image_;
    Size imageSize_;
    Split split_ = Split::none;
    int cameraButton_ = -1;
    std::vector<std::string> targets_, rows_;
    unsigned revision_ = 0;
    bool reloadRequested_ = false, layoutDirty_ = true;
};
}

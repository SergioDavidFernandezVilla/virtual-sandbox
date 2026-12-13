#pragma once

#include "editor/RmlUiBridge.hpp"
#include <RmlUi/Core.h>
#include <RmlUi/Core/TextInputHandler.h>
#include <SDL3/SDL_events.h>

namespace vsb::rml {
class RmlDrawInterface final : public Rml::RenderInterface {
public:
    explicit RmlDrawInterface(RenderHost& host) : host_(host) {}
    Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> vertices,
                                                Rml::Span<const int> indices) override;
    void RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation,
                        Rml::TextureHandle texture) override;
    void ReleaseGeometry(Rml::CompiledGeometryHandle handle) override { host_.releaseGeometry(handle); }
    Rml::TextureHandle LoadTexture(Rml::Vector2i& dimensions, const Rml::String& source) override;
    Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i dimensions) override;
    void ReleaseTexture(Rml::TextureHandle handle) override { host_.releaseTexture(handle); }
    void EnableScissorRegion(bool enable) override { scissorEnabled_ = enable; }
    void SetScissorRegion(Rml::Rectanglei region) override {
        scissor_ = {region.Left(), region.Top(), region.Width(), region.Height()};
    }

private:
    RenderHost& host_;
    Rect scissor_;
    bool scissorEnabled_ = false;
};

class RmlSdlSystemInterface final : public Rml::SystemInterface, public Rml::TextInputHandler {
public:
    explicit RmlSdlSystemInterface(SystemHost& host) : host_(host) {}
    double GetElapsedTime() override { return host_.elapsed(); }
    void SetMouseCursor(const Rml::String& name) override;
    void SetClipboardText(const Rml::String& text) override { host_.clipboard(text.c_str()); }
    void GetClipboardText(Rml::String& text) override { text = host_.clipboard(); }
    bool LogMessage(Rml::Log::Type type, const Rml::String& message) override;
    void OnActivate(Rml::TextInputContext* context) override;
    void OnDeactivate(Rml::TextInputContext* context) override;
    void OnDestroy(Rml::TextInputContext* context) override { OnDeactivate(context); }
    bool editing() const { return active_ != nullptr; }
    unsigned diagnostics() const { return diagnostics_; }
    static int modifiers(unsigned sdl);
    static Rml::Input::KeyIdentifier key(SDL_Keycode sym);

private:
    SystemHost& host_;
    Rml::TextInputContext* active_ = nullptr;
    unsigned diagnostics_ = 0;
};

class NativeFiles final : public Rml::FileInterface {
public:
    Rml::FileHandle Open(const Rml::String& path) override;
    void Close(Rml::FileHandle file) override;
    std::size_t Read(void* buffer, std::size_t size, Rml::FileHandle file) override;
    bool Seek(Rml::FileHandle file, long offset, int origin) override;
    std::size_t Tell(Rml::FileHandle file) override;
};
}

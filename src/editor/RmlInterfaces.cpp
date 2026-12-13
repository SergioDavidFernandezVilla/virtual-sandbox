#include "editor/RmlInterfaces.hpp"
#include "core/PathText.hpp"
#include <cstdio>

namespace vsb::rml {
Rml::CompiledGeometryHandle RmlDrawInterface::CompileGeometry(Rml::Span<const Rml::Vertex> vertices,
                                                                Rml::Span<const int> indices) {
    std::vector<Vertex> converted;
    converted.reserve(vertices.size());
    for (const auto& vertex : vertices) {
        const auto& c = vertex.colour;
        converted.push_back({{vertex.position.x, vertex.position.y}, {c.red, c.green, c.blue, c.alpha},
                             {vertex.tex_coord.x, vertex.tex_coord.y}});
    }
    return host_.compile(converted, {indices.data(), indices.size()});
}
void RmlDrawInterface::RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation,
                                      Rml::TextureHandle texture) {
    if (geometry)
        host_.draw(geometry, texture, {translation.x, translation.y}, scissorEnabled_ ? &scissor_ : nullptr);
}
Rml::TextureHandle RmlDrawInterface::LoadTexture(Rml::Vector2i& dimensions, const Rml::String& source) {
    if (pathFromText(source).filename() == "__virtualsandbox_viewport__") {
        dimensions = {1, 1};
        return viewportTexture;
    }
    Size size;
    const auto id = host_.load(source, size);
    dimensions = {size.width, size.height};
    return id;
}
Rml::TextureHandle RmlDrawInterface::GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i dimensions) {
    return host_.generate({source.data(), source.size()}, {dimensions.x, dimensions.y});
}

bool RmlSdlSystemInterface::LogMessage(Rml::Log::Type type, const Rml::String& message) {
    if (type <= Rml::Log::LT_WARNING) {
        ++diagnostics_;
        host_.log(type <= Rml::Log::LT_ERROR, message);
    }
    return true;
}
void RmlSdlSystemInterface::SetMouseCursor(const Rml::String& name) {
    const auto shape = name == "pointer" ? Cursor::pointer : name == "text" ? Cursor::text :
                       name == "ew-resize" ? Cursor::horizontal : name == "ns-resize" ? Cursor::vertical :
                       Cursor::arrow;
    host_.cursor(shape);
}
void RmlSdlSystemInterface::OnActivate(Rml::TextInputContext* context) {
    active_ = context;
    host_.textInput(true);
}
void RmlSdlSystemInterface::OnDeactivate(Rml::TextInputContext* context) {
    if (active_ == context) {
        active_ = nullptr;
        host_.textInput(false);
    }
}
int RmlSdlSystemInterface::modifiers(unsigned sdl) {
    using namespace Rml::Input;
    return (sdl & SDL_KMOD_CTRL ? KM_CTRL : 0) | (sdl & SDL_KMOD_SHIFT ? KM_SHIFT : 0) |
           (sdl & SDL_KMOD_ALT ? KM_ALT : 0) | (sdl & SDL_KMOD_GUI ? KM_META : 0) |
           (sdl & SDL_KMOD_CAPS ? KM_CAPSLOCK : 0) | (sdl & SDL_KMOD_NUM ? KM_NUMLOCK : 0) |
           (sdl & SDL_KMOD_SCROLL ? KM_SCROLLLOCK : 0);
}
Rml::Input::KeyIdentifier RmlSdlSystemInterface::key(SDL_Keycode sym) {
    using namespace Rml::Input;
    if (sym >= SDLK_A && sym <= SDLK_Z)
        return static_cast<KeyIdentifier>(KI_A + sym - SDLK_A);
    if (sym >= SDLK_0 && sym <= SDLK_9)
        return static_cast<KeyIdentifier>(KI_0 + sym - SDLK_0);
    if (sym >= SDLK_F1 && sym <= SDLK_F12)
        return static_cast<KeyIdentifier>(KI_F1 + sym - SDLK_F1);
    constexpr std::pair<SDL_Keycode, KeyIdentifier> keys[]{
        {SDLK_ESCAPE, KI_ESCAPE}, {SDLK_TAB, KI_TAB}, {SDLK_RETURN, KI_RETURN},
        {SDLK_BACKSPACE, KI_BACK}, {SDLK_SPACE, KI_SPACE}, {SDLK_DELETE, KI_DELETE}, {SDLK_INSERT, KI_INSERT},
        {SDLK_HOME, KI_HOME}, {SDLK_END, KI_END}, {SDLK_PAGEUP, KI_PRIOR}, {SDLK_PAGEDOWN, KI_NEXT},
        {SDLK_LEFT, KI_LEFT}, {SDLK_RIGHT, KI_RIGHT}, {SDLK_UP, KI_UP}, {SDLK_DOWN, KI_DOWN},
        {SDLK_LCTRL, KI_LCONTROL}, {SDLK_RCTRL, KI_RCONTROL}, {SDLK_LSHIFT, KI_LSHIFT}, {SDLK_RSHIFT, KI_RSHIFT},
        {SDLK_LALT, KI_LMENU}, {SDLK_RALT, KI_RMENU}, {SDLK_LGUI, KI_LWIN}, {SDLK_RGUI, KI_RWIN},
        {SDLK_COMMA, KI_OEM_COMMA}, {SDLK_PERIOD, KI_OEM_PERIOD}, {SDLK_MINUS, KI_OEM_MINUS},
        {SDLK_EQUALS, KI_OEM_PLUS}, {SDLK_SLASH, KI_OEM_2}, {SDLK_BACKSLASH, KI_OEM_5},
        {SDLK_SEMICOLON, KI_OEM_1}, {SDLK_APOSTROPHE, KI_OEM_7}, {SDLK_GRAVE, KI_OEM_3},
        {SDLK_LEFTBRACKET, KI_OEM_4}, {SDLK_RIGHTBRACKET, KI_OEM_6}, {SDLK_CAPSLOCK, KI_CAPITAL},
        {SDLK_KP_ENTER, KI_NUMPADENTER}, {SDLK_KP_0, KI_NUMPAD0}, {SDLK_KP_1, KI_NUMPAD1},
        {SDLK_KP_2, KI_NUMPAD2}, {SDLK_KP_3, KI_NUMPAD3}, {SDLK_KP_4, KI_NUMPAD4}, {SDLK_KP_5, KI_NUMPAD5},
        {SDLK_KP_6, KI_NUMPAD6}, {SDLK_KP_7, KI_NUMPAD7}, {SDLK_KP_8, KI_NUMPAD8}, {SDLK_KP_9, KI_NUMPAD9}};
    for (const auto& [sdl, rml] : keys)
        if (sym == sdl)
            return rml;
    return KI_UNKNOWN;
}

Rml::FileHandle NativeFiles::Open(const Rml::String& path) {
    const auto native = pathFromText(path);
#ifdef _WIN32
    return reinterpret_cast<Rml::FileHandle>(_wfopen(native.c_str(), L"rb"));
#else
    return reinterpret_cast<Rml::FileHandle>(std::fopen(native.c_str(), "rb"));
#endif
}
void NativeFiles::Close(Rml::FileHandle file) { std::fclose(reinterpret_cast<FILE*>(file)); }
std::size_t NativeFiles::Read(void* buffer, std::size_t size, Rml::FileHandle file) {
    return std::fread(buffer, 1, size, reinterpret_cast<FILE*>(file));
}
bool NativeFiles::Seek(Rml::FileHandle file, long offset, int origin) {
    return std::fseek(reinterpret_cast<FILE*>(file), offset, origin) == 0;
}
std::size_t NativeFiles::Tell(Rml::FileHandle file) {
    return static_cast<std::size_t>(std::ftell(reinterpret_cast<FILE*>(file)));
}
}

#pragma once
#include <imgui.h>
#include <cstdint>

namespace vsb::editorTheme {
constexpr ImVec4 rgb(std::uint32_t hex, float alpha = 1.0f) {
    return {static_cast<float>((hex >> 16) & 255) / 255.0f, static_cast<float>((hex >> 8) & 255) / 255.0f,
            static_cast<float>(hex & 255) / 255.0f, alpha};
}

inline constexpr ImVec4 canvas = rgb(0x111317);
inline constexpr ImVec4 panel = rgb(0x1D2025);
inline constexpr ImVec4 elevated = rgb(0x292D33);
inline constexpr ImVec4 field = rgb(0x171A1F);
inline constexpr ImVec4 hovered = rgb(0x394553);
inline constexpr ImVec4 separator = rgb(0x111317);
inline constexpr ImVec4 border = rgb(0x34393F);
inline constexpr ImVec4 selection = rgb(0x364B60);
inline constexpr ImVec4 selectedTab = rgb(0x292D33);
inline constexpr ImVec4 text = rgb(0xE6E9ED);
inline constexpr ImVec4 secondary = rgb(0xA8B0BB);
inline constexpr ImVec4 focus = rgb(0x86A5C1);
inline constexpr ImVec4 inactiveFocus = rgb(0x536479);
inline constexpr ImVec4 warning = rgb(0xC6A371);
inline constexpr ImVec4 error = rgb(0xD18C8C);
inline constexpr ImVec4 connected = rgb(0x91AE9B);
inline constexpr float bodySize = 15.0f;
inline constexpr float headingSize = 23.0f;

inline float units(float pixelsAt100Percent) {
    return pixelsAt100Percent * (ImGui::GetIO().FontDefault->FontSize / bodySize);
}

enum class Font { regular, heading, strong, mono };
inline ImFont* font(Font role) {
    return ImGui::GetIO().Fonts->Fonts[static_cast<int>(role)];
}
struct Typeface {
    explicit Typeface(Font role) { ImGui::PushFont(font(role)); }
    ~Typeface() { ImGui::PopFont(); }
    Typeface(const Typeface&) = delete;
    Typeface& operator=(const Typeface&) = delete;
};
inline ImFont* headingFont() {
    return font(Font::heading);
}

inline bool statusButton(const char* label, ImVec4 color) {
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    const bool pressed = ImGui::SmallButton(label);
    ImGui::PopStyleColor();
    return pressed;
}
}

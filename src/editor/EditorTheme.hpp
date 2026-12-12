#pragma once
#include <imgui.h>
#include <cstdint>

namespace vsb::editorTheme {
constexpr ImVec4 rgb(std::uint32_t hex, float alpha = 1.0f) {
    return {static_cast<float>((hex >> 16) & 255) / 255.0f, static_cast<float>((hex >> 8) & 255) / 255.0f,
            static_cast<float>(hex & 255) / 255.0f, alpha};
}

inline constexpr ImVec4 canvas = rgb(0x14171B);
inline constexpr ImVec4 panel = rgb(0x1C2026);
inline constexpr ImVec4 elevated = rgb(0x232830);
inline constexpr ImVec4 field = rgb(0x2A3038);
inline constexpr ImVec4 hovered = rgb(0x404D60);
inline constexpr ImVec4 separator = rgb(0x3B4450);
inline constexpr ImVec4 border = rgb(0x626F7F);
inline constexpr ImVec4 selection = rgb(0x314256);
inline constexpr ImVec4 selectedTab = rgb(0x2B3541);
inline constexpr ImVec4 text = rgb(0xE4E8EE);
inline constexpr ImVec4 secondary = rgb(0xADB8C5);
inline constexpr ImVec4 focus = rgb(0x8CA8C4);
inline constexpr ImVec4 inactiveFocus = rgb(0x748A9F);
inline constexpr ImVec4 warning = rgb(0xC6A371);
inline constexpr ImVec4 error = rgb(0xD18C8C);
inline constexpr ImVec4 connected = rgb(0x91AE9B);
inline constexpr float bodySize = 15.0f;
inline constexpr float headingSize = 23.0f;

inline float units(float pixelsAt100Percent) {
    return pixelsAt100Percent * (ImGui::GetIO().FontDefault->FontSize / bodySize);
}

inline ImFont* headingFont() {
    return ImGui::GetIO().Fonts->Fonts[1];
}

inline bool statusButton(const char* label, ImVec4 color) {
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    const bool pressed = ImGui::SmallButton(label);
    ImGui::PopStyleColor();
    return pressed;
}
}

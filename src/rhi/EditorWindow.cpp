#include "rhi/EditorWindow.hpp"
#include <SDL3/SDL.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#endif

namespace vsb {
bool windowSizeChanged(const SDL_Event& event) {
    return event.type == SDL_EVENT_WINDOW_RESIZED ||
           event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED ||
           event.type == SDL_EVENT_WINDOW_MINIMIZED || event.type == SDL_EVENT_WINDOW_RESTORED;
}

VkExtent2D windowExtent(SDL_Window* window) {
    int width = 0;
    int height = 0;
    if (!SDL_GetWindowSizeInPixels(window, &width, &height))
        throw std::runtime_error(SDL_GetError());
    if (width <= 0 || height <= 0 || (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED))
        return {};
    return {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)};
}

SDL_Window* openEditorWindow(VkExtent2D extent, DeletionQueue& cleanup) {
    if (!SDL_Init(SDL_INIT_VIDEO))
        throw std::runtime_error(SDL_GetError());
    cleanup.push([] { SDL_Quit(); });
    auto* window = SDL_CreateWindow("virtualSandbox", static_cast<int>(extent.width),
        static_cast<int>(extent.height), SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!window)
        throw std::runtime_error(SDL_GetError());
    cleanup.push([window] { SDL_DestroyWindow(window); });
#ifdef _WIN32
    if (auto hwnd = static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(window),
            SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr))) {
        const BOOL dark = TRUE;
        constexpr DWORD immersiveDarkMode = 20; // DWMWA_USE_IMMERSIVE_DARK_MODE on recent SDKs
        if (DwmSetWindowAttribute(hwnd, immersiveDarkMode, &dark, sizeof dark) == E_INVALIDARG)
            DwmSetWindowAttribute(hwnd, 19, &dark, sizeof dark);
    }
#endif
    SDL_SetWindowMinimumSize(window, 580, 400);
    return window;
}
}

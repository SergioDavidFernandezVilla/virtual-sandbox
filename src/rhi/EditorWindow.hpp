#pragma once

#include "rhi/VulkanContext.hpp"

union SDL_Event;

namespace vsb {
SDL_Window* openEditorWindow(VkExtent2D extent, DeletionQueue& cleanup);
VkExtent2D windowExtent(SDL_Window* window);
bool windowSizeChanged(const SDL_Event& event);
}

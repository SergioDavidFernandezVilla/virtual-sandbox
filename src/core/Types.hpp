#pragma once
#include <volk.h>
#include <stdexcept>
#include <string>

namespace vsb {
inline void checkVulkan(VkResult result, const char* operation) {
    if (result != VK_SUCCESS)
        throw std::runtime_error(std::string(operation) + " failed (VkResult " +
                                 std::to_string(result) + ")");
}
}
#define VK_CHECK(operation) ::vsb::checkVulkan((operation), #operation)

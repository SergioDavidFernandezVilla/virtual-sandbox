include(FetchContent)

function(vsb_dependency name repository revision)
    FetchContent_Declare(${name} URL "https://codeload.github.com/${repository}/tar.gz/${revision}"
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE ${ARGN})
endfunction()

vsb_dependency(sdl libsdl-org/SDL release-3.2.10)
vsb_dependency(volk zeux/volk vulkan-sdk-1.3.296.0)
vsb_dependency(vk_bootstrap charles-lunarg/vk-bootstrap v1.3.296)
vsb_dependency(vma GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator v3.2.1)
vsb_dependency(glm g-truc/glm 1.0.1)
vsb_dependency(imgui ocornut/imgui v1.91.9b-docking)
vsb_dependency(entt skypjack/entt v3.15.0)
vsb_dependency(imguizmo CedricGuillemet/ImGuizmo 1.9 SOURCE_SUBDIR no-cmake)
vsb_dependency(stb nothings/stb f0569113c93ad095470c54bf34a17b36646bbbb5)
vsb_dependency(tomlplusplus marzer/tomlplusplus v3.4.0 SOURCE_SUBDIR no-cmake)
vsb_dependency(spirv_reflect KhronosGroup/SPIRV-Reflect vulkan-sdk-1.4.309.0 SOURCE_SUBDIR no-cmake)
vsb_dependency(fastgltf spnda/fastgltf v0.8.0)
vsb_dependency(nlohmann_json nlohmann/json v3.12.0)
set(JSON_BuildTests OFF CACHE BOOL "Build nlohmann/json tests")
FetchContent_MakeAvailable(nlohmann_json)
function(vsb_fastgltf)
    set(BUILD_SHARED_LIBS OFF)
    set(FASTGLTF_ENABLE_TESTS OFF)
    set(FASTGLTF_ENABLE_EXAMPLES OFF)
    set(FASTGLTF_ENABLE_DOCS OFF)
    set(FASTGLTF_COMPILE_AS_CPP20 ON)
    FetchContent_MakeAvailable(fastgltf)
endfunction()
vsb_fastgltf()
set_property(TARGET fastgltf PROPERTY SYSTEM TRUE)
FetchContent_MakeAvailable(tomlplusplus spirv_reflect entt imguizmo)

add_library(vsb_reflect STATIC "${spirv_reflect_SOURCE_DIR}/spirv_reflect.c")
target_include_directories(vsb_reflect SYSTEM PUBLIC "${spirv_reflect_SOURCE_DIR}")
add_library(vsb_toml STATIC "${PROJECT_SOURCE_DIR}/src/sandbox/TomlImpl.cpp")
target_compile_definitions(vsb_toml PUBLIC TOML_HEADER_ONLY=0)
target_include_directories(vsb_toml SYSTEM PUBLIC "${tomlplusplus_SOURCE_DIR}/include")

set(SDL_SHARED OFF)
set(SDL_STATIC ON)
set(SDL_TEST_LIBRARY OFF)
set(VK_BOOTSTRAP_TEST OFF)
set(GLM_BUILD_LIBRARY OFF CACHE BOOL "Build the GLM binary library")
FetchContent_MakeAvailable(sdl volk vk_bootstrap vma glm imgui stb)

add_library(vsb_imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_vulkan.cpp)
target_include_directories(vsb_imgui SYSTEM PUBLIC "${imgui_SOURCE_DIR}")
target_compile_definitions(vsb_imgui PUBLIC IMGUI_IMPL_VULKAN_USE_VOLK)
target_link_libraries(vsb_imgui PUBLIC SDL3::SDL3 volk::volk)

add_library(vsb_imguizmo STATIC "${imguizmo_SOURCE_DIR}/src/ImGuizmo.cpp")
target_include_directories(vsb_imguizmo SYSTEM PUBLIC "${imguizmo_SOURCE_DIR}/src")
target_link_libraries(vsb_imguizmo PUBLIC vsb_imgui)

add_library(vsb_vma STATIC cmake/Vma.cpp)
target_include_directories(vsb_vma SYSTEM PUBLIC "${vma_SOURCE_DIR}/include")
target_compile_definitions(vsb_vma PUBLIC VMA_STATIC_VULKAN_FUNCTIONS=0 VMA_DYNAMIC_VULKAN_FUNCTIONS=1)
target_link_libraries(vsb_vma PUBLIC volk::volk)

add_library(vsb_png STATIC cmake/StbImageWrite.cpp)
target_include_directories(vsb_png SYSTEM PUBLIC "${stb_SOURCE_DIR}")

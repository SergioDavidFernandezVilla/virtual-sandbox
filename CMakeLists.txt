cmake_minimum_required(VERSION 3.24)
project(virtualSandbox LANGUAGES CXX)
enable_language(C)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Vulkan 1.3 REQUIRED)
find_package(Threads REQUIRED)
include(cmake/Dependencies.cmake)
include(cmake/ProjectTemplates.cmake)

find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_custom_target(sync_arch_skill ALL
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/sync_arch_skill.py"
        COMMENT "Synchronizing the architecture skill"
        VERBATIM)
endif()

add_library(vsb_project STATIC
    src/editor/ProjectManager.cpp src/editor/AssetOps.cpp src/editor/ProjectSkillSync.cpp)
if(TARGET sync_arch_skill)
    add_dependencies(vsb_project sync_arch_skill)
endif()
target_include_directories(vsb_project PUBLIC src PRIVATE "${vsb_generated_dir}")
target_link_libraries(vsb_project PRIVATE vsb_toml)

add_library(vsb_scene STATIC src/core/Camera.cpp src/scene/Scene.cpp src/scene/SceneTransform.cpp
    src/scene/CommandBus.cpp src/scene/SceneSerializer.cpp src/scene/SceneSave.cpp)
target_include_directories(vsb_scene PUBLIC src)
target_compile_definitions(vsb_scene PUBLIC GLM_FORCE_DEPTH_ZERO_TO_ONE GLM_FORCE_RADIANS)
target_link_libraries(vsb_scene PUBLIC glm::glm PRIVATE EnTT::EnTT vsb_toml)

include(CTest)
if(BUILD_TESTING)
    add_executable(virtualSandbox_scene_tests tests/scene_tests.cpp)
    target_link_libraries(virtualSandbox_scene_tests PRIVATE vsb_scene)
    add_test(NAME virtualSandbox_scene_tests COMMAND virtualSandbox_scene_tests)
    add_executable(virtualSandbox_editor_tests tests/editor_tests.cpp)
    target_link_libraries(virtualSandbox_editor_tests PRIVATE vsb_project)
    add_test(NAME virtualSandbox_editor_tests COMMAND virtualSandbox_editor_tests)
endif()

add_library(vsb_stb_image STATIC src/sandbox/StbImageImpl.cpp)
target_link_libraries(vsb_stb_image PRIVATE vsb_png)

add_executable(virtualSandbox
    src/main.cpp src/core/CliOptions.cpp src/core/Report.cpp src/core/LogBuffer.cpp
    src/editor/ProjectPaths.cpp src/editor/EditorApp.cpp src/editor/ProjectHubPanel.cpp
    src/editor/EditorWorkspace.cpp src/editor/ViewportPanel.cpp src/editor/ContentBrowserPanel.cpp
    src/editor/InspectorPanel.cpp src/editor/EntityInspector.cpp src/editor/HierarchyPanel.cpp
    src/editor/ViewportGizmo.cpp src/editor/ConsolePanel.cpp
    src/rhi/VulkanContext.cpp src/rhi/Swapchain.cpp src/rhi/Engine.cpp
    src/rhi/ImageUtils.cpp src/rhi/Frame.cpp src/rhi/ImGuiLayer.cpp
    src/sandbox/Manifest.cpp src/sandbox/ShaderCompiler.cpp
    src/sandbox/ShaderReflection.cpp src/sandbox/FileWatcher.cpp src/sandbox/Experiment.cpp
    src/sandbox/SandboxRuntime.cpp src/sandbox/SceneGpu.cpp src/sandbox/ExperimentPass.cpp src/sandbox/PassBindings.cpp
    src/sandbox/ManifestResources.cpp src/sandbox/PassDescriptors.cpp
    src/sandbox/CameraControls.cpp src/sandbox/GpuResources.cpp src/sandbox/GraphicsPipeline.cpp
    src/sandbox/MeshLoader.cpp src/sandbox/MeshUpload.cpp src/rhi/GpuProfiler.cpp
    src/rhi/FrameRenderer.cpp src/rhi/EngineControl.cpp
    src/control/ControlQueue.cpp src/control/McpServer.cpp src/control/McpTools.cpp src/control/McpScene.cpp
    src/control/StdioTransport.cpp src/control/McpHandler.cpp src/control/LocalSocket.cpp
    src/control/TcpBridge.cpp src/control/TcpControlServer.cpp
    src/sandbox/AssetUpload.cpp src/sandbox/TextureLoader.cpp src/sandbox/AssetBindings.cpp)
target_include_directories(virtualSandbox PRIVATE src)
target_compile_definitions(virtualSandbox PRIVATE VK_NO_PROTOTYPES
    GLM_FORCE_DEPTH_ZERO_TO_ONE GLM_FORCE_RADIANS
    VSB_EXPERIMENTS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/experiments")
target_link_libraries(virtualSandbox PRIVATE vsb_project vsb_scene vsb_imguizmo SDL3::SDL3 volk::volk
    vk-bootstrap::vk-bootstrap vsb_vma glm::glm vsb_imgui vsb_png vsb_stb_image vsb_reflect vsb_toml
    fastgltf::fastgltf nlohmann_json::nlohmann_json Threads::Threads)
if(WIN32)
    target_link_libraries(virtualSandbox PRIVATE ws2_32)
endif()
if(MINGW)
    target_link_options(virtualSandbox PRIVATE -municode)
endif()
if(MSVC)
    target_compile_options(virtualSandbox PRIVATE /W4)
    target_compile_options(vsb_project PRIVATE /W4)
    target_compile_options(vsb_scene PRIVATE /W4)
else()
    target_compile_options(virtualSandbox PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(vsb_project PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(vsb_scene PRIVATE -Wall -Wextra -Wpedantic)
endif()

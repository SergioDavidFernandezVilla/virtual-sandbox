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

add_library(vsb_watcher STATIC src/sandbox/FileWatcher.cpp src/sandbox/ShaderDependencies.cpp)
target_include_directories(vsb_watcher PUBLIC src)
add_library(vsb_project STATIC
    src/editor/AssetIndex.cpp src/editor/AssetValidation.cpp
    src/editor/ProjectManager.cpp src/editor/AssetOps.cpp src/editor/ProjectSkillSync.cpp)
if(TARGET sync_arch_skill)
    add_dependencies(vsb_project sync_arch_skill)
endif()
target_include_directories(vsb_project PUBLIC src PRIVATE "${vsb_generated_dir}")
target_link_libraries(vsb_project PRIVATE vsb_watcher vsb_toml nlohmann_json::nlohmann_json Threads::Threads)

add_library(vsb_scene STATIC src/core/Camera.cpp src/scene/Scene.cpp
    src/scene/PlaySession.cpp src/scene/SceneOps.cpp src/scene/ViewportMath.cpp src/scene/SceneTransform.cpp
    src/scene/CommandBus.cpp src/scene/SceneSerializer.cpp src/scene/SceneSave.cpp)
target_include_directories(vsb_scene PUBLIC src)
target_compile_definitions(vsb_scene PUBLIC GLM_FORCE_DEPTH_ZERO_TO_ONE GLM_FORCE_RADIANS)
target_link_libraries(vsb_scene PUBLIC glm::glm PRIVATE EnTT::EnTT vsb_toml)

add_library(vsb_batch_2d STATIC src/sandbox/BatchRenderer2D.cpp)
target_link_libraries(vsb_batch_2d PUBLIC vsb_scene)

include(CTest)
if(BUILD_TESTING)
    add_executable(virtualSandbox_viewport_tests tests/viewport_native_tests.cpp
        src/editor/Gizmo.cpp src/editor/GizmoDraw.cpp src/sandbox/RenderGraphBarriers.cpp)
    target_link_libraries(virtualSandbox_viewport_tests PRIVATE vsb_scene)
    foreach(case picking handles gestures depth)
        add_test(NAME virtualSandbox_viewport_${case} COMMAND virtualSandbox_viewport_tests ${case})
    endforeach()
    add_executable(virtualSandbox_ui_cli_tests tests/ui_cli_tests.cpp src/core/CliOptions.cpp
        src/control/LocalSocket.cpp)
    target_include_directories(virtualSandbox_ui_cli_tests PRIVATE src)
    if(WIN32)
        target_link_libraries(virtualSandbox_ui_cli_tests PRIVATE ws2_32)
    endif()
    add_test(NAME virtualSandbox_ui_cli_tests COMMAND virtualSandbox_ui_cli_tests)

    foreach(case IN ITEMS hierarchy viewport_math play_session editor_layout)
        add_executable(virtualSandbox_${case}_tests tests/${case}_tests.cpp)
        target_link_libraries(virtualSandbox_${case}_tests PRIVATE vsb_scene)
        add_test(NAME virtualSandbox_${case}_tests COMMAND virtualSandbox_${case}_tests)
    endforeach()
    target_link_libraries(virtualSandbox_hierarchy_tests PRIVATE vsb_batch_2d)
    add_executable(virtualSandbox_scene_tests tests/scene_tests.cpp)
    target_link_libraries(virtualSandbox_scene_tests PRIVATE vsb_scene)
    add_test(NAME virtualSandbox_scene_tests COMMAND virtualSandbox_scene_tests)
    add_executable(virtualSandbox_editor_tests tests/editor_tests.cpp)
    target_link_libraries(virtualSandbox_editor_tests PRIVATE vsb_project)
    add_test(NAME virtualSandbox_editor_tests COMMAND virtualSandbox_editor_tests)
endif()

add_library(vsb_stb_image STATIC src/sandbox/StbImageImpl.cpp)
target_link_libraries(vsb_stb_image PRIVATE vsb_png)

add_library(vsb_render_graph STATIC src/editor/TargetSelection.cpp src/sandbox/RenderGraph.cpp src/sandbox/RenderGraphBarriers.cpp)
target_include_directories(vsb_render_graph PUBLIC src)

add_library(vsb_manifest STATIC src/sandbox/NeuralSurface.cpp src/sandbox/NeuralModel.cpp src/sandbox/Manifest.cpp src/sandbox/ManifestResources.cpp src/sandbox/ManifestGraph.cpp)
target_include_directories(vsb_manifest PUBLIC src)
target_link_libraries(vsb_manifest PUBLIC vsb_scene vsb_render_graph PRIVATE vsb_toml)
if(BUILD_TESTING)
    add_executable(virtualSandbox_surface_tests tests/neural_surface_tests.cpp)
    target_link_libraries(virtualSandbox_surface_tests PRIVATE vsb_manifest)
    add_test(NAME virtualSandbox_surface_tests COMMAND virtualSandbox_surface_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/experiments/neural_pbr_showcase")
endif()

add_library(vsb_telemetry STATIC src/core/Telemetry.cpp src/core/GpuTimings.cpp src/core/TelemetryModel.cpp
    src/core/TelemetryStats.cpp src/core/ProcessMetrics.cpp)
target_link_libraries(vsb_telemetry PUBLIC vsb_scene nlohmann_json::nlohmann_json Threads::Threads)
if(WIN32)
    target_link_libraries(vsb_telemetry PRIVATE psapi)
endif()

add_library(vsb_mcp STATIC src/control/RenderJobs.cpp src/control/ControlQueue.cpp
    src/control/McpHandler.cpp src/control/McpTools.cpp src/control/McpReplies.cpp
    src/control/McpRevisions.cpp src/control/McpScene.cpp)
target_link_libraries(vsb_mcp PUBLIC vsb_telemetry)

add_library(vsb_experiment STATIC
    src/core/Report.cpp src/core/LogBuffer.cpp
    src/rhi/VulkanContext.cpp src/rhi/ImageUtils.cpp src/rhi/Frame.cpp src/rhi/GpuProfiler.cpp src/rhi/RenderGraphExecutor.cpp src/rhi/NeuralReadback.cpp
    src/sandbox/ShaderCompiler.cpp src/sandbox/SpriteAssets.cpp src/sandbox/ShaderReflection.cpp
    src/sandbox/Experiment.cpp src/sandbox/ModelExport.cpp src/sandbox/SandboxRuntime.cpp src/sandbox/SandboxPlayback.cpp
    src/sandbox/EnvironmentMaps.cpp src/sandbox/MaterialBindings.cpp src/sandbox/SceneGpu.cpp src/sandbox/SurfaceBuffers.cpp src/sandbox/SurfacePass.cpp src/sandbox/ExperimentPass.cpp src/sandbox/PassBindings.cpp
    src/sandbox/PassDescriptors.cpp src/sandbox/GpuResources.cpp src/sandbox/Render2DPass.cpp
    src/sandbox/GraphicsPipeline.cpp src/sandbox/GltfMaterials.cpp src/sandbox/NeuralSamples.cpp src/sandbox/MeshLoader.cpp src/sandbox/MeshUpload.cpp
    src/sandbox/AssetUpload.cpp src/sandbox/TextureLoader.cpp src/sandbox/AssetBindings.cpp)
target_compile_definitions(vsb_experiment PUBLIC VK_NO_PROTOTYPES)
target_compile_definitions(vsb_experiment PRIVATE VSB_RENDER_2D_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/src/sandbox")
target_link_libraries(vsb_experiment PUBLIC vsb_watcher vsb_manifest volk::volk vsb_vma vsb_telemetry PRIVATE vsb_batch_2d SDL3::SDL3
    vk-bootstrap::vk-bootstrap vsb_png vsb_stb_image vsb_reflect fastgltf::fastgltf nlohmann_json::nlohmann_json)

add_library(vsb_rml_document STATIC
    src/editor/RmlForms.cpp src/editor/RmlPanels.cpp src/editor/RmlInspector.cpp src/editor/RmlGestures.cpp src/editor/RmlCharts.cpp
    src/editor/RmlDocument.cpp src/editor/RmlInput.cpp src/editor/RmlInterfaces.cpp)
set_target_properties(vsb_rml_document PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(vsb_rml_document PUBLIC src)
target_link_libraries(vsb_rml_document PUBLIC RmlUi::Core SDL3::Headers)
add_library(vsb_rmlui MODULE src/editor/RmlModule.cpp)
set_target_properties(vsb_rmlui PROPERTIES PREFIX "")
target_link_libraries(vsb_rmlui PRIVATE vsb_rml_document)

add_executable(virtualSandbox
    src/main.cpp src/core/CliOptions.cpp
    src/editor/ProjectPaths.cpp
    src/rhi/Swapchain.cpp src/rhi/Engine.cpp src/rhi/Thumbnails.cpp
    src/rhi/FrameRenderer.cpp src/rhi/EngineControl.cpp src/rhi/EngineJobs.cpp src/rhi/EngineGraph.cpp
    src/editor/EditorServices.cpp src/editor/RmlFiles.cpp src/editor/RmlOperations.cpp
    src/editor/RmlBindings.cpp src/editor/RmlWorkspace.cpp src/editor/RmlEditor.cpp src/editor/RmlInspection.cpp
    src/rhi/RmlOverlay.cpp src/editor/RmlViewport.cpp src/editor/Gizmo.cpp src/editor/GizmoDraw.cpp
    src/rhi/EditorWindow.cpp src/rhi/RmlVulkanRenderInterface.cpp src/rhi/RmlVulkanResources.cpp
    src/control/McpServer.cpp src/control/StdioTransport.cpp src/control/LocalSocket.cpp
    src/control/TcpBridge.cpp src/control/TcpControlServer.cpp)
target_include_directories(virtualSandbox PRIVATE src)
add_dependencies(virtualSandbox vsb_rmlui)
find_program(VSB_GLSLC glslc HINTS "$ENV{VULKAN_SDK}/Bin" REQUIRED)
set(overlay_dir "${CMAKE_CURRENT_BINARY_DIR}/overlays")
foreach(shader overlay.vert copy.frag grid.frag mask.vert mask.frag outline.frag handles.vert handles.frag)
    set(source "${CMAKE_CURRENT_SOURCE_DIR}/src/rhi/${shader}")
    set(output "${overlay_dir}/${shader}.spv")
    add_custom_command(OUTPUT "${output}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${overlay_dir}"
        COMMAND "${VSB_GLSLC}" --target-env=vulkan1.3 --target-spv=spv1.5 "${source}" -o "${output}"
        DEPENDS "${source}" VERBATIM)
    target_sources(virtualSandbox PRIVATE "${output}")
endforeach()
target_compile_definitions(virtualSandbox PRIVATE VSB_OVERLAY_DIR="${overlay_dir}")
target_compile_definitions(virtualSandbox PRIVATE VSB_EXPERIMENTS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/experiments"
    VSB_VIEWPORT_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/src/rhi"
    VSB_RML_ASSET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets/ui/rml"
    VSB_RML_MODULE="$<TARGET_FILE_NAME:vsb_rmlui>")
target_link_libraries(virtualSandbox PRIVATE vsb_png vsb_project vsb_experiment vsb_mcp SDL3::SDL3
    vk-bootstrap::vk-bootstrap nlohmann_json::nlohmann_json Threads::Threads)
if(WIN32)
    target_link_libraries(virtualSandbox PRIVATE ws2_32 dwmapi)
endif()
if(MINGW)
    target_link_options(virtualSandbox PRIVATE -municode)
endif()
foreach(target virtualSandbox vsb_watcher vsb_scene vsb_project vsb_manifest vsb_experiment vsb_mcp vsb_telemetry vsb_render_graph vsb_batch_2d vsb_rml_document vsb_rmlui)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endforeach()

if(BUILD_TESTING)
    add_executable(virtualSandbox_rml_controls_tests tests/rml_controls_tests.cpp src/core/LogBuffer.cpp)
    target_link_libraries(virtualSandbox_rml_controls_tests PRIVATE vsb_scene vsb_project)
    foreach(case gesture colors assets)
        add_test(NAME virtualSandbox_rml_${case} COMMAND virtualSandbox_rml_controls_tests ${case})
    endforeach()
    add_executable(virtualSandbox_workflow_tests tests/workflow_tests.cpp)
    target_link_libraries(virtualSandbox_workflow_tests PRIVATE vsb_scene vsb_project)
    foreach(case leave hub hierarchy)
        add_test(NAME virtualSandbox_workflow_${case} COMMAND virtualSandbox_workflow_tests ${case})
    endforeach()
    add_test(NAME virtualSandbox_workflow_dom COMMAND virtualSandbox_rml_tests workflow "${CMAKE_CURRENT_SOURCE_DIR}/assets/ui/rml")
    add_executable(virtualSandbox_rml_tests tests/rml_tests.cpp)
    target_link_libraries(virtualSandbox_rml_tests PRIVATE vsb_rml_document)
    add_test(NAME virtualSandbox_rml_layout COMMAND virtualSandbox_rml_tests layout)
    add_test(NAME virtualSandbox_rml_dom COMMAND virtualSandbox_rml_tests "${CMAKE_CURRENT_SOURCE_DIR}/assets/ui/rml")

    foreach(check render_graph batch_renderer_2d asset_index component target_selection profiler editor_widgets thumbnail asset_scope)
        add_executable(virtualSandbox_${check}_tests tests/${check}_tests.cpp)
        add_test(NAME virtualSandbox_${check}_tests COMMAND virtualSandbox_${check}_tests)
    endforeach()
    foreach(check asset_index editor_widgets thumbnail asset_scope)
        target_link_libraries(virtualSandbox_${check}_tests PRIVATE vsb_project)
    endforeach()
    target_link_libraries(virtualSandbox_component_tests PRIVATE vsb_scene)
    target_link_libraries(virtualSandbox_target_selection_tests PRIVATE vsb_render_graph)
    target_link_libraries(virtualSandbox_profiler_tests PRIVATE vsb_mcp)
    target_link_libraries(virtualSandbox_render_graph_tests PRIVATE vsb_render_graph)
    target_link_libraries(virtualSandbox_batch_renderer_2d_tests PRIVATE vsb_batch_2d)

    foreach(check render_jobs mcp_replies telemetry)
        add_executable(virtualSandbox_${check}_tests tests/${check}_tests.cpp)
        target_link_libraries(virtualSandbox_${check}_tests PRIVATE vsb_mcp)
        add_test(NAME virtualSandbox_${check}_tests COMMAND virtualSandbox_${check}_tests)
    endforeach()

    add_executable(virtualSandbox_neural_tests tests/neural_tests.cpp)
    target_link_libraries(virtualSandbox_neural_tests PRIVATE vsb_manifest vsb_project vsb_telemetry)
    target_compile_definitions(virtualSandbox_neural_tests PRIVATE
        VSB_MODEL="${CMAKE_CURRENT_SOURCE_DIR}/tests/initial_v1.vsbnn")
    foreach(check format reference assets metrics v2)
        add_test(NAME virtualSandbox_neural_${check} COMMAND virtualSandbox_neural_tests ${check})
    endforeach()
    add_executable(virtualSandbox_surface_precision tests/surface_precision.cpp)
    target_link_libraries(virtualSandbox_surface_precision PRIVATE vsb_experiment)
    foreach(check fourier inference tracing)
        add_test(NAME virtualSandbox_surface_${check} COMMAND virtualSandbox_surface_precision
            ${check} "${CMAKE_CURRENT_SOURCE_DIR}")
    endforeach()
    add_executable(virtualSandbox_3d_reference tests/neural_3d_reference.cpp)
    target_link_libraries(virtualSandbox_3d_reference PRIVATE vsb_experiment)
    add_test(NAME virtualSandbox_3d_samples COMMAND virtualSandbox_3d_reference samples
        "${CMAKE_CURRENT_SOURCE_DIR}/experiments/gltf_viewer/cube.gltf")
    add_executable(virtualSandbox_gradient_reference tests/neural_reference.cpp)
    target_compile_features(virtualSandbox_gradient_reference PRIVATE cxx_std_20)
    if(Python3_Interpreter_FOUND)
        foreach(mode data combined steps precision)
            add_test(NAME virtualSandbox_3d_${mode} COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/neural_3d_smoke.py" "$<TARGET_FILE:virtualSandbox>" ${mode})
        endforeach()
        foreach(mode data combined layout)
            add_test(NAME virtualSandbox_neural_gpu_${mode} COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/neural_gpu.py" "$<TARGET_FILE:virtualSandbox>" ${mode})
        endforeach()
    endif()
    add_executable(virtualSandbox_pbr_tests tests/pbr_tests.cpp)
    target_link_libraries(virtualSandbox_pbr_tests PRIVATE vsb_manifest)
    add_test(NAME virtualSandbox_pbr_tests COMMAND virtualSandbox_pbr_tests)

    add_executable(virtualSandbox_manifest_tests tests/manifest_tests.cpp)
    target_link_libraries(virtualSandbox_manifest_tests PRIVATE vsb_manifest)
    add_test(NAME virtualSandbox_manifest_tests COMMAND virtualSandbox_manifest_tests)

    add_executable(virtualSandbox_shader_dependencies_tests tests/shader_dependencies_tests.cpp)
    target_link_libraries(virtualSandbox_shader_dependencies_tests PRIVATE vsb_experiment)
    add_test(NAME virtualSandbox_shader_dependencies_tests COMMAND virtualSandbox_shader_dependencies_tests)

    add_executable(virtualSandbox_hot_reload_tests tests/hot_reload_tests.cpp)
    target_link_libraries(virtualSandbox_hot_reload_tests PRIVATE vsb_experiment)
    add_test(NAME virtualSandbox_hot_reload_tests COMMAND virtualSandbox_hot_reload_tests)
    set_tests_properties(virtualSandbox_hot_reload_tests PROPERTIES TIMEOUT 30)

    if(Python3_Interpreter_FOUND)
        add_test(NAME virtualSandbox_mcp_jobs COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/mcp_jobs.py" $<TARGET_FILE:virtualSandbox>)
        set_tests_properties(virtualSandbox_mcp_jobs PROPERTIES TIMEOUT 60)
        add_test(NAME virtualSandbox_render_smoke COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/render_smoke.py" $<TARGET_FILE:virtualSandbox>)
        set_tests_properties(virtualSandbox_render_smoke PROPERTIES TIMEOUT 120)
    endif()
endif()

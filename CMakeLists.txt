cmake_minimum_required(VERSION 3.16)

# FM Engine — root build skeleton.
# Builds the engine core (header-first for now) and a small
# demo/smoke-test app that exercises the engine body.
project(FMEngine LANGUAGES CXX)
enable_testing()

# ---- Global compiler settings --------------------------------------------
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Default to a Release build when the user does not pick one.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# ---- Portable test instrumentation ----------------------------------------
# Most tests are built with ASan + UBSan (+ -Wall -Wextra) on GCC/Clang. Those
# flags are GNU-style only: MSVC rejects them and MinGW has no ASan runtime.
# fm_test_flags()/fm_test_link_sanitizers() apply them where supported and
# drop them elsewhere, so the same CMakeLists configures and builds with
# Visual Studio, MinGW, AppleClang and GCC. Linux/macOS behaviour unchanged.
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT MSVC)
    set(FM_GNU_LIKE_COMPILER ON)
else()
    set(FM_GNU_LIKE_COMPILER OFF)
endif()
if(FM_GNU_LIKE_COMPILER AND NOT WIN32)
    set(_fm_sanitizers_default ON)
else()
    set(_fm_sanitizers_default OFF)
endif()
option(FM_TEST_SANITIZERS "Build test executables with AddressSanitizer + UBSan" ${_fm_sanitizers_default})

function(fm_test_flags target)
    set(_flags "")
    foreach(_f IN LISTS ARGN)
        if(_f MATCHES "^-fsanitize" OR _f STREQUAL "-fno-omit-frame-pointer")
            if(FM_GNU_LIKE_COMPILER AND (FM_TEST_SANITIZERS OR FM_ASAN))
                list(APPEND _flags ${_f})
            endif()
        elseif(FM_GNU_LIKE_COMPILER)
            list(APPEND _flags ${_f})
        endif()
    endforeach()
    if(_flags)
        target_compile_options(${target} PRIVATE ${_flags})
    endif()
endfunction()

function(fm_test_link_sanitizers target)
    if(FM_GNU_LIKE_COMPILER AND (FM_TEST_SANITIZERS OR FM_ASAN))
        target_link_options(${target} PRIVATE -fsanitize=address,undefined)
    endif()
endfunction()

# MSVC: UTF-8 sources, large translation units, standard-conforming
# __cplusplus, and no min/max macros from <windows.h>.
if(MSVC)
    add_compile_options(/utf-8 /bigobj /permissive- /Zc:__cplusplus /EHsc)
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN _USE_MATH_DEFINES _CRT_SECURE_NO_WARNINGS)
endif()

# ---- Engine core (header-first library) ----------------------------------
# Exposes the engine include roots to anything that links against it.
# engine/core is deliberately NOT a search root: it contains Math.h, Assert.h,
# Memory.h and Time.h, which on case-insensitive filesystems (Windows, macOS)
# shadow the C headers <math.h>/<assert.h>/<memory.h>/<time.h> that <cmath> etc.
# include. Use "core/X.h" instead.
# Later modules (platform, ecs, physics, rhi) plug in here as real libraries.
add_library(FMEngineCore INTERFACE)
target_include_directories(FMEngineCore INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/engine
    ${CMAKE_CURRENT_SOURCE_DIR}/engine/platform
    ${CMAKE_CURRENT_SOURCE_DIR}/engine/ecs
    ${CMAKE_CURRENT_SOURCE_DIR}/engine/physics
    ${CMAKE_CURRENT_SOURCE_DIR}/engine/audio
    ${CMAKE_CURRENT_SOURCE_DIR}/engine/rhi
    ${CMAKE_CURRENT_SOURCE_DIR}/engine/rhi/webgpu
    ${CMAKE_CURRENT_SOURCE_DIR}/engine/scripting
    ${CMAKE_CURRENT_SOURCE_DIR}/shared
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/webgpu-headers
)

# ---- WebGPU backend (RHI implementation) --------------------------------
# Compiles the RHI backend against the WebGPU C headers. Link this
# library into apps/tests that use the WebGPU backend; the abstract RHI
# stays dependency-free on its own.
add_library(FMEngineWebGPU STATIC
    engine/rhi/webgpu/WebGPUBackend.cpp
)
target_link_libraries(FMEngineWebGPU PUBLIC FMEngineCore)
target_compile_definitions(FMEngineWebGPU PUBLIC FM_ENABLE_WEBGPU)

# ---- OpenGL backend (RHI implementation) --------------------------------
# Compiles the RHI backend against the OpenGL headers. OpenGL is the most
# portable desktop API (Windows, Linux, macOS). Enable with
# -DFM_ENABLE_OPENGL=ON; CMake locates the OpenGL library automatically.
option(FM_ENABLE_OPENGL "Build the OpenGL backend" OFF)
if(FM_ENABLE_OPENGL)
    find_package(OpenGL REQUIRED)
    add_library(FMEngineOpenGL STATIC
        engine/rhi/opengl/OpenGLBackend.cpp)
    target_link_libraries(FMEngineOpenGL PUBLIC FMEngineCore OpenGL::GL)
    target_compile_definitions(FMEngineOpenGL PUBLIC FM_ENABLE_OPENGL)
endif()

# ---- Vulkan backend (RHI implementation) --------------------------------
# Compiles the RHI backend against the Vulkan SDK headers (Windows, Linux,
# Android). Enable with -DFM_ENABLE_VULKAN=ON; CMake locates the Vulkan
# SDK automatically.
option(FM_ENABLE_VULKAN "Build the Vulkan backend" OFF)
if(FM_ENABLE_VULKAN)
    find_package(Vulkan REQUIRED)
    add_library(FMEngineVulkan STATIC
        engine/rhi/vulkan/VulkanBackend.cpp)
    target_link_libraries(FMEngineVulkan PUBLIC FMEngineCore Vulkan::Vulkan)
    target_compile_definitions(FMEngineVulkan PUBLIC FM_ENABLE_VULKAN)
endif()

# ---- Demo / smoke-test application --------------------------------------
add_executable(fm_engine_demo main.cpp)
target_link_libraries(fm_engine_demo PRIVATE FMEngineCore)

# Godot-style Engine singleton + EngineLoop time scale / physics knobs.
add_executable(engine_test tests/engine_test.cpp)
target_link_libraries(engine_test PRIVATE FMEngineCore)

# Cross-engine comparative scan implementations:
#   P0 — RenderDoc (FIFE), VideoPlayer (FIFE), CompositorPipeline (Ogre),
#        WebGPU-to-Wasm opt-in (PlayCanvas pattern; wired in build-wasm.sh)
#   P1 — LuaBridge (Carimbo/Defold), ParallelScheduler (Bevy),
#        TypedSerializer (Esoterica), ImportPipeline (Godot/Defold)
#   P2 — BulletBackend (Ogre/Cocos pattern), Skeleton + SkeletalAnimationPlayer
#        (Defold/Cocos2d-x), ToolFramework (Esoterica)
add_executable(renderdoc_video_test tests/renderdoc_video_test.cpp)
target_link_libraries(renderdoc_video_test PRIVATE FMEngineCore)

add_executable(compositor_test tests/compositor_test.cpp)
target_link_libraries(compositor_test PRIVATE FMEngineCore)

add_executable(parallel_scheduler_test tests/parallel_scheduler_test.cpp)
target_link_libraries(parallel_scheduler_test PRIVATE FMEngineCore)

add_executable(serializer_import_test tests/serializer_import_test.cpp)
target_link_libraries(serializer_import_test PRIVATE FMEngineCore)

add_executable(lua_bullet_stub_test tests/lua_bullet_stub_test.cpp)
target_link_libraries(lua_bullet_stub_test PRIVATE FMEngineCore)

add_executable(skeletal_tool_test tests/skeletal_tool_test.cpp)
target_link_libraries(skeletal_tool_test PRIVATE FMEngineCore)

# ---- Leak / memory-safety regression test --------------------------------
# Build with AddressSanitizer + UBSan to catch leaks and memory errors in
# every subsystem's create/destroy path. Enable with -DFM_ASAN=ON.
#   cmake -B build -DFM_ASAN=ON && cmake --build build
#   ASAN_OPTIONS=detect_leaks=1 ./build/leak_stress_test
option(FM_ASAN "Build tests with AddressSanitizer + UBSan" OFF)

add_executable(leak_stress_test tests/leak_stress_test.cpp)
target_link_libraries(leak_stress_test PRIVATE FMEngineCore)

# Full subsystem audit: exercises every phase (core, ECS, physics, audio,
# platform) and should be built with ASan to catch leaks/UB.
add_executable(full_audit_test tests/full_audit_test.cpp)
target_link_libraries(full_audit_test PRIVATE FMEngineCore)

# FM Native / FM Script / FM Flow tests (Step 22 scripting layer).
add_executable(native_test tests/native_test.cpp)
target_link_libraries(native_test PRIVATE FMEngineCore)

add_executable(script_test tests/script_test.cpp)
target_link_libraries(script_test PRIVATE FMEngineCore)

add_executable(flow_test tests/flow_test.cpp)
target_link_libraries(flow_test PRIVATE FMEngineCore)

# PBR materials + G-buffer (deferred rendering) tests (Step 18b).
# Uses fm::nullrhi::NullBackend, defined in NullBackend.cpp (A-13 link fix).
add_executable(pbr_gbuffer_test tests/pbr_gbuffer_test.cpp
               engine/rhi/null/NullBackend.cpp
               engine/rhi/BackendFactory.cpp)
target_link_libraries(pbr_gbuffer_test PRIVATE FMEngineCore)
add_test(NAME pbr_gbuffer_test COMMAND pbr_gbuffer_test WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})

# Material Maker slice 1: material nodes, CPU bake, WGSL emission.
add_executable(material_graph_test tests/material_graph_test.cpp
               engine/rhi/null/NullBackend.cpp
               engine/rhi/BackendFactory.cpp)
target_link_libraries(material_graph_test PRIVATE FMEngineCore)

# Material Maker slice 2: Material Inspector + AssetManager material export.
add_executable(material_inspector_test tests/material_inspector_test.cpp
               engine/rhi/null/NullBackend.cpp
               engine/rhi/BackendFactory.cpp)
target_link_libraries(material_inspector_test PRIVATE FMEngineCore)

# Step 18g: Node groups — reusable sub-graphs as single nodes.
add_executable(flow_groups_test tests/flow_groups_test.cpp
               engine/rhi/null/NullBackend.cpp
               engine/rhi/BackendFactory.cpp)
target_link_libraries(flow_groups_test PRIVATE FMEngineCore)

# Step 18h: Custom / Script nodes.
add_executable(script_node_test tests/script_node_test.cpp
               engine/rhi/null/NullBackend.cpp
               engine/rhi/BackendFactory.cpp)
target_link_libraries(script_node_test PRIVATE FMEngineCore)

# Step 18c: Post-processing pass chain.
add_executable(post_processing_test tests/post_processing_test.cpp
               engine/rhi/null/NullBackend.cpp
               engine/rhi/BackendFactory.cpp)
target_link_libraries(post_processing_test PRIVATE FMEngineCore)

# Step 18d/18e: Culling + LOD + Asset/World streaming.
add_executable(culling_streaming_test tests/culling_streaming_test.cpp)
target_link_libraries(culling_streaming_test PRIVATE FMEngineCore)

# Step 18j: Camera system.
add_executable(camera_test tests/camera_test.cpp)
target_link_libraries(camera_test PRIVATE FMEngineCore)

# Step 18l: Instanced rendering.
add_executable(instanced_renderer_test tests/instanced_renderer_test.cpp
               engine/rhi/null/NullBackend.cpp
               engine/rhi/BackendFactory.cpp)
target_link_libraries(instanced_renderer_test PRIVATE FMEngineCore)

# Step 18s: FERNITE virtualized geometry (Nanite-style).
add_executable(fernite_test tests/fernite_test.cpp
               engine/rendering/Fernite.cpp
               engine/rhi/null/NullBackend.cpp
               engine/rhi/BackendFactory.cpp)
target_link_libraries(fernite_test PRIVATE FMEngineCore)

# Step 18k: Skeletal animation + animation pipeline.
add_executable(animation_test tests/animation_test.cpp
               engine/animation/AnimationClip.cpp
               engine/rhi/null/NullBackend.cpp
               engine/rhi/BackendFactory.cpp)
target_link_libraries(animation_test PRIVATE FMEngineCore)

# Step 18m: 2D / sprite rendering — orthographic 2D pipeline + atlas.
add_executable(sprite2d_test tests/sprite2d_test.cpp
               engine/rendering/SpriteRenderer2D.cpp
               engine/rhi/null/NullBackend.cpp
               engine/rhi/BackendFactory.cpp)
target_link_libraries(sprite2d_test PRIVATE FMEngineCore)

# Step 18n: Terrain rendering — heightfield terrain + LOD.
add_executable(terrain_test tests/terrain_test.cpp
               engine/rhi/null/NullBackend.cpp
               engine/rhi/BackendFactory.cpp)
target_link_libraries(terrain_test PRIVATE FMEngineCore)

# Step 18t: Shadow mapping — directional-light depth map + PCF.
add_executable(shadow_test tests/shadow_test.cpp
               engine/rhi/null/NullBackend.cpp
               engine/rhi/BackendFactory.cpp)
target_link_libraries(shadow_test PRIVATE FMEngineCore)

# Step 18u: Particle system — CPU simulation + instanced render.
add_executable(particle_test tests/particle_test.cpp
               engine/rhi/null/NullBackend.cpp
               engine/rhi/BackendFactory.cpp)
target_link_libraries(particle_test PRIVATE FMEngineCore)

# Step 18v: Animation blending — crossfade / additive layering.
add_executable(anim_blend_test tests/anim_blend_test.cpp
               engine/animation/AnimationClip.cpp
               engine/rhi/null/NullBackend.cpp
               engine/rhi/BackendFactory.cpp)
target_link_libraries(anim_blend_test PRIVATE FMEngineCore)

# Step 18o: Compute shaders — GPU compute pipeline over the RHI.
add_executable(compute_test tests/compute_test.cpp
               engine/rhi/null/NullBackend.cpp
               engine/rhi/BackendFactory.cpp)
target_link_libraries(compute_test PRIVATE FMEngineCore)

# Step 18p: Image-based lighting — environment, irradiance, reflections.
add_executable(ibl_test tests/ibl_test.cpp
               engine/rhi/null/NullBackend.cpp
               engine/rhi/BackendFactory.cpp)
target_link_libraries(ibl_test PRIVATE FMEngineCore)

# Step 19a: 2D physics engine (ported from Godot's godot_physics_2d).
add_executable(physics2d_test tests/physics2d_test.cpp)
target_link_libraries(physics2d_test PRIVATE FMEngineCore)

# Godot port: Tween, Camera2D, Area2D, Image, InputMap, 3D colliders.
add_executable(godot_port_test tests/godot_port_test.cpp)
target_link_libraries(godot_port_test PRIVATE FMEngineCore)

# Open-source ports: ImageLoader (stb_image), JSON (nlohmann/json).
add_executable(opensource_port_test tests/opensource_port_test.cpp)
target_link_libraries(opensource_port_test PRIVATE FMEngineCore)

# AudioCodecs.cpp is the one TU compiling dr_mp3 / dr_flac / stb_vorbis (AudioDecoder.h).
add_executable(audio_gltf_port_test tests/audio_gltf_port_test.cpp engine/audio/AudioCodecs.cpp)
target_link_libraries(audio_gltf_port_test PRIVATE FMEngineCore)
fm_test_flags(audio_gltf_port_test -fsanitize=address,undefined -fno-omit-frame-pointer -g)
fm_test_link_sanitizers(audio_gltf_port_test)
add_test(NAME audio_gltf_port_test COMMAND audio_gltf_port_test WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})

# Open-source ports: EnTT ECS + Dear ImGui.
add_executable(ecs_imgui_port_test tests/ecs_imgui_port_test.cpp)
target_link_libraries(ecs_imgui_port_test PRIVATE FMEngineCore)

# Open-source ports: glm (math) + Cornflower (shader/material system).
add_executable(glm_cornflower_port_test tests/glm_cornflower_port_test.cpp)
target_link_libraries(glm_cornflower_port_test PRIVATE FMEngineCore)

# Open-source ports: magic_enum (enum reflection) + BS::thread_pool (thread pool).
add_executable(magic_enum_threadpool_port_test tests/magic_enum_threadpool_port_test.cpp)
target_link_libraries(magic_enum_threadpool_port_test PRIVATE FMEngineCore)

# Physics hardening: Cone collider + WeldJoint + ConeTwistJoint.
add_executable(physics_cone_joint_test tests/physics_cone_joint_test.cpp)
target_link_libraries(physics_cone_joint_test PRIVATE FMEngineCore)

# Scripting expansion: class/extends, switch, for loops.
add_executable(scripting_class_switch_for_test tests/scripting_class_switch_for_test.cpp)
target_link_libraries(scripting_class_switch_for_test PRIVATE FMEngineCore)

# Audio 3D spatialization: attenuation models, stereo pan, doppler, cones.
add_executable(audio_3d_spatialization_test tests/audio_3d_spatialization_test.cpp)
target_link_libraries(audio_3d_spatialization_test PRIVATE FMEngineCore)

# Audio 3D spatialization engine (Step 28g): disabled because engine/audio/Audio3D.h
# was replaced by the header-only AudioSystem (covered by audio_3d_spatialization_test).
# add_executable(audio_3d_engine_test tests/audio_3d_engine_test.cpp)
# target_link_libraries(audio_3d_engine_test PRIVATE FMEngineCore)
# target_sources(audio_3d_engine_test PRIVATE engine/audio/Audio3D.cpp)

# AI behavior tree & steering behaviors (Step 28h).
add_executable(behavior_tree_test tests/behavior_tree_test.cpp)
target_link_libraries(behavior_tree_test PRIVATE FMEngineCore)
target_sources(behavior_tree_test PRIVATE engine/ai/BehaviorTree.cpp)

# Navigation & pathfinding: NavGrid, NavMesh, A*, NavAgent.
add_executable(navigation_pathfinding_test tests/navigation_pathfinding_test.cpp)
target_link_libraries(navigation_pathfinding_test PRIVATE FMEngineCore)

# Reflection system: runtime type info, properties, enums, serialization.
add_executable(reflection_system_test tests/reflection_system_test.cpp)
target_link_libraries(reflection_system_test PRIVATE FMEngineCore)

# glTF animation loading: parse glTF animations, convert to AnimationClips.
add_executable(gltf_animation_test tests/gltf_animation_test.cpp)
target_link_libraries(gltf_animation_test PRIVATE FMEngineCore)

# Profiling system: frame timing, scoped regions, memory/GPU budgets.
add_executable(profiling_system_test tests/profiling_system_test.cpp)
target_link_libraries(profiling_system_test PRIVATE FMEngineCore)

# Prefab serialization: full prefab round-trip (save/load/instantiate).
add_executable(prefab_serialization_test tests/prefab_serialization_test.cpp)
target_link_libraries(prefab_serialization_test PRIVATE FMEngineCore)

# Editor gizmos & viewport picking: transform gizmos, ray picking.
add_executable(editor_gizmo_picking_test tests/editor_gizmo_picking_test.cpp)
target_link_libraries(editor_gizmo_picking_test PRIVATE FMEngineCore)
# PNG/GLTF loading: image and model asset loading.
add_executable(png_gltf_loading_test tests/png_gltf_loading_test.cpp)
target_link_libraries(png_gltf_loading_test PRIVATE FMEngineCore)
# Material node extensions: ColorCurve, NormalFromHeight, DetailOcclusion.
add_executable(material_node_extensions_test tests/material_node_extensions_test.cpp)
target_link_libraries(material_node_extensions_test PRIVATE FMEngineCore)
# Material binding contract: multi-material binding safety.
add_executable(material_binding_contract_test tests/material_binding_contract_test.cpp)
target_link_libraries(material_binding_contract_test PRIVATE FMEngineCore)
# GPU bake path: thumbnail bake via WGSL compute shaders.
add_executable(gpu_bake_test tests/gpu_bake_test.cpp)
target_link_libraries(gpu_bake_test PRIVATE FMEngineCore)
# Test isolation hardening: timing/state isolation for flaky tests.
add_executable(test_isolation_test tests/test_isolation_test.cpp)
target_link_libraries(test_isolation_test PRIVATE FMEngineCore)
# Editor viewport: camera, grid, display, picking, gizmo, frame (Step 22).
add_executable(viewport_test tests/viewport_test.cpp)
target_link_libraries(viewport_test PRIVATE FMEngineCore)
# EditorSession viewport integration: renderViewport + commands (Step 22).
add_executable(studio_viewport_test tests/studio_viewport_test.cpp)
target_link_libraries(studio_viewport_test PRIVATE FMEngineCore)
# Editor panel rendering: Hierarchy/Scene/Asset panels via ImGui (Step 22).
add_executable(panel_render_test tests/panel_render_test.cpp)
target_link_libraries(panel_render_test PRIVATE FMEngineCore)
# Asset browser UI: drag-drop, preview, import pipeline (Step 26h).
add_executable(asset_browser_test tests/asset_browser_test.cpp)
target_link_libraries(asset_browser_test PRIVATE FMEngineCore)
# Texture resource manager: Texture/TextureManager over RHI (Step 27a).
add_executable(texture_test tests/texture_test.cpp engine/rhi/null/NullBackend.cpp engine/rhi/BackendFactory.cpp)
target_link_libraries(texture_test PRIVATE FMEngineCore)
# Extended lighting: SpotLight, AreaLight, extended uniforms (Step 27b).
add_executable(lighting_extended_test tests/lighting_extended_test.cpp)
target_link_libraries(lighting_extended_test PRIVATE FMEngineCore)
# InputManager: unified input with gamepad support (Step 27c).
add_executable(input_manager_test tests/input_manager_test.cpp)
target_link_libraries(input_manager_test PRIVATE FMEngineCore)
# SceneManager: scene lifecycle, transitions, save/load (Step 27d).
add_executable(scene_manager_test tests/scene_manager_test.cpp)
target_link_libraries(scene_manager_test PRIVATE FMEngineCore)
# Runtime UI system: in-game UI framework (Step 27e).
add_executable(runtime_ui_test tests/runtime_ui_test.cpp)
target_link_libraries(runtime_ui_test PRIVATE FMEngineCore)

# Event system: publish-subscribe event bus (Step 27f).
add_executable(event_system_test tests/event_system_test.cpp)
target_link_libraries(event_system_test PRIVATE FMEngineCore)

# Networking: transport abstraction for multiplayer (Step 27f).
add_executable(networking_test tests/networking_test.cpp)
target_link_libraries(networking_test PRIVATE FMEngineCore)

# Config/settings system (Step 27g).
add_executable(config_test tests/config_test.cpp)
target_link_libraries(config_test PRIVATE FMEngineCore)

# Save/game state system (Step 27g).
add_executable(save_system_test tests/save_system_test.cpp)
target_link_libraries(save_system_test PRIVATE FMEngineCore)

# Asset bundle system (Step 27h).
add_executable(asset_bundle_test tests/asset_bundle_test.cpp)
target_link_libraries(asset_bundle_test PRIVATE FMEngineCore)

# Fog system: atmospheric fog for rendering (Step 27i).
add_executable(fog_test tests/fog_test.cpp)
target_link_libraries(fog_test PRIVATE FMEngineCore)

# Audio mixer/bus system: hierarchical mixing (Step 27j).
add_executable(audio_mixer_test tests/audio_mixer_test.cpp)
target_link_libraries(audio_mixer_test PRIVATE FMEngineCore)
target_sources(audio_mixer_test PRIVATE engine/audio/AudioMixer.cpp)

# Animation state machine & blend trees (Step 27k).
add_executable(anim_state_machine_test tests/anim_state_machine_test.cpp)
target_link_libraries(anim_state_machine_test PRIVATE FMEngineCore)
target_sources(anim_state_machine_test PRIVATE engine/animation/AnimStateMachine.cpp)

# Input rebinder system (Step 27l).
add_executable(input_rebinder_test tests/input_rebinder_test.cpp)
target_link_libraries(input_rebinder_test PRIVATE FMEngineCore)
target_sources(input_rebinder_test PRIVATE engine/platform/InputRebinder.cpp)

# Sprite animation system (Step 27m).
add_executable(sprite_animation_test tests/sprite_animation_test.cpp)
target_link_libraries(sprite_animation_test PRIVATE FMEngineCore)
target_sources(sprite_animation_test PRIVATE engine/rendering/SpriteAnimation.cpp)

# Bezier curve system (Step 27n).
add_executable(bezier_curve_test tests/bezier_curve_test.cpp)
target_link_libraries(bezier_curve_test PRIVATE FMEngineCore)

# UI theme system (Step 27o).
add_executable(ui_theme_test tests/ui_theme_test.cpp)
target_link_libraries(ui_theme_test PRIVATE FMEngineCore)
target_sources(ui_theme_test PRIVATE engine/ui/UITheme.cpp)

# Object pool system (Step 27p).
add_executable(object_pool_test tests/object_pool_test.cpp)
target_link_libraries(object_pool_test PRIVATE FMEngineCore)

# Audio DSP system (Step 27q).
add_executable(audio_dsp_test tests/audio_dsp_test.cpp)
target_link_libraries(audio_dsp_test PRIVATE FMEngineCore)
target_sources(audio_dsp_test PRIVATE engine/audio/AudioDSP.cpp)

# Signal system (Step 27r).
add_executable(signal_system_test tests/signal_system_test.cpp)
target_link_libraries(signal_system_test PRIVATE FMEngineCore)

# Animation player system (Step 27s).
add_executable(animation_player_test tests/animation_player_test.cpp)
target_link_libraries(animation_player_test PRIVATE FMEngineCore)
target_sources(animation_player_test PRIVATE engine/animation/AnimationPlayer.cpp)

# Tilemap system (Step 27t).
add_executable(tilemap_test tests/tilemap_test.cpp)
target_link_libraries(tilemap_test PRIVATE FMEngineCore)
target_sources(tilemap_test PRIVATE engine/rendering/Tilemap.cpp)

# Sprite framesheet system (Step 27u).
add_executable(sprite_framesheet_test tests/sprite_framesheet_test.cpp)
target_link_libraries(sprite_framesheet_test PRIVATE FMEngineCore)
target_sources(sprite_framesheet_test PRIVATE engine/rendering/SpriteFramesheet.cpp engine/rendering/SpriteAnimation.cpp)
# Cross-platform backend bootstrap (selectBackend / createDefaultBackend).
add_executable(backend_bootstrap_test tests/backend_bootstrap_test.cpp
               engine/rhi/null/NullBackend.cpp
               engine/rhi/BackendFactory.cpp)
target_link_libraries(backend_bootstrap_test PRIVATE FMEngineCore)

# WebGPU backend structural test: validates the WGSL shader sources and
# class hierarchy from the header without a GPU (the wgpu* runtime is
# provided by the browser/Dawn at link time in a real app).
add_executable(webgpu_backend_test tests/webgpu_backend_test.cpp)
target_link_libraries(webgpu_backend_test PRIVATE FMEngineCore)

# Math helpers + noise library tests (Step 18f foundation).
add_executable(noise_math_test tests/noise_math_test.cpp)
target_link_libraries(noise_math_test PRIVATE FMEngineCore)

if(FM_ASAN)
    fm_test_flags(leak_stress_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_flags(full_audit_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_flags(native_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_flags(script_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_flags(flow_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_flags(pbr_gbuffer_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_flags(noise_math_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_flags(material_graph_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_flags(material_inspector_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_flags(flow_groups_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_flags(script_node_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_flags(post_processing_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_flags(culling_streaming_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_flags(camera_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_flags(instanced_renderer_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_flags(backend_bootstrap_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(leak_stress_test)
    fm_test_link_sanitizers(full_audit_test)
    fm_test_link_sanitizers(native_test)
    fm_test_link_sanitizers(script_test)
    fm_test_link_sanitizers(flow_test)
    fm_test_link_sanitizers(pbr_gbuffer_test)
    fm_test_link_sanitizers(noise_math_test)
    fm_test_link_sanitizers(material_graph_test)
    fm_test_link_sanitizers(material_inspector_test)
    fm_test_link_sanitizers(flow_groups_test)
    fm_test_link_sanitizers(script_node_test)
    fm_test_link_sanitizers(post_processing_test)
    fm_test_link_sanitizers(culling_streaming_test)
    fm_test_link_sanitizers(camera_test)
    fm_test_link_sanitizers(instanced_renderer_test)
    fm_test_link_sanitizers(fernite_test)
    fm_test_flags(fernite_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(backend_bootstrap_test)
    fm_test_link_sanitizers(animation_test)
    fm_test_flags(animation_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(sprite2d_test)
    fm_test_flags(sprite2d_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(terrain_test)
    fm_test_flags(terrain_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(shadow_test)
    fm_test_flags(shadow_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(particle_test)
    fm_test_flags(particle_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(anim_blend_test)
    fm_test_flags(anim_blend_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(compute_test)
    fm_test_flags(compute_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(ibl_test)
    fm_test_flags(ibl_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(physics2d_test)
    fm_test_flags(physics2d_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(godot_port_test)
    fm_test_flags(godot_port_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(opensource_port_test)
    fm_test_link_sanitizers(audio_gltf_port_test)
    fm_test_link_sanitizers(ecs_imgui_port_test)
    fm_test_link_sanitizers(glm_cornflower_port_test)
    fm_test_link_sanitizers(magic_enum_threadpool_port_test)
    fm_test_flags(magic_enum_threadpool_port_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(physics_cone_joint_test)
    fm_test_flags(physics_cone_joint_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(scripting_class_switch_for_test)
    fm_test_flags(scripting_class_switch_for_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(audio_3d_spatialization_test)
    fm_test_flags(audio_3d_spatialization_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(audio_3d_engine_test)
    fm_test_flags(audio_3d_engine_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(behavior_tree_test)
    fm_test_flags(behavior_tree_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(navigation_pathfinding_test)
    fm_test_flags(navigation_pathfinding_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(reflection_system_test)
    fm_test_flags(reflection_system_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(gltf_animation_test)
    fm_test_flags(gltf_animation_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(profiling_system_test)
    fm_test_flags(profiling_system_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(prefab_serialization_test)
    fm_test_flags(prefab_serialization_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(editor_gizmo_picking_test)
    fm_test_flags(editor_gizmo_picking_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(png_gltf_loading_test)
    fm_test_flags(png_gltf_loading_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(material_node_extensions_test)
    fm_test_flags(material_node_extensions_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(material_binding_contract_test)
    fm_test_flags(material_binding_contract_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(gpu_bake_test)
    fm_test_flags(gpu_bake_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(test_isolation_test)
    fm_test_flags(test_isolation_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(viewport_test)
    fm_test_flags(viewport_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(studio_viewport_test)
    fm_test_flags(studio_viewport_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(panel_render_test)
    fm_test_flags(panel_render_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(asset_browser_test)
    fm_test_flags(asset_browser_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(texture_test)
    fm_test_flags(texture_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(lighting_extended_test)
    fm_test_flags(lighting_extended_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(input_manager_test)
    fm_test_flags(input_manager_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(scene_manager_test)
    fm_test_flags(scene_manager_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(runtime_ui_test)
    fm_test_flags(runtime_ui_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(event_system_test)
    fm_test_flags(event_system_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(networking_test)
    fm_test_flags(networking_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(config_test)
    fm_test_flags(config_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(save_system_test)
    fm_test_flags(save_system_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(asset_bundle_test)
    fm_test_flags(asset_bundle_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(fog_test)
    fm_test_flags(fog_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(audio_mixer_test)
    fm_test_flags(audio_mixer_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(anim_state_machine_test)
    fm_test_flags(anim_state_machine_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(input_rebinder_test)
    fm_test_flags(input_rebinder_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(sprite_animation_test)
    fm_test_flags(sprite_animation_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(bezier_curve_test)
    fm_test_flags(bezier_curve_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(ui_theme_test)
    fm_test_flags(ui_theme_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(object_pool_test)
    fm_test_flags(object_pool_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(audio_dsp_test)
    fm_test_flags(audio_dsp_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(signal_system_test)
    fm_test_flags(signal_system_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(animation_player_test)
    fm_test_flags(animation_player_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(tilemap_test)
    fm_test_flags(tilemap_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(sprite_framesheet_test)
    fm_test_flags(sprite_framesheet_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(webgpu_backend_test)
    fm_test_flags(webgpu_backend_test -g -fsanitize=address,undefined -fno-omit-frame-pointer)
endif()

# Step 27v: 3D Constraints & Joints Test
add_executable(constraints3d_test tests/constraints3d_test.cpp)
target_link_libraries(constraints3d_test PRIVATE FMEngineCore)
fm_test_flags(constraints3d_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(constraints3d_test)

# Step 27w: TextServer Test
add_executable(text_server_test tests/text_server_test.cpp)
target_link_libraries(text_server_test PRIVATE FMEngineCore)
fm_test_flags(text_server_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(text_server_test)

# Step 27x: SubViewport Test
add_executable(subviewport_test tests/subviewport_test.cpp engine/rendering/SubViewport.cpp engine/rhi/null/NullBackend.cpp)
target_link_libraries(subviewport_test PRIVATE FMEngineCore)
target_include_directories(subviewport_test PRIVATE engine/rhi/null)
fm_test_flags(subviewport_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(subviewport_test)

# Step 27y: ProceduralSky Test
add_executable(procedural_sky_test tests/procedural_sky_test.cpp engine/rendering/ProceduralSky.cpp)
target_link_libraries(procedural_sky_test PRIVATE FMEngineCore)
fm_test_flags(procedural_sky_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(procedural_sky_test)

# Step 27z: AudioStreamPlayer Test
add_executable(audio_stream_player_test tests/audio_stream_player_test.cpp engine/audio/AudioMixer.cpp engine/audio/AudioDSP.cpp)
target_link_libraries(audio_stream_player_test PRIVATE FMEngineCore)
fm_test_flags(audio_stream_player_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(audio_stream_player_test)

# Step 28a: Cutscene Test
add_executable(cutscene_test tests/cutscene_test.cpp engine/animation/Cutscene.cpp engine/animation/AnimationPlayer.cpp)
target_link_libraries(cutscene_test PRIVATE FMEngineCore)
fm_test_flags(cutscene_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(cutscene_test)

# Step 28b: ClassDB Test
add_executable(classdb_test tests/classdb_test.cpp engine/scripting/ClassDB.cpp)
target_link_libraries(classdb_test PRIVATE FMEngineCore)
fm_test_flags(classdb_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(classdb_test)

# Step 28c: ScriptServer Test
add_executable(script_server_test tests/script_server_test.cpp engine/scripting/ScriptServer.cpp engine/scripting/ClassDB.cpp)
target_link_libraries(script_server_test PRIVATE FMEngineCore)
fm_test_flags(script_server_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(script_server_test)

# Step 28d: UI Controls Test
add_executable(ui_controls_test tests/ui_controls_test.cpp)
target_link_libraries(ui_controls_test PRIVATE FMEngineCore)
fm_test_flags(ui_controls_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(ui_controls_test)

# Step 28e: Tween Test
add_executable(tween_test tests/tween_test.cpp)
target_link_libraries(tween_test PRIVATE FMEngineCore)
fm_test_flags(tween_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(tween_test)

# Step 28f: Networking RPC & State Sync Test
add_executable(networking_rpc_test tests/networking_rpc_test.cpp engine/core/NetworkingRPC.cpp)
target_link_libraries(networking_rpc_test PRIVATE FMEngineCore)
fm_test_flags(networking_rpc_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(networking_rpc_test)

add_executable(vehicle_physics_test tests/vehicle_physics_test.cpp engine/physics/VehiclePhysics.cpp)
target_link_libraries(vehicle_physics_test PRIVATE FMEngineCore)
fm_test_flags(vehicle_physics_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(vehicle_physics_test)

add_executable(input_event_test tests/input_event_test.cpp)
target_link_libraries(input_event_test PRIVATE FMEngineCore)
fm_test_flags(input_event_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(input_event_test)

add_executable(navmesh3d_test tests/navmesh3d_test.cpp)
target_link_libraries(navmesh3d_test PRIVATE FMEngineCore)
fm_test_flags(navmesh3d_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(navmesh3d_test)

add_executable(inverse_kinematics_test tests/inverse_kinematics_test.cpp)
target_link_libraries(inverse_kinematics_test PRIVATE FMEngineCore)
fm_test_flags(inverse_kinematics_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(inverse_kinematics_test)

add_executable(lod_test tests/lod_test.cpp)
target_link_libraries(lod_test PRIVATE FMEngineCore)
fm_test_flags(lod_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(lod_test)

add_executable(decal_test tests/decal_test.cpp)
target_link_libraries(decal_test PRIVATE FMEngineCore)
fm_test_flags(decal_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(decal_test)

add_executable(ssr_test tests/ssr_test.cpp)
target_link_libraries(ssr_test PRIVATE FMEngineCore)
fm_test_flags(ssr_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(ssr_test)

add_executable(gpu_particles_test tests/gpu_particles_test.cpp)
target_link_libraries(gpu_particles_test PRIVATE FMEngineCore)
fm_test_flags(gpu_particles_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(gpu_particles_test)

add_executable(water_test tests/water_test.cpp)
target_link_libraries(water_test PRIVATE FMEngineCore)
fm_test_flags(water_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(water_test)

add_executable(volumetric_test tests/volumetric_test.cpp)
target_link_libraries(volumetric_test PRIVATE FMEngineCore)
fm_test_flags(volumetric_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(volumetric_test)

add_executable(sdf_test tests/sdf_test.cpp)
target_link_libraries(sdf_test PRIVATE FMEngineCore)
fm_test_flags(sdf_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(sdf_test)

add_executable(sss_test tests/sss_test.cpp)
target_link_libraries(sss_test PRIVATE FMEngineCore)
fm_test_flags(sss_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(sss_test)

add_executable(hair_test tests/hair_test.cpp)
target_link_libraries(hair_test PRIVATE FMEngineCore)
fm_test_flags(hair_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(hair_test)

add_executable(contact_shadows_test tests/contact_shadows_test.cpp)
target_link_libraries(contact_shadows_test PRIVATE FMEngineCore)
fm_test_flags(contact_shadows_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(contact_shadows_test)

add_executable(motion_blur_test tests/motion_blur_test.cpp)
target_link_libraries(motion_blur_test PRIVATE FMEngineCore)
fm_test_flags(motion_blur_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(motion_blur_test)

add_executable(tone_mapping_test tests/tone_mapping_test.cpp)
target_link_libraries(tone_mapping_test PRIVATE FMEngineCore)
fm_test_flags(tone_mapping_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(tone_mapping_test)

add_executable(parallax_mapping_test tests/parallax_mapping_test.cpp)
target_link_libraries(parallax_mapping_test PRIVATE FMEngineCore)
fm_test_flags(parallax_mapping_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(parallax_mapping_test)

add_executable(clear_coat_test tests/clear_coat_test.cpp)
target_link_libraries(clear_coat_test PRIVATE FMEngineCore)
fm_test_flags(clear_coat_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(clear_coat_test)

add_executable(morph_targets_test tests/morph_targets_test.cpp)
target_link_libraries(morph_targets_test PRIVATE FMEngineCore)
fm_test_flags(morph_targets_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(morph_targets_test)

add_executable(terrain_erosion_test tests/terrain_erosion_test.cpp)
target_link_libraries(terrain_erosion_test PRIVATE FMEngineCore)
fm_test_flags(terrain_erosion_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(terrain_erosion_test)

add_executable(depth_of_field_test tests/depth_of_field_test.cpp)
target_link_libraries(depth_of_field_test PRIVATE FMEngineCore)
fm_test_flags(depth_of_field_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(depth_of_field_test)

add_executable(bloom_test tests/bloom_test.cpp)
target_link_libraries(bloom_test PRIVATE FMEngineCore)
fm_test_flags(bloom_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(bloom_test)

add_executable(film_grain_test tests/film_grain_test.cpp)
target_link_libraries(film_grain_test PRIVATE FMEngineCore)
fm_test_flags(film_grain_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(film_grain_test)

add_executable(lens_distortion_test tests/lens_distortion_test.cpp)
target_link_libraries(lens_distortion_test PRIVATE FMEngineCore)
fm_test_flags(lens_distortion_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(lens_distortion_test)

add_executable(vignette_test tests/vignette_test.cpp)
target_link_libraries(vignette_test PRIVATE FMEngineCore)
fm_test_flags(vignette_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(vignette_test)

add_executable(gamma_correction_test tests/gamma_correction_test.cpp)
target_link_libraries(gamma_correction_test PRIVATE FMEngineCore)
fm_test_flags(gamma_correction_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(gamma_correction_test)

add_executable(sharpening_test tests/sharpening_test.cpp)
target_link_libraries(sharpening_test PRIVATE FMEngineCore)
fm_test_flags(sharpening_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(sharpening_test)

add_executable(color_lut_test tests/color_lut_test.cpp)
target_link_libraries(color_lut_test PRIVATE FMEngineCore)
fm_test_flags(color_lut_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(color_lut_test)

add_executable(grayscale_test tests/grayscale_test.cpp)
target_link_libraries(grayscale_test PRIVATE FMEngineCore)
fm_test_flags(grayscale_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(grayscale_test)

add_executable(sepia_test tests/sepia_test.cpp)
target_link_libraries(sepia_test PRIVATE FMEngineCore)
fm_test_flags(sepia_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(sepia_test)

add_executable(hue_shift_test tests/hue_shift_test.cpp)
target_link_libraries(hue_shift_test PRIVATE FMEngineCore)
fm_test_flags(hue_shift_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(hue_shift_test)

add_executable(color_balance_test tests/color_balance_test.cpp)
target_link_libraries(color_balance_test PRIVATE FMEngineCore)
fm_test_flags(color_balance_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(color_balance_test)

add_executable(posterize_test tests/posterize_test.cpp)
target_link_libraries(posterize_test PRIVATE FMEngineCore)
fm_test_flags(posterize_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(posterize_test)

add_executable(ssao_test tests/ssao_test.cpp)
target_link_libraries(ssao_test PRIVATE FMEngineCore)
fm_test_flags(ssao_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(ssao_test)

add_executable(temporal_aa_test tests/temporal_aa_test.cpp)
target_link_libraries(temporal_aa_test PRIVATE FMEngineCore)
fm_test_flags(temporal_aa_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(temporal_aa_test)

add_executable(chromatic_aberration_test tests/chromatic_aberration_test.cpp)
target_link_libraries(chromatic_aberration_test PRIVATE FMEngineCore)
fm_test_flags(chromatic_aberration_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(chromatic_aberration_test)

# --- Dithering Test (Step 29s) ---
add_executable(dithering_test tests/dithering_test.cpp)
target_link_libraries(dithering_test PRIVATE FMEngineCore)
fm_test_flags(dithering_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(dithering_test)

# --- Invert Test (Step 29t) ---
add_executable(invert_test tests/invert_test.cpp)
target_link_libraries(invert_test PRIVATE FMEngineCore)
fm_test_flags(invert_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(invert_test)

# --- Pixelation Test (Step 29u) ---
add_executable(pixelation_test tests/pixelation_test.cpp)
target_link_libraries(pixelation_test PRIVATE FMEngineCore)
fm_test_flags(pixelation_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(pixelation_test)

# --- Scanlines Test (Step 29v) ---
add_executable(scanlines_test tests/scanlines_test.cpp)
target_link_libraries(scanlines_test PRIVATE FMEngineCore)
fm_test_flags(scanlines_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(scanlines_test)

# --- Edge Detection Test (Step 29w) ---
add_executable(edge_detection_test tests/edge_detection_test.cpp)
target_link_libraries(edge_detection_test PRIVATE FMEngineCore)
fm_test_flags(edge_detection_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(edge_detection_test)

# --- Ray Tracing Test (Step 29x) ---
add_executable(ray_tracing_test tests/ray_tracing_test.cpp)
target_link_libraries(ray_tracing_test PRIVATE FMEngineCore)
fm_test_flags(ray_tracing_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(ray_tracing_test)

# Step 29y: Advanced AI System (utility AI, GOAP, perception, nav-mesh agents)
add_executable(advanced_ai_test tests/advanced_ai_test.cpp)
target_link_libraries(advanced_ai_test PRIVATE FMEngineCore)
fm_test_flags(advanced_ai_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(advanced_ai_test)

# Step 29z: Gameplay Framework (input actions, player/camera controllers, state machine, game mode, gameplay context)
add_executable(gameplay_framework_test tests/gameplay_framework_test.cpp)
target_link_libraries(gameplay_framework_test PRIVATE FMEngineCore)
fm_test_flags(gameplay_framework_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(gameplay_framework_test)

# Step 30a: Custom Input Configuration (runtime rebinding, profiles, persistence)
add_executable(input_configurator_test tests/input_configurator_test.cpp)
target_link_libraries(input_configurator_test PRIVATE FMEngineCore)
fm_test_flags(input_configurator_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(input_configurator_test)

# Step 30b: Save/Persistence System (save_system_test already defined above)

# Step 31a: Network Transports (UDP + TCP real socket implementations)
add_executable(network_transports_test tests/network_transports_test.cpp)
target_link_libraries(network_transports_test PRIVATE FMEngineCore)
fm_test_flags(network_transports_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(network_transports_test)

# Step 31b: Client-Server Netcode (prediction, reconciliation, interpolation, lag compensation)
add_executable(netcode_test tests/netcode_test.cpp)
target_link_libraries(netcode_test PRIVATE FMEngineCore)
fm_test_flags(netcode_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(netcode_test)

# Step 31c: Server Replication / Entity State Synchronization
add_executable(network_replication_test tests/network_replication_test.cpp)
target_link_libraries(network_replication_test PRIVATE FMEngineCore)
fm_test_flags(network_replication_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(network_replication_test)

# Step 31d: Procedural Animation & Locomotion System
add_executable(procedural_animation_test tests/procedural_animation_test.cpp)
target_link_libraries(procedural_animation_test PRIVATE FMEngineCore)
fm_test_flags(procedural_animation_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(procedural_animation_test)

add_executable(blend_trees_test tests/blend_trees_test.cpp
               engine/animation/AnimationClip.cpp)
target_link_libraries(blend_trees_test PRIVATE FMEngineCore)
fm_test_flags(blend_trees_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(blend_trees_test)

add_executable(motion_matching_test tests/motion_matching_test.cpp
               engine/animation/AnimationClip.cpp)
target_link_libraries(motion_matching_test PRIVATE FMEngineCore)
fm_test_flags(motion_matching_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(motion_matching_test)

add_executable(retargeting_test tests/retargeting_test.cpp
               engine/animation/AnimationClip.cpp)
target_link_libraries(retargeting_test PRIVATE FMEngineCore)
fm_test_flags(retargeting_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(retargeting_test)

add_executable(anim_compression_test tests/anim_compression_test.cpp
               engine/animation/AnimationClip.cpp)
target_link_libraries(anim_compression_test PRIVATE FMEngineCore)
fm_test_flags(anim_compression_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(anim_compression_test)

add_executable(render_graph_test tests/render_graph_test.cpp)
target_link_libraries(render_graph_test PRIVATE FMEngineCore)
fm_test_flags(render_graph_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(render_graph_test)

add_executable(global_illumination_test tests/global_illumination_test.cpp)
target_link_libraries(global_illumination_test PRIVATE FMEngineCore)
fm_test_flags(global_illumination_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(global_illumination_test)

add_executable(anim_events_test tests/anim_events_test.cpp)
target_link_libraries(anim_events_test PRIVATE FMEngineCore)
fm_test_flags(anim_events_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(anim_events_test)

# Uses fm::sampleClip, defined in AnimationClip.cpp (A-13 link fix).
add_executable(anim_layers_test tests/anim_layers_test.cpp engine/animation/AnimationClip.cpp)
target_link_libraries(anim_layers_test PRIVATE FMEngineCore)
fm_test_flags(anim_layers_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(anim_layers_test)
add_test(NAME anim_layers_test COMMAND anim_layers_test WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})

add_executable(dialogue_system_test tests/dialogue_system_test.cpp)
target_link_libraries(dialogue_system_test PRIVATE FMEngineCore)
fm_test_flags(dialogue_system_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(dialogue_system_test)

add_executable(inventory_system_test tests/inventory_system_test.cpp)
target_link_libraries(inventory_system_test PRIVATE FMEngineCore)
fm_test_flags(inventory_system_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(inventory_system_test)

add_executable(skill_progression_test tests/skill_progression_test.cpp)
target_link_libraries(skill_progression_test PRIVATE FMEngineCore)
fm_test_flags(skill_progression_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(skill_progression_test)

add_executable(quest_system_test tests/quest_system_test.cpp)
target_link_libraries(quest_system_test PRIVATE FMEngineCore)
fm_test_flags(quest_system_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(quest_system_test)

add_executable(audio_3d_test tests/audio_3d_test.cpp)
target_link_libraries(audio_3d_test PRIVATE FMEngineCore)
fm_test_flags(audio_3d_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(audio_3d_test)

add_executable(gameplay_save_test tests/gameplay_save_test.cpp)
target_link_libraries(gameplay_save_test PRIVATE FMEngineCore)
fm_test_flags(gameplay_save_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(gameplay_save_test)

add_executable(combat_system_test tests/combat_system_test.cpp)
target_link_libraries(combat_system_test PRIVATE FMEngineCore)
fm_test_flags(combat_system_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(combat_system_test)

add_executable(status_effects_test tests/status_effects_test.cpp)
target_link_libraries(status_effects_test PRIVATE FMEngineCore)
fm_test_flags(status_effects_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(status_effects_test)

add_executable(weather_environment_test tests/weather_environment_test.cpp)
target_link_libraries(weather_environment_test PRIVATE FMEngineCore)
fm_test_flags(weather_environment_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(weather_environment_test)

add_executable(advanced_particle_system_test tests/advanced_particle_system_test.cpp)
target_link_libraries(advanced_particle_system_test PRIVATE FMEngineCore)
fm_test_flags(advanced_particle_system_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(advanced_particle_system_test)

add_executable(ragdoll_destruction_test tests/ragdoll_destruction_test.cpp)
target_link_libraries(ragdoll_destruction_test PRIVATE FMEngineCore)
fm_test_flags(ragdoll_destruction_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(ragdoll_destruction_test)

add_executable(music_system_test tests/music_system_test.cpp)
target_link_libraries(music_system_test PRIVATE FMEngineCore)
fm_test_flags(music_system_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(music_system_test)

add_executable(undo_redo_test tests/undo_redo_test.cpp)
target_link_libraries(undo_redo_test PRIVATE FMEngineCore)
fm_test_flags(undo_redo_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(undo_redo_test)

add_executable(scene_manager_system_test tests/scene_manager_system_test.cpp)
target_link_libraries(scene_manager_system_test PRIVATE FMEngineCore)
fm_test_flags(scene_manager_system_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(scene_manager_system_test)

add_executable(entity_serialization_test tests/entity_serialization_test.cpp)
target_link_libraries(entity_serialization_test PRIVATE FMEngineCore)
fm_test_flags(entity_serialization_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(entity_serialization_test)

add_executable(asset_loader_test tests/asset_loader_test.cpp)
target_link_libraries(asset_loader_test PRIVATE FMEngineCore)
fm_test_flags(asset_loader_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(asset_loader_test)

add_executable(debug_console_test tests/debug_console_test.cpp)
target_link_libraries(debug_console_test PRIVATE FMEngineCore)
fm_test_flags(debug_console_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(debug_console_test)

add_executable(memory_profiler_test tests/memory_profiler_test.cpp)
target_link_libraries(memory_profiler_test PRIVATE FMEngineCore)
fm_test_flags(memory_profiler_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(memory_profiler_test)

add_executable(debug_visualizer_test tests/debug_visualizer_test.cpp)
target_link_libraries(debug_visualizer_test PRIVATE FMEngineCore)
fm_test_flags(debug_visualizer_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(debug_visualizer_test)

add_executable(localization_test tests/localization_test.cpp)
target_link_libraries(localization_test PRIVATE FMEngineCore)
fm_test_flags(localization_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(localization_test)

add_executable(world_partition_test tests/world_partition_test.cpp)
target_link_libraries(world_partition_test PRIVATE FMEngineCore)
fm_test_flags(world_partition_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(world_partition_test)

add_executable(virtual_shadow_map_test tests/virtual_shadow_map_test.cpp)
target_link_libraries(virtual_shadow_map_test PRIVATE FMEngineCore)
fm_test_flags(virtual_shadow_map_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(virtual_shadow_map_test)

add_executable(material_instance_test tests/material_instance_test.cpp)
target_link_libraries(material_instance_test PRIVATE FMEngineCore)
fm_test_flags(material_instance_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(material_instance_test)

# 
# ============================================================================
# Step 31mm: Script VM (Bytecode Virtual Machine) — Test
# ============================================================================

add_executable(script_vm_test tests/script_vm_test.cpp)
target_link_libraries(script_vm_test PRIVATE FMEngineCore)
fm_test_flags(script_vm_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(script_vm_test)

# ============================================================================
# Step 31nn: Replication Graph — Test
# ============================================================================

add_executable(replication_graph_test tests/replication_graph_test.cpp)
target_link_libraries(replication_graph_test PRIVATE FMEngineCore)
fm_test_flags(replication_graph_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(replication_graph_test)

# ============================================================================
# Step 31oo: UI Canvas / Widget System — Test
# ============================================================================

add_executable(ui_canvas_test tests/ui_canvas_test.cpp)
target_link_libraries(ui_canvas_test PRIVATE FMEngineCore)
fm_test_flags(ui_canvas_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(ui_canvas_test)

# ============================================================================
# Option A: Dedicated Server & Lag Compensation — Test
# ============================================================================

add_executable(dedicated_server_test tests/dedicated_server_test.cpp)
target_link_libraries(dedicated_server_test PRIVATE FMEngineCore)
fm_test_flags(dedicated_server_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(dedicated_server_test)

# ============================================================================
# Option B: BVH Ray Tracing Acceleration Structure — Test
# ============================================================================

add_executable(bvh_raytracing_test tests/bvh_raytracing_test.cpp)
target_link_libraries(bvh_raytracing_test PRIVATE FMEngineCore)
fm_test_flags(bvh_raytracing_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(bvh_raytracing_test)

# ============================================================================
# Option C: Audio Occlusion & Reverb System — Test
# ============================================================================

add_executable(audio_occlusion_test tests/audio_occlusion_test.cpp)
target_link_libraries(audio_occlusion_test PRIVATE FMEngineCore)
fm_test_flags(audio_occlusion_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(audio_occlusion_test)

# ============================================================================
# Option B (GPU): BVH Ray Tracing Acceleration Structure — Test
# ============================================================================

add_executable(bvh_raytracing_gpu_test tests/bvh_raytracing_gpu_test.cpp)
target_link_libraries(bvh_raytracing_gpu_test PRIVATE FMEngineCore)
fm_test_flags(bvh_raytracing_gpu_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(bvh_raytracing_gpu_test)

# ============================================================================
# Option E: Utility AI & Perception System — Test
# ============================================================================

add_executable(utility_ai_test tests/utility_ai_test.cpp)
target_link_libraries(utility_ai_test PRIVATE FMEngineCore)
fm_test_flags(utility_ai_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(utility_ai_test)

# ============================================================================
# Option N: ECS Archetype Optimization — Test
# ============================================================================

add_executable(archetype_store_test tests/archetype_store_test.cpp)
target_link_libraries(archetype_store_test PRIVATE FMEngineCore)
fm_test_flags(archetype_store_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(archetype_store_test)

# ============================================================================
# Option L: GPU Compute Particle Pipeline — Test
# ============================================================================

add_executable(compute_particle_test tests/compute_particle_test.cpp)
target_link_libraries(compute_particle_test PRIVATE FMEngineCore)
fm_test_flags(compute_particle_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(compute_particle_test)

# ============================================================================
# Option F: UI Data Binding & Localization — Test
# ============================================================================

add_executable(ui_data_binding_test tests/ui_data_binding_test.cpp)
target_link_libraries(ui_data_binding_test PRIVATE FMEngineCore)
fm_test_flags(ui_data_binding_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(ui_data_binding_test)

# ============================================================================
# Option K: Procedural Mesh Generation — Test
# ============================================================================

add_executable(procedural_mesh_test tests/procedural_mesh_test.cpp)
target_link_libraries(procedural_mesh_test PRIVATE FMEngineCore)
fm_test_flags(procedural_mesh_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(procedural_mesh_test)

# Option M: Text Rendering Improvements
add_executable(text_rendering_test tests/text_rendering_test.cpp)
target_include_directories(text_rendering_test PRIVATE . engine engine/core engine/ecs engine/ui engine/ai engine/rendering engine/physics engine/platform engine/navigation engine/audio engine/gameplay)
fm_test_flags(text_rendering_test -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -g)

# Option O: Procedural Texture Generation
add_executable(procedural_texture_test tests/procedural_texture_test.cpp)
target_include_directories(procedural_texture_test PRIVATE . engine engine/core engine/ecs engine/ui engine/ai engine/rendering engine/physics engine/platform engine/navigation engine/audio engine/gameplay)
fm_test_flags(procedural_texture_test -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -g)

# Option P: SDF Text Rendering
add_executable(sdf_text_test tests/sdf_text_test.cpp)
target_include_directories(sdf_text_test PRIVATE . engine engine/core engine/ecs engine/ui engine/ai engine/rendering engine/physics engine/platform engine/navigation engine/audio engine/gameplay)
fm_test_flags(sdf_text_test -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -g)

# Option Q: Audio Voice Management
add_executable(audio_voice_manager_test tests/audio_voice_manager_test.cpp)
target_include_directories(audio_voice_manager_test PRIVATE . engine engine/core engine/ecs engine/ui engine/ai engine/rendering engine/physics engine/platform engine/navigation engine/audio engine/gameplay)
fm_test_flags(audio_voice_manager_test -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -g)

# Option R: 3D Camera Shake & Impulse System
add_executable(camera_shake_test tests/camera_shake_test.cpp)
target_include_directories(camera_shake_test PRIVATE . engine engine/core engine/ecs engine/ui engine/ai engine/rendering engine/physics engine/platform engine/navigation engine/audio engine/gameplay)
fm_test_flags(camera_shake_test -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -g)

# Option S: Catmull-Rom Spline System
add_executable(catmull_rom_test tests/catmull_rom_test.cpp)
target_include_directories(catmull_rom_test PRIVATE . engine engine/core engine/ecs engine/ui engine/ai engine/rendering engine/math engine/physics engine/platform engine/navigation engine/audio engine/gameplay)
fm_test_flags(catmull_rom_test -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -g)

# Option T: Mesh Merging & Batching
add_executable(mesh_merger_test tests/mesh_merger_test.cpp)
target_include_directories(mesh_merger_test PRIVATE . engine engine/core engine/ecs engine/ui engine/ai engine/rendering engine/math engine/physics engine/platform engine/navigation engine/audio engine/gameplay)
fm_test_flags(mesh_merger_test -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -g)

# Option U: 2D Lighting & Shadow System
add_executable(light2d_test tests/light2d_test.cpp)
target_include_directories(light2d_test PRIVATE . engine engine/core engine/ecs engine/ui engine/ai engine/rendering engine/math engine/physics engine/platform engine/navigation engine/audio engine/gameplay)
fm_test_flags(light2d_test -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -g)

# Option V: 2D Skeletal Animation System
add_executable(skeleton2d_test tests/skeleton2d_test.cpp)
target_include_directories(skeleton2d_test PRIVATE . engine engine/core engine/ecs engine/ui engine/ai engine/rendering engine/math engine/physics engine/platform engine/navigation engine/audio engine/gameplay engine/animation)
fm_test_flags(skeleton2d_test -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -g)

# Option W: Procedural World & Level Generation
add_executable(procedural_world_test tests/procedural_world_test.cpp)
target_include_directories(procedural_world_test PRIVATE . engine engine/core engine/ecs engine/ui engine/ai engine/rendering engine/math engine/physics engine/platform engine/navigation engine/audio engine/gameplay engine/animation)
fm_test_flags(procedural_world_test -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -g)

# Option X: GPU-Driven Rendering & Indirect Draw
add_executable(gpu_driven_renderer_test tests/gpu_driven_renderer_test.cpp)
target_include_directories(gpu_driven_renderer_test PRIVATE . engine engine/core engine/ecs engine/ui engine/ai engine/rendering engine/math engine/physics engine/platform engine/navigation engine/audio engine/gameplay engine/animation)
fm_test_flags(gpu_driven_renderer_test -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -g)


# Option Y: NavMeshAgent & Steering Behavior System
add_executable(navmesh_agent_test tests/navmesh_agent_test.cpp)
target_include_directories(navmesh_agent_test PRIVATE . engine engine/core engine/ecs engine/ui engine/ai engine/rendering engine/math engine/physics engine/platform engine/navigation engine/audio engine/gameplay engine/animation)
fm_test_flags(navmesh_agent_test -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -g)

# Option Z: GPU Hi-Z Occlusion Culling
add_executable(hiz_occlusion_test tests/hiz_occlusion_test.cpp)
target_include_directories(hiz_occlusion_test PRIVATE . engine engine/core engine/ecs engine/ui engine/ai engine/rendering engine/math engine/physics engine/platform engine/navigation engine/audio engine/gameplay engine/animation)
fm_test_flags(hiz_occlusion_test -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -g)

# Option AA: Optimized Cloth Simulation System
add_executable(cloth_simulation_test tests/cloth_simulation_test.cpp)
target_include_directories(cloth_simulation_test PRIVATE . engine engine/core engine/ecs engine/ui engine/ai engine/rendering engine/math engine/physics engine/platform engine/navigation engine/audio engine/gameplay engine/animation)
fm_test_flags(cloth_simulation_test -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -g)

# Option AB: GPU Fluid Simulation System (SPH)
add_executable(fluid_simulation_test tests/fluid_simulation_test.cpp)
target_compile_options(fluid_simulation_test PRIVATE -Wno-unused-variable)
target_include_directories(fluid_simulation_test PRIVATE engine engine/core engine/rendering engine/math engine/physics)
add_test(NAME fluid_simulation_test COMMAND fluid_simulation_test)

# SPH fluid (double-density, foam) — port of SebLague/Fluid-Sim (MIT); FluidVolume3D runtime
add_executable(sph_fluid_test tests/sph_fluid_test.cpp)
target_include_directories(sph_fluid_test PRIVATE engine engine/core engine/rendering)
fm_test_flags(sph_fluid_test -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -g)
add_test(NAME sph_fluid_test COMMAND sph_fluid_test)

# FFT ocean (TMA spectrum, cascades, Jacobian foam) — port of 2Retr0/GodotOceanWaves (MIT); Water3D runtime
add_executable(ocean_fft_test tests/ocean_fft_test.cpp)
target_include_directories(ocean_fft_test PRIVATE engine engine/core engine/rendering)
fm_test_flags(ocean_fft_test -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -g)
add_test(NAME ocean_fft_test COMMAND ocean_fft_test)

# Option AC: GPU Path Tracing Renderer
add_executable(path_tracing_test tests/path_tracing_test.cpp)
target_include_directories(path_tracing_test PRIVATE engine engine/core engine/rendering engine/math engine/physics)
add_test(NAME path_tracing_test COMMAND path_tracing_test)

# ---- Web runtime tests (the code fm_editor.wasm runs) ------------------------
# Same translation units and include paths as web-preview/build-wasm.sh and
# tools/ci/web_cpp_tests.sh (which also runs these under ASan + UBSan).
set(FM_WEB_RUNTIME_SOURCES
    engine/rendering/PrimitiveMeshes.cpp engine/rhi/null/NullBackend.cpp
    engine/rhi/BackendFactory.cpp engine/scripting/ClassDB.cpp engine/scripting/ScriptServer.cpp
    engine/animation/AnimationClip.cpp engine/audio/AudioMixer.cpp)
# No engine/core here (see FMEngineCore above): on macOS/Windows its Time.h /
# Math.h / Memory.h ... shadow <time.h> <math.h> <memory.h> and break libc++/MSVC.
# Nothing in the web runtime includes those headers without the core/ prefix.
set(FM_WEB_RUNTIME_INCLUDES
    . engine engine/ecs engine/physics engine/audio engine/platform
    engine/rendering engine/animation engine/editor engine/debug engine/media
    engine/asset engine/scripting engine/rhi shared third_party)
find_package(Threads REQUIRED)

# ---- Physics backends ---------------------------------------------------------
# fm::physics::PhysicsWorld always has the built-in "fm" solver. FM_ENABLE_JOLT
# adds Jolt Physics (third_party/Jolt, v5.7.0, MIT) as the "jolt" backend, which
# is the default for new projects when it is compiled in. With it OFF every
# target still builds, and a project that asks for "jolt" fails to Run with an
# explicit error (no silent switch). Same switch as web-preview/build-wasm.sh
# and tools/ci/web_cpp_tests.sh (FM_ENABLE_JOLT=0|1).
option(FM_ENABLE_JOLT "Build the Jolt Physics backend (third_party/Jolt)" ON)
# fm_physics_backends carries everything a target needs to use
# fm::physics::PhysicsWorld: with Jolt it is a static library (the FM Jolt backend +
# fm_jolt) that also sets FM_ENABLE_JOLT=1, so no target can get the define
# without the code (that was project_manager_test's Jolt link error).
if(FM_ENABLE_JOLT)
    file(GLOB_RECURSE FM_JOLT_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/third_party/Jolt/*.cpp)
    # GPU compute back ends (DX12/Vulkan/Metal) and the debug renderer are not used.
    list(FILTER FM_JOLT_SOURCES EXCLUDE REGEX "/third_party/Jolt/(Compute/(DX12|VK|MTL)|Renderer)/")
    add_library(fm_jolt STATIC ${FM_JOLT_SOURCES})
    target_include_directories(fm_jolt PUBLIC ${CMAKE_SOURCE_DIR}/third_party)
    target_link_libraries(fm_jolt PUBLIC Threads::Threads)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(fm_jolt PRIVATE -fno-strict-aliasing -w)
    endif()
    add_library(fm_physics_backends STATIC engine/physics/Backends/JoltPhysicsBackend.cpp)
    target_include_directories(fm_physics_backends PRIVATE ${FM_WEB_RUNTIME_INCLUDES})
    target_compile_definitions(fm_physics_backends PUBLIC FM_ENABLE_JOLT=1)
    target_link_libraries(fm_physics_backends PUBLIC fm_jolt)
    message(STATUS "FM Engine: Jolt Physics backend ON (${CMAKE_SOURCE_DIR}/third_party/Jolt)")
else()
    add_library(fm_physics_backends INTERFACE)
    message(STATUS "FM Engine: Jolt Physics backend OFF (FM_ENABLE_JOLT=OFF)")
endif()

# Compiled once, linked into every web runtime test.
add_library(fm_web_runtime_objs OBJECT ${FM_WEB_RUNTIME_SOURCES})
target_include_directories(fm_web_runtime_objs PRIVATE ${FM_WEB_RUNTIME_INCLUDES})
target_link_libraries(fm_web_runtime_objs PRIVATE fm_physics_backends)
fm_test_flags(fm_web_runtime_objs -g -fsanitize=address,undefined -fno-omit-frame-pointer)
function(fm_add_web_test name)
    add_executable(${name} tests/${name}.cpp $<TARGET_OBJECTS:fm_web_runtime_objs>)
    target_include_directories(${name} PRIVATE ${FM_WEB_RUNTIME_INCLUDES})
    target_link_libraries(${name} PRIVATE Threads::Threads fm_physics_backends)
    fm_test_flags(${name} -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(${name})
    # Tests read repo files by relative path; the fuzz budget keeps CTest fast
    # (raise FM_FUZZ_ITERS locally for a deeper run).
    add_test(NAME ${name} COMMAND ${name} WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    set_tests_properties(${name} PROPERTIES ENVIRONMENT "FM_FUZZ_ITERS=1500;ASAN_OPTIONS=detect_leaks=0" TIMEOUT 900)
endfunction()

# Phase 1 / A-01: untrusted input must never trap the Wasm module.
fm_add_web_test(number_parse_test)       # number literals: no std::stof / stoll throws
fm_add_web_test(editor_fuzz_test)        # WebEditorHost command / JSON fuzz
fm_add_web_test(physics_backends_test)   # every compiled-in physics backend, same scenarios
fm_add_web_test(wasm_abi_fuzz_test)      # every web_main.cpp C export
fm_add_web_test(asset_loader_fuzz_test)  # PNG / JPEG (stb_image) / BMP / TGA / glTF / GLB

# ============================================================================
# SceneRenderer: Unified Render Pipeline
# (Godot RendererSceneRender / Unreal renderer+RDG / Unity SRP Render)
# ============================================================================
add_executable(scene_renderer_test tests/scene_renderer_test.cpp
               engine/rhi/null/NullBackend.cpp
               engine/rhi/BackendFactory.cpp)
target_link_libraries(scene_renderer_test PRIVATE FMEngineCore)
fm_test_flags(scene_renderer_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(scene_renderer_test)

# ============================================================================
# Shader Compilation Pipeline
# (Godot shader_preprocessor / shader_compiler / rendering_shader_container)
# ============================================================================
add_executable(shader_pipeline_test tests/shader_pipeline_test.cpp)
target_link_libraries(shader_pipeline_test PRIVATE FMEngineCore)
fm_test_flags(shader_pipeline_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(shader_pipeline_test)

# ============================================================================
# Async Compute Scheduler
# (Unreal RDG / Unity Render Graph / Godot RenderingDeviceGraph)
# ============================================================================
add_executable(compute_scheduler_test tests/compute_scheduler_test.cpp
               engine/rhi/null/NullBackend.cpp
               engine/rhi/BackendFactory.cpp)
target_link_libraries(compute_scheduler_test PRIVATE FMEngineCore)
fm_test_flags(compute_scheduler_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(compute_scheduler_test)

# ============================================================================
# Godot Core Ports — Phase 3 (14 core components)
# Callable, RefCounted, NodePath, Curve, Timer, ConfigFile, FileAccess,
# Resource, MessageQueue, WorkerThreadPool, HTTPClient, PackedScene,
# AnimationMixer, AnimationBlendSpace1D
# ============================================================================
# Uses fm::AnimationPlayer::play/stop/update, defined in AnimationPlayer.cpp (A-13 link fix).
add_executable(godot_core_test tests/godot_core_test.cpp engine/animation/AnimationPlayer.cpp)
target_link_libraries(godot_core_test PRIVATE FMEngineCore)
fm_test_flags(godot_core_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(godot_core_test)
add_test(NAME godot_core_test COMMAND godot_core_test WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})

# ============================================================================
# Godot Core Ports — Batch 2 (7 core subsystems)
# StringName, Dictionary, OS, Memory, Time, Regex, PackedArrays
# ============================================================================
add_executable(godot_core2_test tests/godot_core2_test.cpp)
target_link_libraries(godot_core2_test PRIVATE FMEngineCore)
fm_test_flags(godot_core2_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(godot_core2_test)

# ============================================================================
# Godot Core Ports — Batch 3 (5 core subsystems)
# Array, StringBuilder, StringBuffer, IPAddress, Logger
# ============================================================================
add_executable(godot_core3_test tests/godot_core3_test.cpp)
target_link_libraries(godot_core3_test PRIVATE FMEngineCore)
fm_test_flags(godot_core3_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(godot_core3_test)

# ============================================================================
# Godot Core Ports — Batch 4 (2 core subsystems)
# DirAccess, UndoRedo
# ============================================================================
add_executable(godot_core4_test tests/godot_core4_test.cpp)
target_link_libraries(godot_core4_test PRIVATE FMEngineCore)
fm_test_flags(godot_core4_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(godot_core4_test)

# ============================================================================
# Godot Core Ports — Batch 5 (3 core subsystems)
# PropertyInfo, Marshalls, XMLParser
# ============================================================================
add_executable(godot_core5_test tests/godot_core5_test.cpp)
target_link_libraries(godot_core5_test PRIVATE FMEngineCore)
fm_test_flags(godot_core5_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(godot_core5_test)

# ============================================================================
# Godot Core Ports — Batch 6 (2 core subsystems)
# ErrorList, StreamPeer
# ============================================================================
add_executable(godot_core6_test tests/godot_core6_test.cpp)
target_link_libraries(godot_core6_test PRIVATE FMEngineCore)
fm_test_flags(godot_core6_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(godot_core6_test)

# ============================================================================
# Godot Core Ports — Batch 7 (1 core subsystem)
# MethodInfo
# ============================================================================
add_executable(godot_core7_test tests/godot_core7_test.cpp)
target_link_libraries(godot_core7_test PRIVATE FMEngineCore)
fm_test_flags(godot_core7_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(godot_core7_test)

# ============================================================================
# Godot Core Ports — Batch 8 (2 core subsystems)
# ScriptBacktrace, FileAccessMemory
# ============================================================================
add_executable(godot_core8_test tests/godot_core8_test.cpp)
target_link_libraries(godot_core8_test PRIVATE FMEngineCore)
fm_test_flags(godot_core8_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(godot_core8_test)

# ============================================================================
# FM Script v2 — GDScript-referenced parser/analyzer/codegen fixes + runtime
# interpreter (engine/scripting/ScriptInterpreter.h)
# ============================================================================
add_executable(fm_script_v2_test tests/fm_script_v2_test.cpp)
target_link_libraries(fm_script_v2_test PRIVATE FMEngineCore)
fm_test_flags(fm_script_v2_test -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
fm_test_link_sanitizers(fm_script_v2_test)

# FM Flow execution pins — flow-stack executor ported from Godot VisualScript
add_executable(flow_exec_test tests/flow_exec_test.cpp)
target_link_libraries(flow_exec_test PRIVATE FMEngineCore)
fm_test_flags(flow_exec_test -fsanitize=address,undefined -fno-omit-frame-pointer -g)
fm_test_link_sanitizers(flow_exec_test)

# FM Flow — features ported from Orchestrator / LiteGraph / Rete / node-blueprint
# / xyflow (see docs/FM_FLOW_GAP_MATRIX.md)
add_executable(flow_blueprint_test tests/flow_blueprint_test.cpp)
target_link_libraries(flow_blueprint_test PRIVATE FMEngineCore)
fm_test_flags(flow_blueprint_test -fsanitize=address,undefined -fno-omit-frame-pointer -g)
fm_test_link_sanitizers(flow_blueprint_test)

# Class reference system — Godot doc pipeline (doc_data / doc_tools /
# doc_status.py / make_rst.py / --doctool). Set FM_GODOT_DOC to a list of
# Godot doc_classes folders to also run the Godot corpus round-trip check.
add_executable(doc_data_test tests/doc_data_test.cpp engine/scripting/ClassDB.cpp)
target_link_libraries(doc_data_test PRIVATE FMEngineCore)
fm_test_flags(doc_data_test -fsanitize=address,undefined -fno-omit-frame-pointer -g)
fm_test_link_sanitizers(doc_data_test)

# fm_doctool — regenerate docs/classes/*.xml from reflection (prose kept),
# render docs/api/*.md, print coverage; --check fails on broken references.
add_executable(fm_doctool tools/fm_doctool.cpp)
target_link_libraries(fm_doctool PRIVATE FMEngineCore)

# Godot drivers/ phase — AudioDriver layer (audio_driver / dummy / manager +
# ALSA/Pulse/WASAPI stream ideology), MIDIDriver parser (core/os/midi_driver +
# drivers/alsamidi), PNG driver (drivers/png) and the inflate fixes.
add_executable(drivers_test tests/drivers_test.cpp)
target_include_directories(drivers_test PRIVATE tests)
target_link_libraries(drivers_test PRIVATE FMEngineCore)
find_package(Threads REQUIRED)
target_link_libraries(drivers_test PRIVATE Threads::Threads)
fm_test_flags(drivers_test -fsanitize=address,undefined -fno-omit-frame-pointer -g)
fm_test_link_sanitizers(drivers_test)

# Godot drivers/unix + drivers/windows (part 2): Hashing, PlatformPath,
# FileAccess(+Pipe/Pack/Memory), DirAccess, OS (processes, env, locale, time,
# system info) and Thread. One header-only implementation per file, both
# POSIX and Win32 paths.
add_executable(drivers_os_test tests/drivers_os_test.cpp)
target_link_libraries(drivers_os_test PRIVATE FMEngineCore Threads::Threads)
if(WIN32)
    target_link_libraries(drivers_os_test PRIVATE ws2_32 advapi32)
endif()
fm_test_flags(drivers_os_test -fsanitize=address,undefined -fno-omit-frame-pointer -g)
fm_test_link_sanitizers(drivers_os_test)

# Godot drivers/ network port: NetSocket (net_socket_unix/winsock), IP
# resolver + interfaces (ip_unix/windows), IPAddress and SyslogLogger.
# Header-only; loopback TCP/UDP/multicast/Unix sockets plus fuzzing against
# inet_pton/inet_ntop. See docs/GODOT_DRIVERS_PORT.md.
add_executable(net_socket_test tests/net_socket_test.cpp)
target_include_directories(net_socket_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(net_socket_test PRIVATE Threads::Threads)
if(WIN32)
    target_link_libraries(net_socket_test PRIVATE ws2_32 advapi32 iphlpapi)
endif()
fm_test_flags(net_socket_test -fsanitize=address,undefined -fno-omit-frame-pointer -g)
fm_test_link_sanitizers(net_socket_test)

# FM Flow — the last three open Blueprint features (docs/FM_FLOW_GAP_MATRIX.md
# rows 19-21): function graphs (FlowFunctions.h), split struct pins and node
# reconstruction with orphaned pins.
add_executable(flow_functions_test tests/flow_functions_test.cpp)
target_link_libraries(flow_functions_test PRIVATE FMEngineCore)
fm_test_flags(flow_functions_test -fsanitize=address,undefined -fno-omit-frame-pointer -g)
fm_test_link_sanitizers(flow_functions_test)

# FM Flow — macros (inlined at compile time: latent nodes, per-instance state,
# several exec pins, locals) and function/macro libraries shared across graphs
# (docs/FM_FLOW_GAP_MATRIX.md rows 22-23).
add_executable(flow_macros_test tests/flow_macros_test.cpp)
target_link_libraries(flow_macros_test PRIVATE FMEngineCore)
fm_test_flags(flow_macros_test -fsanitize=address,undefined -fno-omit-frame-pointer -g)
fm_test_link_sanitizers(flow_macros_test)

# FM Flow pin-level editor UI: split / orphaned pins, context actions,
# undoable pin edits, port hot zones, bezier wires (FlowPinUI.h).
add_executable(flow_pin_ui_test tests/flow_pin_ui_test.cpp)
target_link_libraries(flow_pin_ui_test PRIVATE FMEngineCore)
fm_test_flags(flow_pin_ui_test -fsanitize=address,undefined -fno-omit-frame-pointer -g)
fm_test_link_sanitizers(flow_pin_ui_test)

# PC & Web Project Manager, starter templates, and WorldEnvironment host sync.
# Includes WebEditor.h, which uses buildPrimitiveMeshes / primitiveMeshIndex /
# primitiveMeshNames from PrimitiveMeshes.cpp (A-13 link fix). The Jolt backend
# comes with fm_physics_backends.
add_executable(project_manager_test tests/project_manager_test.cpp engine/rendering/PrimitiveMeshes.cpp)
target_link_libraries(project_manager_test PRIVATE FMEngineCore fm_physics_backends)
fm_test_flags(project_manager_test -fsanitize=address,undefined -fno-omit-frame-pointer -g)
fm_test_link_sanitizers(project_manager_test)
add_test(NAME project_manager_test COMMAND project_manager_test WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})

# WorldEnvironment, Sky, Sun Sync, GI multi-bounce & PathTracing state tests.
add_executable(environment_state_test tests/environment_state_test.cpp engine/rendering/ProceduralSky.cpp)
target_link_libraries(environment_state_test PRIVATE FMEngineCore)
fm_test_flags(environment_state_test -fsanitize=address,undefined -fno-omit-frame-pointer -g)
fm_test_link_sanitizers(environment_state_test)

# LayeredMaterial (TextureCraft/MaterialCraft-style layer stack + MaterialNodes WGSL) tests.
add_executable(layered_material_test tests/layered_material_test.cpp engine/rhi/null/NullBackend.cpp)
target_link_libraries(layered_material_test PRIVATE FMEngineCore)
fm_test_flags(layered_material_test -fsanitize=address,undefined -fno-omit-frame-pointer -g)
fm_test_link_sanitizers(layered_material_test)

# MaterialCraft node engine (pure Rust, MIT OR Apache-2.0) linked natively through the FM bridge.
# Build the library first:  tools/build-craft-bridge.sh materialcraft native
option(FM_WITH_MATERIALCRAFT "Link the MaterialCraft node engine (build/materialcraft-bridge)" OFF)
if(FM_WITH_MATERIALCRAFT)
    set(FM_MC_BRIDGE_DIR "${CMAKE_SOURCE_DIR}/build/materialcraft-bridge")
    if(NOT EXISTS "${FM_MC_BRIDGE_DIR}/libfm_materialcraft_bridge.a" OR NOT EXISTS "${FM_MC_BRIDGE_DIR}/link-flags.txt")
        message(FATAL_ERROR "FM_WITH_MATERIALCRAFT: ${FM_MC_BRIDGE_DIR}/libfm_materialcraft_bridge.a not found - run tools/build-craft-bridge.sh materialcraft native")
    endif()
    file(READ "${FM_MC_BRIDGE_DIR}/link-flags.txt" _fm_mc_flags)
    string(STRIP "${_fm_mc_flags}" _fm_mc_flags)
    separate_arguments(_fm_mc_flags UNIX_COMMAND "${_fm_mc_flags}")
    add_library(fm_materialcraft STATIC IMPORTED GLOBAL)
    set_target_properties(fm_materialcraft PROPERTIES
        IMPORTED_LOCATION "${FM_MC_BRIDGE_DIR}/libfm_materialcraft_bridge.a"
        INTERFACE_INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/tools/materialcraft-bridge/include"
        INTERFACE_COMPILE_DEFINITIONS "FM_WITH_MATERIALCRAFT=1"
        INTERFACE_LINK_LIBRARIES "${_fm_mc_flags}")
    add_executable(materialcraft_bridge_test tests/materialcraft_bridge_test.cpp)
    target_link_libraries(materialcraft_bridge_test PRIVATE FMEngineCore fm_materialcraft)
    add_test(NAME materialcraft_bridge_test COMMAND materialcraft_bridge_test)
endif()



# ---- Desktop editor: fm_editor(.exe) ----------------------------------------
# A native window (webview/webview 0.12.0, MIT, third_party/webview: WebView2 on Windows,
# WKWebView on macOS, WebKitGTK on Linux) showing the FM editor, served from <exe>/editor by a
# loopback-only C++20 host (desktop/*.h) that also launches the bundled MaterialCraft /
# TextureCraft PC apps. Without a webview (FM_DESKTOP_WEBVIEW=OFF, or Linux without
# webkit2gtk-4.1) fm_editor opens the same editor in the system browser instead.
option(FM_BUILD_DESKTOP_EDITOR "Build fm_editor, the native desktop editor" ON)
option(FM_DESKTOP_WEBVIEW "Give fm_editor its own window through the system webview" ON)
if(FM_BUILD_DESKTOP_EDITOR)
    find_package(Threads REQUIRED)
    add_executable(fm_editor WIN32 desktop/fm_editor_main.cpp)
    target_include_directories(fm_editor PRIVATE ${CMAKE_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/desktop)
    target_link_libraries(fm_editor PRIVATE Threads::Threads)
    target_compile_definitions(fm_editor PRIVATE "FM_SOURCE_DIR=\"${CMAKE_SOURCE_DIR}\"")
    if(WIN32)
        target_link_libraries(fm_editor PRIVATE ws2_32 shell32 ole32 user32)
    endif()

    set(_fm_webview OFF)
    if(FM_DESKTOP_WEBVIEW AND EXISTS "${CMAKE_SOURCE_DIR}/third_party/webview/CMakeLists.txt")
        set(_fm_webview ON)
        if(UNIX AND NOT APPLE)
            find_package(PkgConfig QUIET)
            if(NOT PKG_CONFIG_FOUND)
                set(_fm_webview OFF)
            else()
                pkg_check_modules(_FM_WEBKIT QUIET webkit2gtk-4.1)
                if(NOT _FM_WEBKIT_FOUND)
                    set(_fm_webview OFF)
                endif()
            endif()
            if(NOT _fm_webview)
                message(STATUS "fm_editor: webkit2gtk-4.1 not found (apt install libwebkit2gtk-4.1-dev) - the editor opens in the system browser")
            endif()
        endif()
    endif()
    # fm_player(.exe): the desktop game player = the export template for Windows / Linux / macOS games
    # (an exported game is fm_player renamed + data/; see desktop/GameExporter.h).
    add_executable(fm_player WIN32 desktop/fm_player_main.cpp)
    target_include_directories(fm_player PRIVATE ${CMAKE_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/desktop)
    target_link_libraries(fm_player PRIVATE Threads::Threads)
    if(WIN32)
        target_link_libraries(fm_player PRIVATE ws2_32 shell32 ole32 user32)
    endif()

    if(_fm_webview)
        foreach(_o WEBVIEW_BUILD_TESTS WEBVIEW_BUILD_EXAMPLES WEBVIEW_BUILD_DOCS WEBVIEW_INSTALL_DOCS WEBVIEW_INSTALL_TARGETS
                   WEBVIEW_ENABLE_CHECKS WEBVIEW_ENABLE_PACKAGING WEBVIEW_BUILD_SHARED_LIBRARY WEBVIEW_BUILD_STATIC_LIBRARY)
            set(${_o} OFF CACHE BOOL "" FORCE)
        endforeach()
        add_subdirectory(third_party/webview EXCLUDE_FROM_ALL)
        target_link_libraries(fm_editor PRIVATE webview::core)
        target_link_libraries(fm_player PRIVATE webview::core)
        message(STATUS "fm_editor / fm_player: native window via webview/webview")
    else()
        target_compile_definitions(fm_editor PRIVATE FM_EDITOR_NO_WEBVIEW=1)
        target_compile_definitions(fm_player PRIVATE FM_EDITOR_NO_WEBVIEW=1)
    endif()

    # Tests: the desktop host + launcher against a stand-in that speaks the craft apps' --control protocol.
    add_executable(fake_craft_app tests/desktop/fake_craft_app.cpp)
    target_include_directories(fake_craft_app PRIVATE ${CMAKE_SOURCE_DIR})
    add_executable(desktop_editor_test tests/desktop_editor_test.cpp)
    target_include_directories(desktop_editor_test PRIVATE ${CMAKE_SOURCE_DIR})
    target_link_libraries(desktop_editor_test PRIVATE Threads::Threads)
    fm_test_flags(desktop_editor_test -Wall -Wextra -fsanitize=address,undefined -fno-omit-frame-pointer)
    fm_test_link_sanitizers(desktop_editor_test)
    if(WIN32)
        target_link_libraries(fake_craft_app PRIVATE ws2_32)
        target_link_libraries(desktop_editor_test PRIVATE ws2_32 shell32 ole32)
    endif()
    add_test(NAME desktop_editor_test COMMAND desktop_editor_test $<TARGET_FILE:fake_craft_app>)
endif()

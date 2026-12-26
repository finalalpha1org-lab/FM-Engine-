cmake_minimum_required(VERSION 3.16)

# FM Engine — root build skeleton.
# Builds the engine core (header-first for now) and a small
# demo/smoke-test app that exercises the engine body.
project(FMEngine LANGUAGES CXX)
enable_testing()

# ---- Global compiler settings --------------------------------------------
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Default to a Release build when the user does not pick one.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# ---- Engine core (header-first library) ----------------------------------
# Exposes engine/core to anything that links against it.
# Later modules (platform, ecs, physics, rhi) plug in here as real libraries.
add_library(FMEngineCore INTERFACE)
target_include_directories(FMEngineCore INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/engine
    ${CMAKE_CURRENT_SOURCE_DIR}/engine/core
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
add_executable(pbr_gbuffer_test tests/pbr_gbuffer_test.cpp)
target_link_libraries(pbr_gbuffer_test PRIVATE FMEngineCore)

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

add_executable(audio_gltf_port_test tests/audio_gltf_port_test.cpp)
target_link_libraries(audio_gltf_port_test PRIVATE FMEngineCore)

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
    target_compile_options(leak_stress_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_compile_options(full_audit_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_compile_options(native_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_compile_options(script_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_compile_options(flow_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_compile_options(pbr_gbuffer_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_compile_options(noise_math_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_compile_options(material_graph_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_compile_options(material_inspector_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_compile_options(flow_groups_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_compile_options(script_node_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_compile_options(post_processing_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_compile_options(culling_streaming_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_compile_options(camera_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_compile_options(instanced_renderer_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_compile_options(backend_bootstrap_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(leak_stress_test PRIVATE -fsanitize=address,undefined)
    target_link_options(full_audit_test PRIVATE -fsanitize=address,undefined)
    target_link_options(native_test PRIVATE -fsanitize=address,undefined)
    target_link_options(script_test PRIVATE -fsanitize=address,undefined)
    target_link_options(flow_test PRIVATE -fsanitize=address,undefined)
    target_link_options(pbr_gbuffer_test PRIVATE -fsanitize=address,undefined)
    target_link_options(noise_math_test PRIVATE -fsanitize=address,undefined)
    target_link_options(material_graph_test PRIVATE -fsanitize=address,undefined)
    target_link_options(material_inspector_test PRIVATE -fsanitize=address,undefined)
    target_link_options(flow_groups_test PRIVATE -fsanitize=address,undefined)
    target_link_options(script_node_test PRIVATE -fsanitize=address,undefined)
    target_link_options(post_processing_test PRIVATE -fsanitize=address,undefined)
    target_link_options(culling_streaming_test PRIVATE -fsanitize=address,undefined)
    target_link_options(camera_test PRIVATE -fsanitize=address,undefined)
    target_link_options(instanced_renderer_test PRIVATE -fsanitize=address,undefined)
    target_link_options(fernite_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(fernite_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(backend_bootstrap_test PRIVATE -fsanitize=address,undefined)
    target_link_options(animation_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(animation_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(sprite2d_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(sprite2d_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(terrain_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(terrain_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(shadow_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(shadow_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(particle_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(particle_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(anim_blend_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(anim_blend_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(compute_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(compute_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(ibl_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(ibl_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(physics2d_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(physics2d_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(godot_port_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(godot_port_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(opensource_port_test PRIVATE -fsanitize=address,undefined)
    target_link_options(audio_gltf_port_test PRIVATE -fsanitize=address,undefined)
    target_link_options(ecs_imgui_port_test PRIVATE -fsanitize=address,undefined)
    target_link_options(glm_cornflower_port_test PRIVATE -fsanitize=address,undefined)
    target_link_options(magic_enum_threadpool_port_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(magic_enum_threadpool_port_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(physics_cone_joint_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(physics_cone_joint_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(scripting_class_switch_for_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(scripting_class_switch_for_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(audio_3d_spatialization_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(audio_3d_spatialization_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(audio_3d_engine_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(audio_3d_engine_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(behavior_tree_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(behavior_tree_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(navigation_pathfinding_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(navigation_pathfinding_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(reflection_system_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(reflection_system_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(gltf_animation_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(gltf_animation_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(profiling_system_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(profiling_system_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(prefab_serialization_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(prefab_serialization_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(editor_gizmo_picking_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(editor_gizmo_picking_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(png_gltf_loading_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(png_gltf_loading_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(material_node_extensions_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(material_node_extensions_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(material_binding_contract_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(material_binding_contract_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(gpu_bake_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(gpu_bake_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(test_isolation_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(test_isolation_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(viewport_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(viewport_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(studio_viewport_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(studio_viewport_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(panel_render_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(panel_render_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(asset_browser_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(asset_browser_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(texture_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(texture_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(lighting_extended_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(lighting_extended_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(input_manager_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(input_manager_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(scene_manager_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(scene_manager_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(runtime_ui_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(runtime_ui_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(event_system_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(event_system_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(networking_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(networking_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(config_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(config_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(save_system_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(save_system_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(asset_bundle_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(asset_bundle_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(fog_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(fog_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(audio_mixer_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(audio_mixer_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(anim_state_machine_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(anim_state_machine_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(input_rebinder_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(input_rebinder_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(sprite_animation_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(sprite_animation_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(bezier_curve_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(bezier_curve_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(ui_theme_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(ui_theme_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(object_pool_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(object_pool_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(audio_dsp_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(audio_dsp_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(signal_system_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(signal_system_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(animation_player_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(animation_player_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(tilemap_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(tilemap_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(sprite_framesheet_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(sprite_framesheet_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(webgpu_backend_test PRIVATE -fsanitize=address,undefined)
    target_compile_options(webgpu_backend_test PRIVATE
        -g -fsanitize=address,undefined -fno-omit-frame-pointer)
endif()

# Step 27v: 3D Constraints & Joints Test
add_executable(constraints3d_test tests/constraints3d_test.cpp)
target_link_libraries(constraints3d_test PRIVATE FMEngineCore)
target_compile_options(constraints3d_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(constraints3d_test PRIVATE
    -fsanitize=address,undefined)

# Step 27w: TextServer Test
add_executable(text_server_test tests/text_server_test.cpp)
target_link_libraries(text_server_test PRIVATE FMEngineCore)
target_compile_options(text_server_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(text_server_test PRIVATE
    -fsanitize=address,undefined)

# Step 27x: SubViewport Test
add_executable(subviewport_test tests/subviewport_test.cpp engine/rendering/SubViewport.cpp engine/rhi/null/NullBackend.cpp)
target_link_libraries(subviewport_test PRIVATE FMEngineCore)
target_include_directories(subviewport_test PRIVATE engine/rhi/null)
target_compile_options(subviewport_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(subviewport_test PRIVATE
    -fsanitize=address,undefined)

# Step 27y: ProceduralSky Test
add_executable(procedural_sky_test tests/procedural_sky_test.cpp engine/rendering/ProceduralSky.cpp)
target_link_libraries(procedural_sky_test PRIVATE FMEngineCore)
target_compile_options(procedural_sky_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(procedural_sky_test PRIVATE
    -fsanitize=address,undefined)

# Step 27z: AudioStreamPlayer Test
add_executable(audio_stream_player_test tests/audio_stream_player_test.cpp engine/audio/AudioMixer.cpp engine/audio/AudioDSP.cpp)
target_link_libraries(audio_stream_player_test PRIVATE FMEngineCore)
target_compile_options(audio_stream_player_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(audio_stream_player_test PRIVATE
    -fsanitize=address,undefined)

# Step 28a: Cutscene Test
add_executable(cutscene_test tests/cutscene_test.cpp engine/animation/Cutscene.cpp engine/animation/AnimationPlayer.cpp)
target_link_libraries(cutscene_test PRIVATE FMEngineCore)
target_compile_options(cutscene_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(cutscene_test PRIVATE
    -fsanitize=address,undefined)

# Step 28b: ClassDB Test
add_executable(classdb_test tests/classdb_test.cpp engine/scripting/ClassDB.cpp)
target_link_libraries(classdb_test PRIVATE FMEngineCore)
target_compile_options(classdb_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(classdb_test PRIVATE
    -fsanitize=address,undefined)

# Step 28c: ScriptServer Test
add_executable(script_server_test tests/script_server_test.cpp engine/scripting/ScriptServer.cpp engine/scripting/ClassDB.cpp)
target_link_libraries(script_server_test PRIVATE FMEngineCore)
target_compile_options(script_server_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(script_server_test PRIVATE
    -fsanitize=address,undefined)

# Step 28d: UI Controls Test
add_executable(ui_controls_test tests/ui_controls_test.cpp)
target_link_libraries(ui_controls_test PRIVATE FMEngineCore)
target_compile_options(ui_controls_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(ui_controls_test PRIVATE
    -fsanitize=address,undefined)

# Step 28e: Tween Test
add_executable(tween_test tests/tween_test.cpp)
target_link_libraries(tween_test PRIVATE FMEngineCore)
target_compile_options(tween_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(tween_test PRIVATE
    -fsanitize=address,undefined)

# Step 28f: Networking RPC & State Sync Test
add_executable(networking_rpc_test tests/networking_rpc_test.cpp engine/core/NetworkingRPC.cpp)
target_link_libraries(networking_rpc_test PRIVATE FMEngineCore)
target_compile_options(networking_rpc_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(networking_rpc_test PRIVATE
    -fsanitize=address,undefined)

add_executable(vehicle_physics_test tests/vehicle_physics_test.cpp engine/physics/VehiclePhysics.cpp)
target_link_libraries(vehicle_physics_test PRIVATE FMEngineCore)
target_compile_options(vehicle_physics_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(vehicle_physics_test PRIVATE
    -fsanitize=address,undefined)

add_executable(input_event_test tests/input_event_test.cpp)
target_link_libraries(input_event_test PRIVATE FMEngineCore)
target_compile_options(input_event_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(input_event_test PRIVATE
    -fsanitize=address,undefined)

add_executable(navmesh3d_test tests/navmesh3d_test.cpp)
target_link_libraries(navmesh3d_test PRIVATE FMEngineCore)
target_compile_options(navmesh3d_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(navmesh3d_test PRIVATE
    -fsanitize=address,undefined)

add_executable(inverse_kinematics_test tests/inverse_kinematics_test.cpp)
target_link_libraries(inverse_kinematics_test PRIVATE FMEngineCore)
target_compile_options(inverse_kinematics_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(inverse_kinematics_test PRIVATE
    -fsanitize=address,undefined)

add_executable(lod_test tests/lod_test.cpp)
target_link_libraries(lod_test PRIVATE FMEngineCore)
target_compile_options(lod_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(lod_test PRIVATE
    -fsanitize=address,undefined)

add_executable(decal_test tests/decal_test.cpp)
target_link_libraries(decal_test PRIVATE FMEngineCore)
target_compile_options(decal_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(decal_test PRIVATE
    -fsanitize=address,undefined)

add_executable(ssr_test tests/ssr_test.cpp)
target_link_libraries(ssr_test PRIVATE FMEngineCore)
target_compile_options(ssr_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(ssr_test PRIVATE
    -fsanitize=address,undefined)

add_executable(gpu_particles_test tests/gpu_particles_test.cpp)
target_link_libraries(gpu_particles_test PRIVATE FMEngineCore)
target_compile_options(gpu_particles_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(gpu_particles_test PRIVATE
    -fsanitize=address,undefined)

add_executable(water_test tests/water_test.cpp)
target_link_libraries(water_test PRIVATE FMEngineCore)
target_compile_options(water_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(water_test PRIVATE
    -fsanitize=address,undefined)

add_executable(volumetric_test tests/volumetric_test.cpp)
target_link_libraries(volumetric_test PRIVATE FMEngineCore)
target_compile_options(volumetric_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(volumetric_test PRIVATE
    -fsanitize=address,undefined)

add_executable(sdf_test tests/sdf_test.cpp)
target_link_libraries(sdf_test PRIVATE FMEngineCore)
target_compile_options(sdf_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(sdf_test PRIVATE
    -fsanitize=address,undefined)

add_executable(sss_test tests/sss_test.cpp)
target_link_libraries(sss_test PRIVATE FMEngineCore)
target_compile_options(sss_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(sss_test PRIVATE
    -fsanitize=address,undefined)

add_executable(hair_test tests/hair_test.cpp)
target_link_libraries(hair_test PRIVATE FMEngineCore)
target_compile_options(hair_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(hair_test PRIVATE
    -fsanitize=address,undefined)

add_executable(contact_shadows_test tests/contact_shadows_test.cpp)
target_link_libraries(contact_shadows_test PRIVATE FMEngineCore)
target_compile_options(contact_shadows_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(contact_shadows_test PRIVATE
    -fsanitize=address,undefined)

add_executable(motion_blur_test tests/motion_blur_test.cpp)
target_link_libraries(motion_blur_test PRIVATE FMEngineCore)
target_compile_options(motion_blur_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(motion_blur_test PRIVATE
    -fsanitize=address,undefined)

add_executable(tone_mapping_test tests/tone_mapping_test.cpp)
target_link_libraries(tone_mapping_test PRIVATE FMEngineCore)
target_compile_options(tone_mapping_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(tone_mapping_test PRIVATE
    -fsanitize=address,undefined)

add_executable(parallax_mapping_test tests/parallax_mapping_test.cpp)
target_link_libraries(parallax_mapping_test PRIVATE FMEngineCore)
target_compile_options(parallax_mapping_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(parallax_mapping_test PRIVATE
    -fsanitize=address,undefined)

add_executable(clear_coat_test tests/clear_coat_test.cpp)
target_link_libraries(clear_coat_test PRIVATE FMEngineCore)
target_compile_options(clear_coat_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(clear_coat_test PRIVATE
    -fsanitize=address,undefined)

add_executable(morph_targets_test tests/morph_targets_test.cpp)
target_link_libraries(morph_targets_test PRIVATE FMEngineCore)
target_compile_options(morph_targets_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(morph_targets_test PRIVATE
    -fsanitize=address,undefined)

add_executable(terrain_erosion_test tests/terrain_erosion_test.cpp)
target_link_libraries(terrain_erosion_test PRIVATE FMEngineCore)
target_compile_options(terrain_erosion_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(terrain_erosion_test PRIVATE
    -fsanitize=address,undefined)

add_executable(depth_of_field_test tests/depth_of_field_test.cpp)
target_link_libraries(depth_of_field_test PRIVATE FMEngineCore)
target_compile_options(depth_of_field_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(depth_of_field_test PRIVATE
    -fsanitize=address,undefined)

add_executable(bloom_test tests/bloom_test.cpp)
target_link_libraries(bloom_test PRIVATE FMEngineCore)
target_compile_options(bloom_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(bloom_test PRIVATE
    -fsanitize=address,undefined)

add_executable(film_grain_test tests/film_grain_test.cpp)
target_link_libraries(film_grain_test PRIVATE FMEngineCore)
target_compile_options(film_grain_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(film_grain_test PRIVATE
    -fsanitize=address,undefined)

add_executable(lens_distortion_test tests/lens_distortion_test.cpp)
target_link_libraries(lens_distortion_test PRIVATE FMEngineCore)
target_compile_options(lens_distortion_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(lens_distortion_test PRIVATE
    -fsanitize=address,undefined)

add_executable(vignette_test tests/vignette_test.cpp)
target_link_libraries(vignette_test PRIVATE FMEngineCore)
target_compile_options(vignette_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(vignette_test PRIVATE
    -fsanitize=address,undefined)

add_executable(gamma_correction_test tests/gamma_correction_test.cpp)
target_link_libraries(gamma_correction_test PRIVATE FMEngineCore)
target_compile_options(gamma_correction_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(gamma_correction_test PRIVATE
    -fsanitize=address,undefined)

add_executable(sharpening_test tests/sharpening_test.cpp)
target_link_libraries(sharpening_test PRIVATE FMEngineCore)
target_compile_options(sharpening_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(sharpening_test PRIVATE
    -fsanitize=address,undefined)

add_executable(color_lut_test tests/color_lut_test.cpp)
target_link_libraries(color_lut_test PRIVATE FMEngineCore)
target_compile_options(color_lut_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(color_lut_test PRIVATE
    -fsanitize=address,undefined)

add_executable(grayscale_test tests/grayscale_test.cpp)
target_link_libraries(grayscale_test PRIVATE FMEngineCore)
target_compile_options(grayscale_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(grayscale_test PRIVATE
    -fsanitize=address,undefined)

add_executable(sepia_test tests/sepia_test.cpp)
target_link_libraries(sepia_test PRIVATE FMEngineCore)
target_compile_options(sepia_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(sepia_test PRIVATE
    -fsanitize=address,undefined)

add_executable(hue_shift_test tests/hue_shift_test.cpp)
target_link_libraries(hue_shift_test PRIVATE FMEngineCore)
target_compile_options(hue_shift_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(hue_shift_test PRIVATE
    -fsanitize=address,undefined)

add_executable(color_balance_test tests/color_balance_test.cpp)
target_link_libraries(color_balance_test PRIVATE FMEngineCore)
target_compile_options(color_balance_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(color_balance_test PRIVATE
    -fsanitize=address,undefined)

add_executable(posterize_test tests/posterize_test.cpp)
target_link_libraries(posterize_test PRIVATE FMEngineCore)
target_compile_options(posterize_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(posterize_test PRIVATE
    -fsanitize=address,undefined)

add_executable(ssao_test tests/ssao_test.cpp)
target_link_libraries(ssao_test PRIVATE FMEngineCore)
target_compile_options(ssao_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(ssao_test PRIVATE
    -fsanitize=address,undefined)

add_executable(temporal_aa_test tests/temporal_aa_test.cpp)
target_link_libraries(temporal_aa_test PRIVATE FMEngineCore)
target_compile_options(temporal_aa_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(temporal_aa_test PRIVATE
    -fsanitize=address,undefined)

add_executable(chromatic_aberration_test tests/chromatic_aberration_test.cpp)
target_link_libraries(chromatic_aberration_test PRIVATE FMEngineCore)
target_compile_options(chromatic_aberration_test PRIVATE
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(chromatic_aberration_test PRIVATE
    -fsanitize=address,undefined)

# --- Dithering Test (Step 29s) ---
add_executable(dithering_test tests/dithering_test.cpp)
target_link_libraries(dithering_test PRIVATE FMEngineCore)
target_compile_options(dithering_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(dithering_test PRIVATE -fsanitize=address,undefined)

# --- Invert Test (Step 29t) ---
add_executable(invert_test tests/invert_test.cpp)
target_link_libraries(invert_test PRIVATE FMEngineCore)
target_compile_options(invert_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(invert_test PRIVATE -fsanitize=address,undefined)

# --- Pixelation Test (Step 29u) ---
add_executable(pixelation_test tests/pixelation_test.cpp)
target_link_libraries(pixelation_test PRIVATE FMEngineCore)
target_compile_options(pixelation_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(pixelation_test PRIVATE -fsanitize=address,undefined)

# --- Scanlines Test (Step 29v) ---
add_executable(scanlines_test tests/scanlines_test.cpp)
target_link_libraries(scanlines_test PRIVATE FMEngineCore)
target_compile_options(scanlines_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(scanlines_test PRIVATE -fsanitize=address,undefined)

# --- Edge Detection Test (Step 29w) ---
add_executable(edge_detection_test tests/edge_detection_test.cpp)
target_link_libraries(edge_detection_test PRIVATE FMEngineCore)
target_compile_options(edge_detection_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(edge_detection_test PRIVATE -fsanitize=address,undefined)

# --- Ray Tracing Test (Step 29x) ---
add_executable(ray_tracing_test tests/ray_tracing_test.cpp)
target_link_libraries(ray_tracing_test PRIVATE FMEngineCore)
target_compile_options(ray_tracing_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(ray_tracing_test PRIVATE -fsanitize=address,undefined)

# Step 29y: Advanced AI System (utility AI, GOAP, perception, nav-mesh agents)
add_executable(advanced_ai_test tests/advanced_ai_test.cpp)
target_link_libraries(advanced_ai_test PRIVATE FMEngineCore)
target_compile_options(advanced_ai_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(advanced_ai_test PRIVATE -fsanitize=address,undefined)

# Step 29z: Gameplay Framework (input actions, player/camera controllers, state machine, game mode, gameplay context)
add_executable(gameplay_framework_test tests/gameplay_framework_test.cpp)
target_link_libraries(gameplay_framework_test PRIVATE FMEngineCore)
target_compile_options(gameplay_framework_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(gameplay_framework_test PRIVATE -fsanitize=address,undefined)

# Step 30a: Custom Input Configuration (runtime rebinding, profiles, persistence)
add_executable(input_configurator_test tests/input_configurator_test.cpp)
target_link_libraries(input_configurator_test PRIVATE FMEngineCore)
target_compile_options(input_configurator_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(input_configurator_test PRIVATE -fsanitize=address,undefined)

# Step 30b: Save/Persistence System (save_system_test already defined above)

# Step 31a: Network Transports (UDP + TCP real socket implementations)
add_executable(network_transports_test tests/network_transports_test.cpp)
target_link_libraries(network_transports_test PRIVATE FMEngineCore)
target_compile_options(network_transports_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(network_transports_test PRIVATE -fsanitize=address,undefined)

# Step 31b: Client-Server Netcode (prediction, reconciliation, interpolation, lag compensation)
add_executable(netcode_test tests/netcode_test.cpp)
target_link_libraries(netcode_test PRIVATE FMEngineCore)
target_compile_options(netcode_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(netcode_test PRIVATE -fsanitize=address,undefined)

# Step 31c: Server Replication / Entity State Synchronization
add_executable(network_replication_test tests/network_replication_test.cpp)
target_link_libraries(network_replication_test PRIVATE FMEngineCore)
target_compile_options(network_replication_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(network_replication_test PRIVATE -fsanitize=address,undefined)

# Step 31d: Procedural Animation & Locomotion System
add_executable(procedural_animation_test tests/procedural_animation_test.cpp)
target_link_libraries(procedural_animation_test PRIVATE FMEngineCore)
target_compile_options(procedural_animation_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(procedural_animation_test PRIVATE -fsanitize=address,undefined)

add_executable(blend_trees_test tests/blend_trees_test.cpp
               engine/animation/AnimationClip.cpp)
target_link_libraries(blend_trees_test PRIVATE FMEngineCore)
target_compile_options(blend_trees_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(blend_trees_test PRIVATE -fsanitize=address,undefined)

add_executable(motion_matching_test tests/motion_matching_test.cpp
               engine/animation/AnimationClip.cpp)
target_link_libraries(motion_matching_test PRIVATE FMEngineCore)
target_compile_options(motion_matching_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(motion_matching_test PRIVATE -fsanitize=address,undefined)

add_executable(retargeting_test tests/retargeting_test.cpp
               engine/animation/AnimationClip.cpp)
target_link_libraries(retargeting_test PRIVATE FMEngineCore)
target_compile_options(retargeting_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(retargeting_test PRIVATE -fsanitize=address,undefined)

add_executable(anim_compression_test tests/anim_compression_test.cpp
               engine/animation/AnimationClip.cpp)
target_link_libraries(anim_compression_test PRIVATE FMEngineCore)
target_compile_options(anim_compression_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(anim_compression_test PRIVATE -fsanitize=address,undefined)

add_executable(render_graph_test tests/render_graph_test.cpp)
target_link_libraries(render_graph_test PRIVATE FMEngineCore)
target_compile_options(render_graph_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(render_graph_test PRIVATE -fsanitize=address,undefined)

add_executable(global_illumination_test tests/global_illumination_test.cpp)
target_link_libraries(global_illumination_test PRIVATE FMEngineCore)
target_compile_options(global_illumination_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(global_illumination_test PRIVATE -fsanitize=address,undefined)

add_executable(anim_events_test tests/anim_events_test.cpp)
target_link_libraries(anim_events_test PRIVATE FMEngineCore)
target_compile_options(anim_events_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(anim_events_test PRIVATE -fsanitize=address,undefined)

add_executable(anim_layers_test tests/anim_layers_test.cpp)
target_link_libraries(anim_layers_test PRIVATE FMEngineCore)
target_compile_options(anim_layers_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(anim_layers_test PRIVATE -fsanitize=address,undefined)

add_executable(dialogue_system_test tests/dialogue_system_test.cpp)
target_link_libraries(dialogue_system_test PRIVATE FMEngineCore)
target_compile_options(dialogue_system_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(dialogue_system_test PRIVATE -fsanitize=address,undefined)

add_executable(inventory_system_test tests/inventory_system_test.cpp)
target_link_libraries(inventory_system_test PRIVATE FMEngineCore)
target_compile_options(inventory_system_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(inventory_system_test PRIVATE -fsanitize=address,undefined)

add_executable(skill_progression_test tests/skill_progression_test.cpp)
target_link_libraries(skill_progression_test PRIVATE FMEngineCore)
target_compile_options(skill_progression_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(skill_progression_test PRIVATE -fsanitize=address,undefined)

add_executable(quest_system_test tests/quest_system_test.cpp)
target_link_libraries(quest_system_test PRIVATE FMEngineCore)
target_compile_options(quest_system_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(quest_system_test PRIVATE -fsanitize=address,undefined)

add_executable(audio_3d_test tests/audio_3d_test.cpp)
target_link_libraries(audio_3d_test PRIVATE FMEngineCore)
target_compile_options(audio_3d_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(audio_3d_test PRIVATE -fsanitize=address,undefined)

add_executable(gameplay_save_test tests/gameplay_save_test.cpp)
target_link_libraries(gameplay_save_test PRIVATE FMEngineCore)
target_compile_options(gameplay_save_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(gameplay_save_test PRIVATE -fsanitize=address,undefined)

add_executable(combat_system_test tests/combat_system_test.cpp)
target_link_libraries(combat_system_test PRIVATE FMEngineCore)
target_compile_options(combat_system_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(combat_system_test PRIVATE -fsanitize=address,undefined)

add_executable(status_effects_test tests/status_effects_test.cpp)
target_link_libraries(status_effects_test PRIVATE FMEngineCore)
target_compile_options(status_effects_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(status_effects_test PRIVATE -fsanitize=address,undefined)

add_executable(weather_environment_test tests/weather_environment_test.cpp)
target_link_libraries(weather_environment_test PRIVATE FMEngineCore)
target_compile_options(weather_environment_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(weather_environment_test PRIVATE -fsanitize=address,undefined)

add_executable(advanced_particle_system_test tests/advanced_particle_system_test.cpp)
target_link_libraries(advanced_particle_system_test PRIVATE FMEngineCore)
target_compile_options(advanced_particle_system_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(advanced_particle_system_test PRIVATE -fsanitize=address,undefined)

add_executable(ragdoll_destruction_test tests/ragdoll_destruction_test.cpp)
target_link_libraries(ragdoll_destruction_test PRIVATE FMEngineCore)
target_compile_options(ragdoll_destruction_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(ragdoll_destruction_test PRIVATE -fsanitize=address,undefined)

add_executable(music_system_test tests/music_system_test.cpp)
target_link_libraries(music_system_test PRIVATE FMEngineCore)
target_compile_options(music_system_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(music_system_test PRIVATE -fsanitize=address,undefined)

add_executable(undo_redo_test tests/undo_redo_test.cpp)
target_link_libraries(undo_redo_test PRIVATE FMEngineCore)
target_compile_options(undo_redo_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(undo_redo_test PRIVATE -fsanitize=address,undefined)

add_executable(scene_manager_system_test tests/scene_manager_system_test.cpp)
target_link_libraries(scene_manager_system_test PRIVATE FMEngineCore)
target_compile_options(scene_manager_system_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(scene_manager_system_test PRIVATE -fsanitize=address,undefined)

add_executable(entity_serialization_test tests/entity_serialization_test.cpp)
target_link_libraries(entity_serialization_test PRIVATE FMEngineCore)
target_compile_options(entity_serialization_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(entity_serialization_test PRIVATE -fsanitize=address,undefined)

add_executable(asset_loader_test tests/asset_loader_test.cpp)
target_link_libraries(asset_loader_test PRIVATE FMEngineCore)
target_compile_options(asset_loader_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(asset_loader_test PRIVATE -fsanitize=address,undefined)

add_executable(debug_console_test tests/debug_console_test.cpp)
target_link_libraries(debug_console_test PRIVATE FMEngineCore)
target_compile_options(debug_console_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(debug_console_test PRIVATE -fsanitize=address,undefined)

add_executable(memory_profiler_test tests/memory_profiler_test.cpp)
target_link_libraries(memory_profiler_test PRIVATE FMEngineCore)
target_compile_options(memory_profiler_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(memory_profiler_test PRIVATE -fsanitize=address,undefined)

add_executable(debug_visualizer_test tests/debug_visualizer_test.cpp)
target_link_libraries(debug_visualizer_test PRIVATE FMEngineCore)
target_compile_options(debug_visualizer_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(debug_visualizer_test PRIVATE -fsanitize=address,undefined)

add_executable(localization_test tests/localization_test.cpp)
target_link_libraries(localization_test PRIVATE FMEngineCore)
target_compile_options(localization_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(localization_test PRIVATE -fsanitize=address,undefined)

add_executable(world_partition_test tests/world_partition_test.cpp)
target_link_libraries(world_partition_test PRIVATE FMEngineCore)
target_compile_options(world_partition_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(world_partition_test PRIVATE -fsanitize=address,undefined)

add_executable(virtual_shadow_map_test tests/virtual_shadow_map_test.cpp)
target_link_libraries(virtual_shadow_map_test PRIVATE FMEngineCore)
target_compile_options(virtual_shadow_map_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(virtual_shadow_map_test PRIVATE -fsanitize=address,undefined)

add_executable(material_instance_test tests/material_instance_test.cpp)
target_link_libraries(material_instance_test PRIVATE FMEngineCore)
target_compile_options(material_instance_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(material_instance_test PRIVATE -fsanitize=address,undefined)

# 
# ============================================================================
# Step 31mm: Script VM (Bytecode Virtual Machine) — Test
# ============================================================================

add_executable(script_vm_test tests/script_vm_test.cpp)
target_link_libraries(script_vm_test PRIVATE FMEngineCore)
target_compile_options(script_vm_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(script_vm_test PRIVATE -fsanitize=address,undefined)

# ============================================================================
# Step 31nn: Replication Graph — Test
# ============================================================================

add_executable(replication_graph_test tests/replication_graph_test.cpp)
target_link_libraries(replication_graph_test PRIVATE FMEngineCore)
target_compile_options(replication_graph_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(replication_graph_test PRIVATE -fsanitize=address,undefined)

# ============================================================================
# Step 31oo: UI Canvas / Widget System — Test
# ============================================================================

add_executable(ui_canvas_test tests/ui_canvas_test.cpp)
target_link_libraries(ui_canvas_test PRIVATE FMEngineCore)
target_compile_options(ui_canvas_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(ui_canvas_test PRIVATE -fsanitize=address,undefined)

# ============================================================================
# Option A: Dedicated Server & Lag Compensation — Test
# ============================================================================

add_executable(dedicated_server_test tests/dedicated_server_test.cpp)
target_link_libraries(dedicated_server_test PRIVATE FMEngineCore)
target_compile_options(dedicated_server_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(dedicated_server_test PRIVATE -fsanitize=address,undefined)

# ============================================================================
# Option B: BVH Ray Tracing Acceleration Structure — Test
# ============================================================================

add_executable(bvh_raytracing_test tests/bvh_raytracing_test.cpp)
target_link_libraries(bvh_raytracing_test PRIVATE FMEngineCore)
target_compile_options(bvh_raytracing_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(bvh_raytracing_test PRIVATE -fsanitize=address,undefined)

# ============================================================================
# Option C: Audio Occlusion & Reverb System — Test
# ============================================================================

add_executable(audio_occlusion_test tests/audio_occlusion_test.cpp)
target_link_libraries(audio_occlusion_test PRIVATE FMEngineCore)
target_compile_options(audio_occlusion_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(audio_occlusion_test PRIVATE -fsanitize=address,undefined)

# ============================================================================
# Option B (GPU): BVH Ray Tracing Acceleration Structure — Test
# ============================================================================

add_executable(bvh_raytracing_gpu_test tests/bvh_raytracing_gpu_test.cpp)
target_link_libraries(bvh_raytracing_gpu_test PRIVATE FMEngineCore)
target_compile_options(bvh_raytracing_gpu_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(bvh_raytracing_gpu_test PRIVATE -fsanitize=address,undefined)

# ============================================================================
# Option E: Utility AI & Perception System — Test
# ============================================================================

add_executable(utility_ai_test tests/utility_ai_test.cpp)
target_link_libraries(utility_ai_test PRIVATE FMEngineCore)
target_compile_options(utility_ai_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(utility_ai_test PRIVATE -fsanitize=address,undefined)

# ============================================================================
# Option N: ECS Archetype Optimization — Test
# ============================================================================

add_executable(archetype_store_test tests/archetype_store_test.cpp)
target_link_libraries(archetype_store_test PRIVATE FMEngineCore)
target_compile_options(archetype_store_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(archetype_store_test PRIVATE -fsanitize=address,undefined)

# ============================================================================
# Option L: GPU Compute Particle Pipeline — Test
# ============================================================================

add_executable(compute_particle_test tests/compute_particle_test.cpp)
target_link_libraries(compute_particle_test PRIVATE FMEngineCore)
target_compile_options(compute_particle_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(compute_particle_test PRIVATE -fsanitize=address,undefined)

# ============================================================================
# Option F: UI Data Binding & Localization — Test
# ============================================================================

add_executable(ui_data_binding_test tests/ui_data_binding_test.cpp)
target_link_libraries(ui_data_binding_test PRIVATE FMEngineCore)
target_compile_options(ui_data_binding_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(ui_data_binding_test PRIVATE -fsanitize=address,undefined)

# ============================================================================
# Option K: Procedural Mesh Generation — Test
# ============================================================================

add_executable(procedural_mesh_test tests/procedural_mesh_test.cpp)
target_link_libraries(procedural_mesh_test PRIVATE FMEngineCore)
target_compile_options(procedural_mesh_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(procedural_mesh_test PRIVATE -fsanitize=address,undefined)

# Option M: Text Rendering Improvements
add_executable(text_rendering_test tests/text_rendering_test.cpp)
target_include_directories(text_rendering_test PRIVATE . engine engine/core engine/ecs engine/ui engine/ai engine/rendering engine/physics engine/platform engine/navigation engine/audio engine/gameplay)
target_compile_options(text_rendering_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -g)

# Option O: Procedural Texture Generation
add_executable(procedural_texture_test tests/procedural_texture_test.cpp)
target_include_directories(procedural_texture_test PRIVATE . engine engine/core engine/ecs engine/ui engine/ai engine/rendering engine/physics engine/platform engine/navigation engine/audio engine/gameplay)
target_compile_options(procedural_texture_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -g)

# Option P: SDF Text Rendering
add_executable(sdf_text_test tests/sdf_text_test.cpp)
target_include_directories(sdf_text_test PRIVATE . engine engine/core engine/ecs engine/ui engine/ai engine/rendering engine/physics engine/platform engine/navigation engine/audio engine/gameplay)
target_compile_options(sdf_text_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -g)

# Option Q: Audio Voice Management
add_executable(audio_voice_manager_test tests/audio_voice_manager_test.cpp)
target_include_directories(audio_voice_manager_test PRIVATE . engine engine/core engine/ecs engine/ui engine/ai engine/rendering engine/physics engine/platform engine/navigation engine/audio engine/gameplay)
target_compile_options(audio_voice_manager_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -g)

# Option R: 3D Camera Shake & Impulse System
add_executable(camera_shake_test tests/camera_shake_test.cpp)
target_include_directories(camera_shake_test PRIVATE . engine engine/core engine/ecs engine/ui engine/ai engine/rendering engine/physics engine/platform engine/navigation engine/audio engine/gameplay)
target_compile_options(camera_shake_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -g)

# Option S: Catmull-Rom Spline System
add_executable(catmull_rom_test tests/catmull_rom_test.cpp)
target_include_directories(catmull_rom_test PRIVATE . engine engine/core engine/ecs engine/ui engine/ai engine/rendering engine/math engine/physics engine/platform engine/navigation engine/audio engine/gameplay)
target_compile_options(catmull_rom_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -g)

# Option T: Mesh Merging & Batching
add_executable(mesh_merger_test tests/mesh_merger_test.cpp)
target_include_directories(mesh_merger_test PRIVATE . engine engine/core engine/ecs engine/ui engine/ai engine/rendering engine/math engine/physics engine/platform engine/navigation engine/audio engine/gameplay)
target_compile_options(mesh_merger_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -g)

# Option U: 2D Lighting & Shadow System
add_executable(light2d_test tests/light2d_test.cpp)
target_include_directories(light2d_test PRIVATE . engine engine/core engine/ecs engine/ui engine/ai engine/rendering engine/math engine/physics engine/platform engine/navigation engine/audio engine/gameplay)
target_compile_options(light2d_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -g)

# Option V: 2D Skeletal Animation System
add_executable(skeleton2d_test tests/skeleton2d_test.cpp)
target_include_directories(skeleton2d_test PRIVATE . engine engine/core engine/ecs engine/ui engine/ai engine/rendering engine/math engine/physics engine/platform engine/navigation engine/audio engine/gameplay engine/animation)
target_compile_options(skeleton2d_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -g)

# Option W: Procedural World & Level Generation
add_executable(procedural_world_test tests/procedural_world_test.cpp)
target_include_directories(procedural_world_test PRIVATE . engine engine/core engine/ecs engine/ui engine/ai engine/rendering engine/math engine/physics engine/platform engine/navigation engine/audio engine/gameplay engine/animation)
target_compile_options(procedural_world_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -g)

# Option X: GPU-Driven Rendering & Indirect Draw
add_executable(gpu_driven_renderer_test tests/gpu_driven_renderer_test.cpp)
target_include_directories(gpu_driven_renderer_test PRIVATE . engine engine/core engine/ecs engine/ui engine/ai engine/rendering engine/math engine/physics engine/platform engine/navigation engine/audio engine/gameplay engine/animation)
target_compile_options(gpu_driven_renderer_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -g)


# Option Y: NavMeshAgent & Steering Behavior System
add_executable(navmesh_agent_test tests/navmesh_agent_test.cpp)
target_include_directories(navmesh_agent_test PRIVATE . engine engine/core engine/ecs engine/ui engine/ai engine/rendering engine/math engine/physics engine/platform engine/navigation engine/audio engine/gameplay engine/animation)
target_compile_options(navmesh_agent_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -g)

# Option Z: GPU Hi-Z Occlusion Culling
add_executable(hiz_occlusion_test tests/hiz_occlusion_test.cpp)
target_include_directories(hiz_occlusion_test PRIVATE . engine engine/core engine/ecs engine/ui engine/ai engine/rendering engine/math engine/physics engine/platform engine/navigation engine/audio engine/gameplay engine/animation)
target_compile_options(hiz_occlusion_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -g)

# Option AA: Optimized Cloth Simulation System
add_executable(cloth_simulation_test tests/cloth_simulation_test.cpp)
target_include_directories(cloth_simulation_test PRIVATE . engine engine/core engine/ecs engine/ui engine/ai engine/rendering engine/math engine/physics engine/platform engine/navigation engine/audio engine/gameplay engine/animation)
target_compile_options(cloth_simulation_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -g)

# Option AB: GPU Fluid Simulation System (SPH)
add_executable(fluid_simulation_test tests/fluid_simulation_test.cpp)
target_compile_options(fluid_simulation_test PRIVATE -Wno-unused-variable)
target_include_directories(fluid_simulation_test PRIVATE engine engine/core engine/rendering engine/math engine/physics)
add_test(NAME fluid_simulation_test COMMAND fluid_simulation_test)

# Option AC: GPU Path Tracing Renderer
add_executable(path_tracing_test tests/path_tracing_test.cpp)
target_include_directories(path_tracing_test PRIVATE engine engine/core engine/rendering engine/math engine/physics)
add_test(NAME path_tracing_test COMMAND path_tracing_test)

# ============================================================================
# SceneRenderer: Unified Render Pipeline
# (Godot RendererSceneRender / Unreal renderer+RDG / Unity SRP Render)
# ============================================================================
add_executable(scene_renderer_test tests/scene_renderer_test.cpp
               engine/rhi/null/NullBackend.cpp
               engine/rhi/BackendFactory.cpp)
target_link_libraries(scene_renderer_test PRIVATE FMEngineCore)
target_compile_options(scene_renderer_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(scene_renderer_test PRIVATE -fsanitize=address,undefined)

# ============================================================================
# Shader Compilation Pipeline
# (Godot shader_preprocessor / shader_compiler / rendering_shader_container)
# ============================================================================
add_executable(shader_pipeline_test tests/shader_pipeline_test.cpp)
target_link_libraries(shader_pipeline_test PRIVATE FMEngineCore)
target_compile_options(shader_pipeline_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(shader_pipeline_test PRIVATE -fsanitize=address,undefined)

# ============================================================================
# Async Compute Scheduler
# (Unreal RDG / Unity Render Graph / Godot RenderingDeviceGraph)
# ============================================================================
add_executable(compute_scheduler_test tests/compute_scheduler_test.cpp
               engine/rhi/null/NullBackend.cpp
               engine/rhi/BackendFactory.cpp)
target_link_libraries(compute_scheduler_test PRIVATE FMEngineCore)
target_compile_options(compute_scheduler_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(compute_scheduler_test PRIVATE -fsanitize=address,undefined)

# ============================================================================
# Godot Core Ports — Phase 3 (14 core components)
# Callable, RefCounted, NodePath, Curve, Timer, ConfigFile, FileAccess,
# Resource, MessageQueue, WorkerThreadPool, HTTPClient, PackedScene,
# AnimationMixer, AnimationBlendSpace1D
# ============================================================================
add_executable(godot_core_test tests/godot_core_test.cpp)
target_link_libraries(godot_core_test PRIVATE FMEngineCore)
target_compile_options(godot_core_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(godot_core_test PRIVATE -fsanitize=address,undefined)

# ============================================================================
# Godot Core Ports — Batch 2 (7 core subsystems)
# StringName, Dictionary, OS, Memory, Time, Regex, PackedArrays
# ============================================================================
add_executable(godot_core2_test tests/godot_core2_test.cpp)
target_link_libraries(godot_core2_test PRIVATE FMEngineCore)
target_compile_options(godot_core2_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(godot_core2_test PRIVATE -fsanitize=address,undefined)

# ============================================================================
# Godot Core Ports — Batch 3 (5 core subsystems)
# Array, StringBuilder, StringBuffer, IPAddress, Logger
# ============================================================================
add_executable(godot_core3_test tests/godot_core3_test.cpp)
target_link_libraries(godot_core3_test PRIVATE FMEngineCore)
target_compile_options(godot_core3_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(godot_core3_test PRIVATE -fsanitize=address,undefined)

# ============================================================================
# Godot Core Ports — Batch 4 (2 core subsystems)
# DirAccess, UndoRedo
# ============================================================================
add_executable(godot_core4_test tests/godot_core4_test.cpp)
target_link_libraries(godot_core4_test PRIVATE FMEngineCore)
target_compile_options(godot_core4_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(godot_core4_test PRIVATE -fsanitize=address,undefined)

# ============================================================================
# Godot Core Ports — Batch 5 (3 core subsystems)
# PropertyInfo, Marshalls, XMLParser
# ============================================================================
add_executable(godot_core5_test tests/godot_core5_test.cpp)
target_link_libraries(godot_core5_test PRIVATE FMEngineCore)
target_compile_options(godot_core5_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(godot_core5_test PRIVATE -fsanitize=address,undefined)

# ============================================================================
# Godot Core Ports — Batch 6 (2 core subsystems)
# ErrorList, StreamPeer
# ============================================================================
add_executable(godot_core6_test tests/godot_core6_test.cpp)
target_link_libraries(godot_core6_test PRIVATE FMEngineCore)
target_compile_options(godot_core6_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(godot_core6_test PRIVATE -fsanitize=address,undefined)

# ============================================================================
# Godot Core Ports — Batch 7 (1 core subsystem)
# MethodInfo
# ============================================================================
add_executable(godot_core7_test tests/godot_core7_test.cpp)
target_link_libraries(godot_core7_test PRIVATE FMEngineCore)
target_compile_options(godot_core7_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(godot_core7_test PRIVATE -fsanitize=address,undefined)

# ============================================================================
# Godot Core Ports — Batch 8 (2 core subsystems)
# ScriptBacktrace, FileAccessMemory
# ============================================================================
add_executable(godot_core8_test tests/godot_core8_test.cpp)
target_link_libraries(godot_core8_test PRIVATE FMEngineCore)
target_compile_options(godot_core8_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(godot_core8_test PRIVATE -fsanitize=address,undefined)

# ============================================================================
# FM Script v2 — GDScript-referenced parser/analyzer/codegen fixes + runtime
# interpreter (engine/scripting/ScriptInterpreter.h)
# ============================================================================
add_executable(fm_script_v2_test tests/fm_script_v2_test.cpp)
target_link_libraries(fm_script_v2_test PRIVATE FMEngineCore)
target_compile_options(fm_script_v2_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wall -Wextra)
target_link_options(fm_script_v2_test PRIVATE -fsanitize=address,undefined)

# FM Flow execution pins — flow-stack executor ported from Godot VisualScript
add_executable(flow_exec_test tests/flow_exec_test.cpp)
target_link_libraries(flow_exec_test PRIVATE FMEngineCore)
target_compile_options(flow_exec_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
target_link_options(flow_exec_test PRIVATE -fsanitize=address,undefined)

# FM Flow — features ported from Orchestrator / LiteGraph / Rete / node-blueprint
# / xyflow (see docs/FM_FLOW_GAP_MATRIX.md)
add_executable(flow_blueprint_test tests/flow_blueprint_test.cpp)
target_link_libraries(flow_blueprint_test PRIVATE FMEngineCore)
target_compile_options(flow_blueprint_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
target_link_options(flow_blueprint_test PRIVATE -fsanitize=address,undefined)

# Class reference system — Godot doc pipeline (doc_data / doc_tools /
# doc_status.py / make_rst.py / --doctool). Set FM_GODOT_DOC to a list of
# Godot doc_classes folders to also run the Godot corpus round-trip check.
add_executable(doc_data_test tests/doc_data_test.cpp engine/scripting/ClassDB.cpp)
target_link_libraries(doc_data_test PRIVATE FMEngineCore)
target_compile_options(doc_data_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
target_link_options(doc_data_test PRIVATE -fsanitize=address,undefined)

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
target_compile_options(drivers_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
target_link_options(drivers_test PRIVATE -fsanitize=address,undefined)

# Godot drivers/unix + drivers/windows (part 2): Hashing, PlatformPath,
# FileAccess(+Pipe/Pack/Memory), DirAccess, OS (processes, env, locale, time,
# system info) and Thread. One header-only implementation per file, both
# POSIX and Win32 paths.
add_executable(drivers_os_test tests/drivers_os_test.cpp)
target_link_libraries(drivers_os_test PRIVATE FMEngineCore Threads::Threads)
if(WIN32)
    target_link_libraries(drivers_os_test PRIVATE ws2_32 advapi32)
endif()
target_compile_options(drivers_os_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
target_link_options(drivers_os_test PRIVATE -fsanitize=address,undefined)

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
target_compile_options(net_socket_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
target_link_options(net_socket_test PRIVATE -fsanitize=address,undefined)

# FM Flow — the last three open Blueprint features (docs/FM_FLOW_GAP_MATRIX.md
# rows 19-21): function graphs (FlowFunctions.h), split struct pins and node
# reconstruction with orphaned pins.
add_executable(flow_functions_test tests/flow_functions_test.cpp)
target_link_libraries(flow_functions_test PRIVATE FMEngineCore)
target_compile_options(flow_functions_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
target_link_options(flow_functions_test PRIVATE -fsanitize=address,undefined)

# FM Flow — macros (inlined at compile time: latent nodes, per-instance state,
# several exec pins, locals) and function/macro libraries shared across graphs
# (docs/FM_FLOW_GAP_MATRIX.md rows 22-23).
add_executable(flow_macros_test tests/flow_macros_test.cpp)
target_link_libraries(flow_macros_test PRIVATE FMEngineCore)
target_compile_options(flow_macros_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
target_link_options(flow_macros_test PRIVATE -fsanitize=address,undefined)

# FM Flow pin-level editor UI: split / orphaned pins, context actions,
# undoable pin edits, port hot zones, bezier wires (FlowPinUI.h).
add_executable(flow_pin_ui_test tests/flow_pin_ui_test.cpp)
target_link_libraries(flow_pin_ui_test PRIVATE FMEngineCore)
target_compile_options(flow_pin_ui_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
target_link_options(flow_pin_ui_test PRIVATE -fsanitize=address,undefined)

# PC & Web Project Manager, starter templates, and WorldEnvironment host sync.
add_executable(project_manager_test tests/project_manager_test.cpp)
target_link_libraries(project_manager_test PRIVATE FMEngineCore)
target_compile_options(project_manager_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
target_link_options(project_manager_test PRIVATE -fsanitize=address,undefined)

# WorldEnvironment, Sky, Sun Sync, GI multi-bounce & PathTracing state tests.
add_executable(environment_state_test tests/environment_state_test.cpp engine/rendering/ProceduralSky.cpp)
target_link_libraries(environment_state_test PRIVATE FMEngineCore)
target_compile_options(environment_state_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
target_link_options(environment_state_test PRIVATE -fsanitize=address,undefined)

# LayeredMaterial (TextureCraft/MaterialCraft-style layer stack + MaterialNodes WGSL) tests.
add_executable(layered_material_test tests/layered_material_test.cpp engine/rhi/null/NullBackend.cpp)
target_link_libraries(layered_material_test PRIVATE FMEngineCore)
target_compile_options(layered_material_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
target_link_options(layered_material_test PRIVATE -fsanitize=address,undefined)



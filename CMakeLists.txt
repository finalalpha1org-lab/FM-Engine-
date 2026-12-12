cmake_minimum_required(VERSION 3.16)

# FM Engine — root build skeleton.
# Builds the engine core (header-first for now) and a small
# demo/smoke-test app that exercises the engine body.
project(FMEngine LANGUAGES CXX)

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
    ${CMAKE_CURRENT_SOURCE_DIR}/engine/core
    ${CMAKE_CURRENT_SOURCE_DIR}/engine/platform
    ${CMAKE_CURRENT_SOURCE_DIR}/engine/ecs
    ${CMAKE_CURRENT_SOURCE_DIR}/engine/rhi
    ${CMAKE_CURRENT_SOURCE_DIR}/shared
)

# ---- Demo / smoke-test application --------------------------------------
add_executable(fm_engine_demo main.cpp)
target_link_libraries(fm_engine_demo PRIVATE FMEngineCore)

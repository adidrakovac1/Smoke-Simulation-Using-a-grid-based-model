cmake_minimum_required(VERSION 3.26)
project(SmokeGpu VERSION 0.1.0 LANGUAGES C CXX)

# GPU implementation of the smoke simulation (decisions D27, D28; GPU/README.md).
#
# This is a SEPARATE project with its own build folder:
#   cmake -S GPU -B GPU/build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
#   cmake --build GPU/build --parallel
#
# Rules (D28):
#   - nothing in Solver/, Integration/ or Renderer/ is changed for the GPU part;
#   - from Solver/ only the PUBLIC headers (Solver/include/smoke) are read, so the GPU version simulates
#     the same thing (same parameters, grid size, obstacles, timings) as the CPU reference;
#   - glad (OpenGL loader) is compiled from Renderer/external/glad by path; the file is only read;
#   - the CPU solver is linked only by the later comparison/benchmark programs (GPU/README.md, G2/G3),
#     never by the GPU solver library itself.
#
# Technology: OpenGL 4.3 compute shaders (D28). macOS stops at OpenGL 4.1 (no compute shaders), so on a Mac
# the library still builds, but the programs report at run time that the GPU part cannot run there.
# A Metal version for macOS is an open point: PROVJERITI (GPU/metal/README.md).

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(SMOKE_REPO_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)

option(SMOKE_GPU_BUILD_CHECK "Build smoke_gpu_check (can this computer run the GPU part?)" ON)

if(APPLE)
  message(STATUS "smoke_gpu: macOS has OpenGL 4.1 only, compute shaders (4.3) are not available. "
                 "The GPU programs build but will not run here. Metal: PROVJERITI (GPU/metal/README.md)")
endif()

# --- Dependencies -----------------------------------------------------------------------------------------
# GLFW: the same library and version the Renderer uses (Renderer/CMakeLists.txt), so no new dependency.
# It is needed only to create an OpenGL context (an invisible window) for the compute shaders.
include(FetchContent)
set(FETCHCONTENT_BASE_DIR "${CMAKE_BINARY_DIR}/_deps")
FetchContent_Declare(glfw
  GIT_REPOSITORY https://github.com/glfw/glfw.git
  GIT_TAG        3.4
  GIT_SHALLOW    TRUE
)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS    OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_DOCS     OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL        OFF CACHE BOOL "" FORCE)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(GLFW_BUILD_WAYLAND OFF CACHE BOOL "" FORCE)
endif()
FetchContent_MakeAvailable(glfw)

find_package(OpenGL REQUIRED)

# glad: generated for OpenGL 4.6 core, so it already contains the compute shader functions.
add_library(smoke_gpu_glad STATIC ${SMOKE_REPO_ROOT}/Renderer/external/glad/src/glad.c)
target_include_directories(smoke_gpu_glad PUBLIC ${SMOKE_REPO_ROOT}/Renderer/external/glad/include)

# Public headers of the CPU solver (GridSize, SmokeParams, DensityView, StepTimings, ...): headers only.
add_library(smoke_cpu_headers INTERFACE)
target_include_directories(smoke_cpu_headers INTERFACE ${SMOKE_REPO_ROOT}/Solver/include)

function(smoke_gpu_set_warnings target)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /EHsc)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
  endif()
endfunction()

# --- GPU solver library -------------------------------------------------------------------------------------
add_library(smoke_gpu STATIC
  src/GpuContext.cpp
  src/ComputeProgram.cpp
  src/GpuSolver.cpp
)
target_include_directories(smoke_gpu PUBLIC include PRIVATE src)
target_link_libraries(smoke_gpu PUBLIC smoke_cpu_headers smoke_gpu_glad glfw OpenGL::GL)
# Shaders are read from the source folder at run time (as in Integration/): a shader edit needs no rebuild.
target_compile_definitions(smoke_gpu PUBLIC SMOKE_GPU_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
smoke_gpu_set_warnings(smoke_gpu)

# --- G0: smoke_gpu_check ------------------------------------------------------------------------------------
if(SMOKE_GPU_BUILD_CHECK)
  add_executable(smoke_gpu_check apps/gpu_check/main.cpp)
  target_link_libraries(smoke_gpu_check PRIVATE smoke_gpu)
  smoke_gpu_set_warnings(smoke_gpu_check)
  if(MINGW)
    # Static C++ runtime, as the Solver programs: starts without MSYS2 on PATH.
    target_link_options(smoke_gpu_check PRIVATE -static)
  endif()
endif()

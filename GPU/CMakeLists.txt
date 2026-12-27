cmake_minimum_required(VERSION 3.26)
project(SmokeGpu VERSION 0.1.0 LANGUAGES C CXX)

# GPU implementation of the smoke simulation (decisions D27, D28, D29; GPU/README.md).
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
# Technology: OpenGL only (D29). With OpenGL 4.3+ (Windows, Linux) the stages run as compute shaders; macOS
# stops at OpenGL 4.1, so there the same formulas run as fragment shaders. The path is chosen at run time.

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(SMOKE_REPO_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)

option(SMOKE_GPU_BUILD_CHECK "Build smoke_gpu_check (can this computer run the GPU part?)" ON)

# --- Dependencies -----------------------------------------------------------------------------------------
# With the visualization (G4) the whole Renderer project is added first, unchanged: it brings RendererLib and its
# libraries (GLFW and glad too). EXCLUDE_FROM_ALL: its TestApp, the CPU version, is not built here.
option(SMOKE_GPU_BUILD_VIZ "Build smoke_gpu_viz: the smoke scenes drawn by the Renderer, simulated on the GPU" OFF)
set(FETCHCONTENT_BASE_DIR "${CMAKE_BINARY_DIR}/_deps")
if(SMOKE_GPU_BUILD_VIZ)
  add_subdirectory(${SMOKE_REPO_ROOT}/Renderer ${CMAKE_BINARY_DIR}/renderer EXCLUDE_FROM_ALL)
  add_library(smoke_gpu_glad ALIAS glad)
else()
  # GLFW: the same library and version the Renderer uses (Renderer/CMakeLists.txt), so no new dependency.
  # It is needed only to create an OpenGL context (an invisible window) for the shaders.
  include(FetchContent)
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
  # glad: generated for OpenGL 4.6 core, so it already contains the compute shader functions.
  add_library(smoke_gpu_glad STATIC ${SMOKE_REPO_ROOT}/Renderer/external/glad/src/glad.c)
  target_include_directories(smoke_gpu_glad PUBLIC ${SMOKE_REPO_ROOT}/Renderer/external/glad/include)
endif()

find_package(OpenGL REQUIRED)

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
  src/FieldTexture.cpp
  src/GridKernel.cpp
  src/Multigrid.cpp
  src/TemperatureProbes.cpp
  src/GpuSolver.cpp
)
target_include_directories(smoke_gpu PUBLIC include PRIVATE src)
target_link_libraries(smoke_gpu PUBLIC smoke_cpu_headers smoke_gpu_glad glfw OpenGL::GL)
# Shaders are read from the source folder at run time (as in Integration/): a shader edit needs no rebuild.
target_compile_definitions(smoke_gpu PUBLIC SMOKE_GPU_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
smoke_gpu_set_warnings(smoke_gpu)

# --- G0: smoke_gpu_check ------------------------------------------------------------------------------------
if(SMOKE_GPU_BUILD_CHECK)
  # Voxelizer.cpp (read only): ObstacleGrid::resize is defined there.
  add_executable(smoke_gpu_check apps/gpu_check/main.cpp ${SMOKE_REPO_ROOT}/Solver/src/Voxelizer.cpp)
  target_link_libraries(smoke_gpu_check PRIVATE smoke_gpu)
  target_include_directories(smoke_gpu_check PRIVATE src)  # the check tests the internal building blocks too
  smoke_gpu_set_warnings(smoke_gpu_check)
  if(MINGW)
    # Static C++ runtime, as the Solver programs: starts without MSYS2 on PATH.
    target_link_options(smoke_gpu_check PRIVATE -static)
  endif()
endif()

# --- G3: smoke_gpu_compare ----------------------------------------------------------------------------------
# The CPU solver is built from its own folder, unchanged, only as the reference (D28).
option(SMOKE_GPU_BUILD_COMPARE "Build smoke_gpu_compare (GPU result against the CPU reference)" ON)
if(SMOKE_GPU_BUILD_COMPARE)
  if(NOT TARGET smoke_solver)
    foreach(part CLI TESTS BENCH LAB PROF)
      set(SMOKE_BUILD_${part} OFF CACHE BOOL "" FORCE)
    endforeach()
    add_subdirectory(${SMOKE_REPO_ROOT}/Solver ${CMAKE_BINARY_DIR}/smoke-solver EXCLUDE_FROM_ALL)
  endif()
  add_executable(smoke_gpu_compare apps/gpu_compare/main.cpp scenes/Building.cpp)
  target_include_directories(smoke_gpu_compare PRIVATE scenes)
  target_link_libraries(smoke_gpu_compare PRIVATE smoke_gpu smoke_solver)
  smoke_gpu_set_warnings(smoke_gpu_compare)
  if(MINGW)
    target_link_options(smoke_gpu_compare PRIVATE -static)
  endif()
endif()

# --- G5: smoke_gpu_pressure ---------------------------------------------------------------------------------
# Error against time of the pressure solvers on the GPU (D30). The mesh readers are only for the house scenario.
add_executable(smoke_gpu_pressure
  apps/gpu_pressure/main.cpp
  scenes/Building.cpp
  ${SMOKE_REPO_ROOT}/Solver/src/Voxelizer.cpp
  ${SMOKE_REPO_ROOT}/Solver/src/ObjLoader.cpp
)
target_include_directories(smoke_gpu_pressure PRIVATE scenes)
target_link_libraries(smoke_gpu_pressure PRIVATE smoke_gpu)
target_compile_definitions(smoke_gpu_pressure PRIVATE SMOKE_HOUSE_DIR="${SMOKE_REPO_ROOT}/Integration/assets/house")
smoke_gpu_set_warnings(smoke_gpu_pressure)
if(MINGW)
  target_link_options(smoke_gpu_pressure PRIVATE -static)
endif()

# --- D43: smoke_gpu_duct ------------------------------------------------------------------------------------
# Flow in the ventilation ducts of the building: is it the same in every section, does the duct leak?
add_executable(smoke_gpu_duct apps/gpu_duct/main.cpp scenes/Building.cpp ${SMOKE_REPO_ROOT}/Solver/src/Voxelizer.cpp)
target_include_directories(smoke_gpu_duct PRIVATE scenes)
target_link_libraries(smoke_gpu_duct PRIVATE smoke_gpu)
smoke_gpu_set_warnings(smoke_gpu_duct)
if(MINGW)
  target_link_options(smoke_gpu_duct PRIVATE -static)
endif()

# --- G4: smoke_gpu_viz --------------------------------------------------------------------------------------
# The scenes of the CPU visualization (Integration/, read only) compiled a second time, against
# viz/include/smoke/SmokeSolver.h: the same class name and methods, but the work goes to GpuSolver. viz/include comes
# first in the search path, so it replaces that header, smokeviz/Texture3D.h and smokeviz/VolumeRaymarchPass.h.
if(SMOKE_GPU_BUILD_VIZ)
  set(SMOKE_INTEGRATION ${SMOKE_REPO_ROOT}/Integration)
  set(SMOKE_SCENE_SOURCES SmokeScene SmokeVolume SmokeSystem MeshBuild SceneObject HouseScene HouseSceneUI
                          BoxOutline ObstacleObject SmokeUI Screenshot)
  list(TRANSFORM SMOKE_SCENE_SOURCES PREPEND ${SMOKE_INTEGRATION}/src/)
  list(TRANSFORM SMOKE_SCENE_SOURCES APPEND .cpp)
  add_executable(smoke_gpu_viz
    viz/src/main.cpp
    viz/src/BuildingScene.cpp
    viz/src/BuildingObjects.cpp
    viz/src/BuildingSceneUI.cpp
    scenes/Building.cpp
    viz/src/SmokeSolver.cpp
    viz/src/Texture3D.cpp
    viz/src/VolumeRaymarchPass.cpp  # instead of the one in Integration/: draws the colours too (D32)
    ${SMOKE_SCENE_SOURCES}
    # Mesh loading and mesh -> cells: preparation before the simulation, not a part of the CPU step.
    ${SMOKE_REPO_ROOT}/Solver/src/Voxelizer.cpp
    ${SMOKE_REPO_ROOT}/Solver/src/ObjLoader.cpp
  )
  # src: the light of the smoke (D34) is computed with GridKernel and FieldTexture.
  target_include_directories(smoke_gpu_viz BEFORE PRIVATE viz/include scenes src)
  target_include_directories(smoke_gpu_viz PRIVATE ${SMOKE_INTEGRATION}/include)
  target_link_libraries(smoke_gpu_viz PRIVATE smoke_gpu RendererLib)
  target_compile_definitions(smoke_gpu_viz PRIVATE
    SMOKE_SHADER_DIR="${SMOKE_INTEGRATION}/shaders"
    SMOKE_GPU_VIZ_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/viz/shaders"
    SMOKE_ASSET_DIR="${SMOKE_INTEGRATION}/assets"
    SMOKE_RENDERER_DIR="${SMOKE_REPO_ROOT}/Renderer"
  )
endif()

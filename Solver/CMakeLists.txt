cmake_minimum_required(VERSION 3.20)
project(SmokeSolver VERSION 0.1.0 LANGUAGES CXX)

find_package(Threads REQUIRED)

# Solver is a standalone project: no OpenGL, no GLFW, no GLM, no Renderer headers.
# The solver library itself has no third-party dependencies. The tests use doctest, vendored as a
# single header in third_party/doctest (decision D5): nothing is downloaded at configure time.
# See docs/plan/ARCHITECTURE.md.

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Measurements are meaningless without optimisation, so Release is the default.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(SMOKE_BUILD_CLI   "Build the console program smoke_cli" ON)
option(SMOKE_BUILD_TESTS "Build the tests (smoke_tests)"       ON)
option(SMOKE_BUILD_BENCH "Build the benchmark (smoke_bench)"   ON)
option(SMOKE_BUILD_LAB   "Build smoke_lab (side-by-side kernel versions)" ON)
option(SMOKE_DISABLE_VECTORIZATION "Build the B0 scalar baseline" OFF)
option(SMOKE_BUILD_PROF  "Build smoke_prof (steady workload for a sampling profiler)" ON)
option(SMOKE_PROFILE_BUILD "Add debug symbols and frame pointers for profiling (use a separate build folder)" OFF)

# Profile build (docs/plan/EXECUTION_PLAN.md, P1): the Release options plus
#   -g                       debug symbols, so the profiler can show function names and source lines;
#   -fno-omit-frame-pointer  keeps RBP as the frame pointer, so the profiler can walk the call stack.
# -g alone does not change the generated code; keeping the frame pointer takes one register away, so this
# build is only for FINDING hot spots. Speedups (S, delta) are always measured on the normal Release build.
#   cmake -S Solver -B Solver/build-prof -G "MinGW Makefiles" -DSMOKE_PROFILE_BUILD=ON
if(SMOKE_PROFILE_BUILD)
  if(MSVC)
    add_compile_options(/Zi /Oy-)
    add_link_options(/DEBUG)
  else()
    add_compile_options(-g -fno-omit-frame-pointer)
  endif()
  message(STATUS "smoke_solver: PROFILE build (-g -fno-omit-frame-pointer); do not use for S/delta measurements")
endif()

# Reference build rules (docs/plan/ARCHITECTURE.md, section 5):
#   - no -ffast-math  (changes results)
#   - no -march=native (teammates have different CPUs; SIMD flags are added per file later)
function(smoke_set_warnings target)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /EHsc)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
  endif()
endfunction()

if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  set(SMOKE_NO_VECTORIZE_FLAGS "-fno-tree-vectorize")
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  set(SMOKE_NO_VECTORIZE_FLAGS "-fno-vectorize;-fno-slp-vectorize")
else()
  set(SMOKE_NO_VECTORIZE_FLAGS "")
endif()

set_source_files_properties(demo/m3_b0.cpp PROPERTIES COMPILE_OPTIONS "${SMOKE_NO_VECTORIZE_FLAGS}")

add_library(smoke_solver STATIC
  src/SmokeSolver.cpp
  src/Field3D.cpp
  src/DiagnosticsCompute.cpp
  src/stages/Sources.cpp
  src/stages/Forces.cpp
  src/stages/Advection.cpp
  src/stages/Projection.cpp
  src/stages/JacobiWavefront.cpp
  src/stages/RedBlack.cpp
  src/stages/Boundary.cpp
  src/stages/Obstacles.cpp
  src/Voxelizer.cpp
  src/ObjLoader.cpp
  src/CpuFeatures.cpp
)

# AVX2 kernels (lab techniques T15/T16, docs/plan/OPTIMIZATION.md): only the *_avx2.cpp files get the AVX2
# flag, so the program still runs on any x86-64 CPU; the choice is made at run time (CpuFeatures.h).
# B0 (SMOKE_DISABLE_VECTORIZATION) keeps them out, so B0 stays "no vectorization".
option(SMOKE_ENABLE_AVX2 "Build AVX2 kernels with a run-time CPU check (x86 only)" ON)
string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" SMOKE_CPU)
if(SMOKE_ENABLE_AVX2 AND NOT SMOKE_DISABLE_VECTORIZATION AND SMOKE_CPU MATCHES "^(x86_64|amd64|x64|i[3-6]86)$")
  set(SMOKE_AVX2_SOURCES src/stages/Projection_avx2.cpp src/stages/Advection_avx2.cpp src/stages/Forces_avx2.cpp
                         src/stages/Advection_gather_avx2.cpp)
  target_sources(smoke_solver PRIVATE ${SMOKE_AVX2_SOURCES})
  if(MSVC)
    set_source_files_properties(${SMOKE_AVX2_SOURCES} PROPERTIES COMPILE_OPTIONS "/arch:AVX2")
  else()
    set_source_files_properties(${SMOKE_AVX2_SOURCES} PROPERTIES COMPILE_OPTIONS "-mavx2")
  endif()
  if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    # M4-017: g++'s cost model picks 4-float vectors for the fused advection rows (advectRow2/3) even with
    # -mavx2; "unlimited" lets it use 8 floats. Same arithmetic, so the result does not change.
    set_property(SOURCE src/stages/Advection_avx2.cpp APPEND PROPERTY COMPILE_OPTIONS "-fvect-cost-model=unlimited")
    option(SMOKE_ADVECTION_NO_GATHER "D19 experiment: build the AVX2 advection without vgatherdps" OFF)
    if(SMOKE_ADVECTION_NO_GATHER)
      set_property(SOURCE src/stages/Advection_avx2.cpp APPEND PROPERTY COMPILE_OPTIONS "-mno-gather")
    endif()
  endif()
  target_compile_definitions(smoke_solver PRIVATE SMOKE_HAS_AVX2_BINARY=1)
  # D19: hand-written AVX2 advection with vgatherdps (Advection_gather_avx2.cpp). OFF: on PC-2 (Zen 3) it is
  # ~35% SLOWER than g++'s emulated gather (PERF_LOG.md, P-004); kept for KernelIsa::Avx2Intrinsics and for
  # CPUs with a fast gather instruction.
  option(SMOKE_ADVECTION_GATHER "Use the hand-written AVX2 gather advection by default" OFF)
  if(SMOKE_ADVECTION_GATHER)
    target_compile_definitions(smoke_solver PRIVATE SMOKE_ADVECTION_GATHER_DEFAULT=1)
  endif()
  set(SMOKE_AVX2_STATE "AVX2 kernels built (run-time check)")
else()
  set(SMOKE_AVX2_STATE "no AVX2 kernels")
endif()
message(STATUS "smoke_solver: ${SMOKE_AVX2_STATE}")

# M4-018: without -fno-math-errno, std::sqrt in a loop keeps a library call (to set errno for negative input),
# so the vorticity confinement loops cannot be vectorized. The flag does NOT change any result: sqrt of a
# non-negative number is exact in IEEE 754, and it is not part of -ffast-math's value-changing options.
# Only the force kernels get it.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  set_property(SOURCE src/stages/Forces.cpp src/stages/Forces_avx2.cpp APPEND PROPERTY COMPILE_OPTIONS "-fno-math-errno")
endif()

# Text for "smoke_bench --hwinfo": the per-file options above, read back from the source properties so the
# printed text cannot drift from what is really used.
set(SMOKE_PER_FILE_FLAGS "")
foreach(SMOKE_FLAGGED_SOURCE src/stages/Projection_avx2.cpp src/stages/Advection_avx2.cpp
                             src/stages/Forces_avx2.cpp src/stages/Forces.cpp)
  get_source_file_property(SMOKE_SOURCE_FLAGS ${SMOKE_FLAGGED_SOURCE} COMPILE_OPTIONS)
  list(FIND SMOKE_AVX2_SOURCES ${SMOKE_FLAGGED_SOURCE} SMOKE_SOURCE_IS_AVX2)
  if(SMOKE_SOURCE_FLAGS AND (SMOKE_SOURCE_IS_AVX2 GREATER -1 OR SMOKE_FLAGGED_SOURCE STREQUAL "src/stages/Forces.cpp"))
    get_filename_component(SMOKE_SOURCE_NAME ${SMOKE_FLAGGED_SOURCE} NAME)
    string(REPLACE ";" " " SMOKE_SOURCE_FLAGS "${SMOKE_SOURCE_FLAGS}")
    if(SMOKE_PER_FILE_FLAGS)
      string(APPEND SMOKE_PER_FILE_FLAGS ", ")   # not ";": that is the CMake list separator
    endif()
    string(APPEND SMOKE_PER_FILE_FLAGS "${SMOKE_SOURCE_NAME}: ${SMOKE_SOURCE_FLAGS}")
  endif()
endforeach()
if(NOT SMOKE_PER_FILE_FLAGS)
  set(SMOKE_PER_FILE_FLAGS "none")
endif()
target_include_directories(smoke_solver
  PUBLIC  ${CMAKE_CURRENT_SOURCE_DIR}/include
  PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_link_libraries(smoke_solver PUBLIC Threads::Threads)
smoke_set_warnings(smoke_solver)
# D26: OpenMP threads. The CpuParallel backend runs every step as one "#pragma omp parallel" region
# (SmokeSolver.cpp) with "#pragma omp barrier" / "#pragma omp single" between the phases. -fopenmp also reads
# the "#pragma omp simd" loops (lab technique T8, D19), which before D26 needed -fopenmp-simd.
# The runtime is libgomp (part of GCC; on MinGW it is linked statically together with the C++ runtime).
# Without OpenMP (e.g. AppleClang) the solver still builds: CpuParallel then runs on one thread.
find_package(OpenMP COMPONENTS CXX)
if(OpenMP_CXX_FOUND)
  if(MINGW)
    # The compiler knows where its own runtime libraries are (find_library does not search there).
    execute_process(COMMAND ${CMAKE_CXX_COMPILER} -print-file-name=libgomp.a
                    OUTPUT_VARIABLE SMOKE_GOMP_STATIC OUTPUT_STRIP_TRAILING_WHITESPACE)
    execute_process(COMMAND ${CMAKE_CXX_COMPILER} -print-file-name=libwinpthread.a
                    OUTPUT_VARIABLE SMOKE_WINPTHREAD_STATIC OUTPUT_STRIP_TRAILING_WHITESPACE)
  endif()
  if(MINGW AND EXISTS "${SMOKE_GOMP_STATIC}" AND EXISTS "${SMOKE_WINPTHREAD_STATIC}")
    # MinGW: libgomp.a instead of libgomp-1.dll, so a program that links its C++ runtime statically (the tools
    # here, TestApp of the visualization) also starts without MSYS2 on PATH. libgomp needs winpthreads.
    target_compile_options(smoke_solver PUBLIC ${OpenMP_CXX_FLAGS})
    target_link_libraries(smoke_solver PUBLIC ${SMOKE_GOMP_STATIC} ${SMOKE_WINPTHREAD_STATIC})
  else()
    target_link_libraries(smoke_solver PUBLIC OpenMP::OpenMP_CXX)
  endif()
  target_compile_definitions(smoke_solver PUBLIC SMOKE_HAS_OPENMP=1)
  set(SMOKE_OPENMP_STATE "OpenMP ${OpenMP_CXX_VERSION} (threads)")
else()
  if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    # "omp simd" still works; the thread directives (barrier, single) are then ignored on purpose, and every
    # team has one thread, so they are not needed.
    target_compile_options(smoke_solver PRIVATE -fopenmp-simd)
    target_compile_options(smoke_solver PUBLIC -Wno-unknown-pragmas)
  endif()
  set(SMOKE_OPENMP_STATE "no OpenMP: CpuParallel runs on one thread")
endif()
message(STATUS "smoke_solver: ${SMOKE_OPENMP_STATE}")

if(SMOKE_DISABLE_VECTORIZATION)
  if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(smoke_solver PRIVATE -fno-tree-vectorize)
    set(SMOKE_BASELINE_FLAGS "-fno-tree-vectorize")
  elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(smoke_solver PRIVATE -fno-vectorize -fno-slp-vectorize)
    set(SMOKE_BASELINE_FLAGS "-fno-vectorize -fno-slp-vectorize")
  elseif(MSVC)
    message(FATAL_ERROR "SMOKE_DISABLE_VECTORIZATION is currently supported with GCC and Clang only")
  else()
    message(FATAL_ERROR "SMOKE_DISABLE_VECTORIZATION is unsupported by ${CMAKE_CXX_COMPILER_ID}")
  endif()
  set(SMOKE_BENCH_VARIANT "B0")
else()
  set(SMOKE_BENCH_VARIANT "B1")
endif()

# The tests are compiled once into an OBJECT library and linked into both smoke_tests and
# smoke_cli (--selftest). OBJECT, not STATIC: tests register themselves through static objects
# that nothing references by name, so a static archive would let the linker drop them.
if(SMOKE_BUILD_CLI OR SMOKE_BUILD_TESTS)
  add_library(smoke_selftest OBJECT
    tests/selftest.cpp
    tests/test_field3d.cpp
    tests/test_solver_skeleton.cpp
    tests/test_boundary.cpp
    tests/test_interpolation.cpp
    tests/test_advection.cpp
    tests/test_sources.cpp
    tests/test_symmetry_determinism.cpp
    tests/test_forces.cpp
    tests/test_vorticity.cpp
    tests/test_d23.cpp
    tests/test_d25.cpp
    tests/test_projection.cpp
    tests/test_stability.cpp
    tests/test_obstacles.cpp
    tests/test_slab_range.cpp
    tests/test_parallel_solver.cpp
    tests/test_demo_versions.cpp
    tests/demo_advect.cpp                              # M1 demo, started by "smoke_cli --demo advect"
    demo/m3_b0.cpp
    demo/m3_b1.cpp
  )
  target_link_libraries(smoke_selftest PUBLIC smoke_solver)
  target_compile_definitions(smoke_selftest PRIVATE
    SMOKE_REFERENCE_FILE="${CMAKE_CURRENT_SOURCE_DIR}/reference/serial_64_100steps_pc2.bin")
  target_include_directories(smoke_selftest
    PUBLIC  ${CMAKE_CURRENT_SOURCE_DIR}/tests
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src            # tests check the internal stages directly
            ${CMAKE_CURRENT_SOURCE_DIR}/apps/common    # PgmWriter.h for the demo
            ${CMAKE_CURRENT_SOURCE_DIR}/demo           # historical M3 versions used by demo-version tests
  )
  # SYSTEM: warnings coming from inside doctest.h are not ours and must not hide our own warnings.
  target_include_directories(smoke_selftest SYSTEM PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party)
  smoke_set_warnings(smoke_selftest)
endif()

if(SMOKE_BUILD_CLI)
  add_executable(smoke_cli apps/smoke_cli/main.cpp)
  target_link_libraries(smoke_cli PRIVATE smoke_solver smoke_selftest)
  # MinGW: C++ runtime linked statically, so --selftest starts on a PC without MSYS2 on PATH.
  if(MINGW)
    target_link_options(smoke_cli PRIVATE -static)
  endif()
  target_include_directories(smoke_cli PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/apps/common)
  target_compile_definitions(smoke_cli PRIVATE SMOKE_BUILD_TYPE="$<CONFIG>")
  smoke_set_warnings(smoke_cli)
endif()

# smoke_prof: repeats one stage (or whole steps) for a fixed time, for AMD uProf (EXECUTION_PLAN.md, P1).
# It calls the internal stage functions, so it needs the private src folder, like the tests and smoke_lab.
if(SMOKE_BUILD_PROF)
  # demo/m3_b0.cpp and demo/m3_b1.cpp: the M3 step without and with vectorization (the versions smoke_demo
  # shows), so "smoke_prof --version m3|m3auto" can put the naive code under the profiler too.
  add_executable(smoke_prof apps/smoke_prof/main.cpp demo/m3_b0.cpp demo/m3_b1.cpp)
  target_link_libraries(smoke_prof PRIVATE smoke_solver)
  target_include_directories(smoke_prof PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/apps/common
                                                ${CMAKE_CURRENT_SOURCE_DIR}/demo)
  smoke_set_warnings(smoke_prof)
  if(MINGW)
    # Static C++ runtime: the profiler may start the program from a shell without MSYS2 on PATH.
    target_link_options(smoke_prof PRIVATE -static)
  endif()
endif()

# The commit id (for smoke_bench and smoke_lab output) is read when CMake CONFIGURES, not on every build.
# After a new commit, re-run cmake (or delete the build folder) before measuring, or a stale id is reported.
if(SMOKE_BUILD_BENCH OR SMOKE_BUILD_LAB)
  execute_process(
    COMMAND git rev-parse --short HEAD
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/..
    OUTPUT_VARIABLE SMOKE_COMMIT
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
  )
  if(NOT SMOKE_COMMIT)
    set(SMOKE_COMMIT "unknown")
  endif()
  execute_process(
    COMMAND git diff HEAD --quiet   # HEAD: staged changes also count as dirty
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/..
    RESULT_VARIABLE SMOKE_WORKTREE_DIFF
    ERROR_QUIET
  )
  if(NOT SMOKE_WORKTREE_DIFF EQUAL 0)
    string(APPEND SMOKE_COMMIT "-dirty")
  endif()
endif()

if(SMOKE_BUILD_BENCH)
  add_executable(smoke_bench bench/bench_main.cpp)
  target_link_libraries(smoke_bench PRIVATE smoke_solver)
  # --convergence reads the pressure and divergence fields, so it needs the internal headers.
  target_include_directories(smoke_bench PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/apps/common)
  target_compile_definitions(smoke_bench PRIVATE
    SMOKE_BENCH_BUILD_TYPE="$<CONFIG>"
    SMOKE_BENCH_COMPILER_ID="${CMAKE_CXX_COMPILER_ID}"
    SMOKE_BENCH_COMPILER_VERSION="${CMAKE_CXX_COMPILER_VERSION}"
    SMOKE_BENCH_VARIANT="${SMOKE_BENCH_VARIANT}"
    SMOKE_BENCH_FLAGS="${CMAKE_CXX_FLAGS_RELEASE} ${SMOKE_BASELINE_FLAGS}"
    SMOKE_BENCH_COMMIT="${SMOKE_COMMIT}"
    SMOKE_BENCH_AVX2_KERNELS="${SMOKE_AVX2_STATE}"
    SMOKE_BENCH_PER_FILE_FLAGS="${SMOKE_PER_FILE_FLAGS}"
    SMOKE_BENCH_OPENMP="${SMOKE_OPENMP_STATE}"
  )
  smoke_set_warnings(smoke_bench)
  if(MINGW)
    # Static C++ runtime, as smoke_demo: the benchmark also starts without MSYS2 on PATH.
    target_link_options(smoke_bench PRIVATE -static)
  endif()
endif()

# smoke_lab and smoke_demo: side-by-side versions for demonstrations (Solver/lab, Solver/demo; style of the
# lab example). The *_scalar.cpp / m3_b0.cpp files are compiled without vectorization, like the lab's
# *_scalar.cpp files; the others use the default Release flags.
if(SMOKE_BUILD_LAB)
  # Old (M3) kernel versions, AoS and unrolled demonstration versions, and the comparison tables.
  add_library(smoke_lab_kernels STATIC
    lab/LabRunner.cpp
    lab/jacobi_m3_scalar.cpp
    lab/jacobi_m3_auto.cpp
    lab/advection_m3_scalar.cpp
    lab/advection_m3_auto.cpp
    lab/advection_aos.cpp
  )
  target_link_libraries(smoke_lab_kernels PUBLIC smoke_solver)
  target_include_directories(smoke_lab_kernels PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/lab)
  set_source_files_properties(lab/jacobi_m3_scalar.cpp lab/advection_m3_scalar.cpp
                              PROPERTIES COMPILE_OPTIONS "${SMOKE_NO_VECTORIZE_FLAGS}")
  smoke_set_warnings(smoke_lab_kernels)

  add_executable(smoke_lab lab/lab_main.cpp)
  target_link_libraries(smoke_lab PRIVATE smoke_lab_kernels)
  target_compile_definitions(smoke_lab PRIVATE
    SMOKE_LAB_FLAGS="${CMAKE_CXX_FLAGS_RELEASE}"
    SMOKE_LAB_COMMIT="${SMOKE_COMMIT}")
  smoke_set_warnings(smoke_lab)

  # smoke_demo: the whole simulation, Neoptimizirana (M3, demo/M3Solver.inc) vs Optimizirana (M4) verzija.
  add_executable(smoke_demo demo/demo_main.cpp demo/m3_b0.cpp demo/m3_b1.cpp)
  target_link_libraries(smoke_demo PRIVATE smoke_lab_kernels)
  target_include_directories(smoke_demo PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/demo)
  target_compile_definitions(smoke_demo PRIVATE
    SMOKE_DEMO_FLAGS="${CMAKE_CXX_FLAGS_RELEASE}"
    SMOKE_DEMO_COMMIT="${SMOKE_COMMIT}")
  smoke_set_warnings(smoke_demo)

  # MinGW: link the C++ runtime statically into the demonstration programs, so the .exe also starts on a
  # computer without MSYS2 (no libstdc++-6.dll, libgcc_s_seh-1.dll, libwinpthread-1.dll needed).
  if(MINGW)
    target_link_options(smoke_demo PRIVATE -static)
    target_link_options(smoke_lab PRIVATE -static)
  endif()
endif()

if(SMOKE_BUILD_TESTS)
  enable_testing()
  add_executable(smoke_tests tests/test_main.cpp)
  target_link_libraries(smoke_tests PRIVATE smoke_solver smoke_selftest)
  if(MINGW)
    target_link_options(smoke_tests PRIVATE -static)
  endif()
  smoke_set_warnings(smoke_tests)
  add_test(NAME smoke_tests COMMAND smoke_tests --test-case-exclude=demo_version_*)
  add_test(NAME smoke_demo_version_A COMMAND smoke_tests --test-case=demo_version_A*)
  add_test(NAME smoke_demo_version_B COMMAND smoke_tests --test-case=demo_version_B*)
  add_test(NAME smoke_demo_version_C COMMAND smoke_tests --test-case=demo_version_C*)
endif()

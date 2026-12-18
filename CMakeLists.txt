# =============================================================================
# KERNIVEX - root build file (Milestones M01-M18)
#
# Builds (into the build folder itself, e.g. build\):
#   kernivex_bench.exe  - benchmark tool (--help, --version, --probe-capabilities)
#   kernivex_demo.exe   - log-processing demo (real file/generated log processing)
#   kernivex_tests.exe  - test program driven by CTest
#   capability_probe.exe - the standalone probe from probes/ (locally verified on
#                          16 Dec 2026), built here too and run as a CTest test
#
# Supported configuration (decision D5 and project_spec.md section 7):
#   Windows, MSVC (cl.exe) targeting x64, Ninja generator, single-config build.
# Anything else stops at configure time with an explanation.
# =============================================================================

# The "...4.5" part tells CMake 4.x that this project was written and checked
# against policies up to CMake 4.5, while still allowing CMake 3.25 or newer.
cmake_minimum_required(VERSION 3.25...4.5)

project(kernivex
    VERSION 0.18.0
    DESCRIPTION "Predictive and uncertainty-aware joint optimization runtime for adaptive I/O batching and dynamic IPC on Windows"
    LANGUAGES CXX)

set(KERNIVEX_MILESTONE "M18")

# -----------------------------------------------------------------------------
# 1. Platform, compiler, generator and architecture guards
# -----------------------------------------------------------------------------
if(NOT WIN32)
    message(FATAL_ERROR
        "KERNIVEX is a native Windows project. Configure it on Windows, not on "
        "${CMAKE_SYSTEM_NAME}.")
endif()

if(NOT MSVC OR NOT CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    message(FATAL_ERROR
        "KERNIVEX must be built with the Microsoft C++ compiler (cl.exe). "
        "Detected compiler: '${CMAKE_CXX_COMPILER_ID}' at '${CMAKE_CXX_COMPILER}'. "
        "Open the x64 Visual Studio Developer PowerShell (docs/beginner_guide.md Part C.0), "
        "delete the build folder and configure again.")
endif()

if(NOT CMAKE_GENERATOR STREQUAL "Ninja")
    message(FATAL_ERROR
        "KERNIVEX uses the single-config Ninja generator. Detected generator: "
        "'${CMAKE_GENERATOR}'. Configure with:  cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release")
endif()

# Two independent x64 checks. CMAKE_CXX_COMPILER_ARCHITECTURE_ID is "x64" for
# the 64-bit Intel/AMD MSVC compiler, "X86" for 32-bit and "ARM64" for ARM.
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR
        "KERNIVEX requires a 64-bit (x64) build, but the compiler produces "
        "${CMAKE_SIZEOF_VOID_P}-byte pointers (a 32-bit build). You are probably in "
        "a 32-bit (x86) Developer PowerShell. Fix: run Launch-VsDevShell.ps1 with "
        "-Arch amd64 -HostArch amd64 (docs/beginner_guide.md Part C.0), check that "
        "'cl' prints 'for x64', delete the build folder, and configure again.")
endif()

if(NOT CMAKE_CXX_COMPILER_ARCHITECTURE_ID STREQUAL "x64")
    message(FATAL_ERROR
        "KERNIVEX requires the x64 MSVC compiler, but the compiler targets "
        "'${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}'. Open the x64 Developer PowerShell "
        "(docs/beginner_guide.md Part C.0), delete the build folder and configure again.")
endif()

# Single-config Ninja: default to Release (MASTER_SPEC: release builds).
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Build type" FORCE)
endif()
set(_kx_allowed_build_types Release RelWithDebInfo Debug)
if(NOT CMAKE_BUILD_TYPE IN_LIST _kx_allowed_build_types)
    message(FATAL_ERROR
        "Unsupported CMAKE_BUILD_TYPE '${CMAKE_BUILD_TYPE}'. Use Release (default), "
        "RelWithDebInfo or Debug.")
endif()

message(STATUS "KERNIVEX ${PROJECT_VERSION} (${KERNIVEX_MILESTONE}): "
               "compiler ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}, "
               "target ${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}, "
               "build type ${CMAKE_BUILD_TYPE}, generator ${CMAKE_GENERATOR}")

# -----------------------------------------------------------------------------
# 2. Language standard and output locations
# -----------------------------------------------------------------------------
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Put every .exe directly in the build folder: build\kernivex_bench.exe etc.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

# compile_commands.json helps editors such as VS Code (it is git-ignored).
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# -----------------------------------------------------------------------------
# 3. Generated version header (build\generated\kernivex\build_info.hpp)
# -----------------------------------------------------------------------------
configure_file(
    "${CMAKE_SOURCE_DIR}/cmake/build_info.hpp.in"
    "${CMAKE_BINARY_DIR}/generated/kernivex/build_info.hpp"
    @ONLY)

# -----------------------------------------------------------------------------
# 4. Shared compiler settings (an INTERFACE target that others link to)
# -----------------------------------------------------------------------------
add_library(kernivex_options INTERFACE)
target_compile_options(kernivex_options INTERFACE
    /W4            # high warning level
    /permissive-   # strict standard conformance
    /EHsc          # standard C++ exceptions
    /utf-8         # source and execution character sets are UTF-8
    /Zc:__cplusplus
    /sdl           # extra security checks
)
target_compile_definitions(kernivex_options INTERFACE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    # Target Windows 10/11 APIs. NTDDI_VERSION must be 0x0A00000C: with
    # 0x0A00000B, Windows SDK 10.0.26100.0's ioringapi.h failed to compile under
    # MSVC 19.52 (errors involving FILE_WRITE_FLAGS and FILE_FLUSH_MODE). The
    # author found and verified this correction locally on 16 Dec 2026 with the
    # standalone probe (docs/environment_report.md). The I/O ring functions are
    # still resolved at run time, so the programs also start where they are missing.
    _WIN32_WINNT=0x0A00
    NTDDI_VERSION=0x0A00000C
)

# -----------------------------------------------------------------------------
# 5. Library
# -----------------------------------------------------------------------------
add_library(kernivex STATIC
    src/core/cli.cpp
    src/core/clock.cpp
    src/core/error.cpp
    src/core/json_writer.cpp
    src/core/log.cpp
    src/core/text.cpp
    src/protocol/crc32.cpp
    src/protocol/frame.cpp
    src/protocol/frame_parser.cpp
    src/memory/budget.cpp
    src/memory/buffer_pool.cpp
    src/memory/bounded_queue.cpp
    src/io/overlapped_op.cpp
    src/io/completion_port.cpp
    src/io/file_reader.cpp
    src/process/identity.cpp
    src/process/child_process.cpp
    src/process/control_channel.cpp
    src/process/session.cpp
    src/transport/transport.cpp
    src/transport/pipe_transport.cpp
    src/transport/socket_transport.cpp
    src/transport/shm_transport.cpp
    src/runtime/data_session.cpp
    src/runtime/measurement.cpp
    src/runtime/benchmark.cpp
    src/runtime/contention.cpp
    src/runtime/log_records.cpp
    src/optimization/drab.cpp
    src/optimization/threshold.cpp
    src/optimization/jaco.cpp
    src/optimization/camo.cpp
    src/optimization/forecast.cpp
    src/optimization/calibration.cpp
    src/runtime/migration.cpp
    src/workload/generator.cpp
    src/telemetry/histogram.cpp
    src/telemetry/process_stats.cpp
    src/telemetry/probe_common.cpp
    src/telemetry/probe_process.cpp
    src/telemetry/probe_ipc.cpp
    src/telemetry/probe_socket.cpp
    src/telemetry/probe_timing.cpp
    src/telemetry/probe_async.cpp
    src/telemetry/probe_ioring.cpp
    src/telemetry/system_info.cpp
    src/telemetry/capability_report.cpp
)
target_include_directories(kernivex
    PUBLIC
        "${CMAKE_SOURCE_DIR}/include"
        "${CMAKE_BINARY_DIR}/generated"
    PRIVATE
        "${CMAKE_SOURCE_DIR}/src")
# ws2_32 is PUBLIC because include/kernivex/core/socket.hpp exposes Winsock types.
target_link_libraries(kernivex
    PUBLIC kernivex_options ws2_32
    PRIVATE advapi32 bcrypt psapi)

# -----------------------------------------------------------------------------
# 6. Executables
# -----------------------------------------------------------------------------
add_executable(kernivex_bench apps/bench/main.cpp)
target_link_libraries(kernivex_bench PRIVATE kernivex)

add_executable(kernivex_demo apps/demo/main.cpp)
target_link_libraries(kernivex_demo PRIVATE kernivex)

add_executable(kernivex_consumer apps/consumer/main.cpp)
target_link_libraries(kernivex_consumer PRIVATE kernivex)
# Controlled CPU/memory contention helper (started only by the benchmark, in a Job object).
add_executable(kernivex_load apps/load/main.cpp)
target_link_libraries(kernivex_load PRIVATE kernivex_options)
add_dependencies(kernivex_bench kernivex_consumer kernivex_load)
add_dependencies(kernivex_demo kernivex_consumer kernivex_load)

# -----------------------------------------------------------------------------
# 7. Standalone capability probe (probes/ is also buildable on its own:
#    cmake -S probes -B build-probe -G Ninja -DCMAKE_BUILD_TYPE=Release)
# -----------------------------------------------------------------------------
option(KERNIVEX_WITH_STANDALONE_PROBE
       "Also build probes/capability_probe.exe and run it as a CTest test" ON)
if(KERNIVEX_WITH_STANDALONE_PROBE)
    add_subdirectory(probes)
endif()

# -----------------------------------------------------------------------------
# 8. Tests (CTest)
# -----------------------------------------------------------------------------
include(CTest)   # defines BUILD_TESTING (ON by default) and enable_testing()
if(BUILD_TESTING)
    add_subdirectory(tests)
    if(KERNIVEX_WITH_STANDALONE_PROBE)
        # Exit code 0 = all 8 required checks SUPPORTED (probes/capability_probe.cpp).
        add_test(NAME standalone_capability_probe COMMAND capability_probe)
        set_tests_properties(standalone_capability_probe PROPERTIES
            LABELS "capability;standalone" TIMEOUT 120)
    endif()
endif()

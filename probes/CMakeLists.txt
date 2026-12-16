# =============================================================================
# KERNIVEX - standalone capability probe (independent of the main project)
#
#   cmake -S probes -B build-probe -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build build-probe -j2
#   .\build-probe\capability_probe.exe
#
# This project builds ONE program from ONE source file and does not use any
# KERNIVEX library code, so it can run even if the main build is broken.
# =============================================================================
cmake_minimum_required(VERSION 3.25...4.5)

project(kernivex_capability_probe VERSION 1.0.0 LANGUAGES CXX)

if(NOT WIN32)
    message(FATAL_ERROR "The capability probe is a native Windows program.")
endif()
if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    message(FATAL_ERROR
        "Use the Microsoft C++ compiler (cl.exe) from the x64 Visual Studio Developer "
        "PowerShell. Detected: '${CMAKE_CXX_COMPILER_ID}'.")
endif()
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR NOT CMAKE_CXX_COMPILER_ARCHITECTURE_ID STREQUAL "x64")
    message(FATAL_ERROR
        "The probe must be built for x64, but the compiler targets "
        "'${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}' with ${CMAKE_SIZEOF_VOID_P}-byte pointers. "
        "Open the x64 Developer PowerShell (Launch-VsDevShell.ps1 -Arch amd64 -HostArch amd64), "
        "delete the build-probe folder and configure again.")
endif()
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

# The Visual Studio developer shell sets WindowsSDKVersion (e.g. "10.0.26100.0\").
set(KX_SDK_VERSION "$ENV{WindowsSDKVersion}")
string(REGEX REPLACE "[\\\\/]+$" "" KX_SDK_VERSION "${KX_SDK_VERSION}")
if(KX_SDK_VERSION STREQUAL "")
    set(KX_SDK_VERSION "unknown")
endif()

message(STATUS "Capability probe: ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}, "
               "target ${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}, Windows SDK ${KX_SDK_VERSION}, "
               "build type ${CMAKE_BUILD_TYPE}")

add_executable(capability_probe capability_probe.cpp)
target_compile_options(capability_probe PRIVATE /W4 /permissive- /EHsc /utf-8 /Zc:__cplusplus /sdl)
target_compile_definitions(capability_probe PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
    _WIN32_WINNT=0x0A00
    NTDDI_VERSION=0x0A00000C      # makes the I/O ring declarations visible (build 22000 level)
    KX_SDK_VERSION="${KX_SDK_VERSION}"
    KX_COMPILER_VERSION="${CMAKE_CXX_COMPILER_VERSION}")
target_link_libraries(capability_probe PRIVATE ws2_32 advapi32)

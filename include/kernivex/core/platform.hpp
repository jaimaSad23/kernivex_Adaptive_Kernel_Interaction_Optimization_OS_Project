// KERNIVEX - platform guard and the single place that includes <windows.h>.
//
// Every KERNIVEX header that needs Win32 types includes this file instead of
// <windows.h> directly. The macros UNICODE, WIN32_LEAN_AND_MEAN, NOMINMAX,
// _WIN32_WINNT and NTDDI_VERSION are set by CMake for all targets.
#pragma once

#if !defined(_WIN32)
#error "KERNIVEX is a native Windows project."
#endif

// Compile-time x64 check (CMake checks too; this protects hand-made builds).
// ARM64EC also defines _M_X64, so it is rejected explicitly.
#if defined(_M_ARM64EC) || !(defined(_M_X64) || defined(__x86_64__))
#error "KERNIVEX must be compiled for x64. Use the x64 Developer PowerShell (docs/beginner_guide.md Part C.0)."
#endif

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>

static_assert(sizeof(void*) == 8, "KERNIVEX requires 64-bit pointers (x64).");

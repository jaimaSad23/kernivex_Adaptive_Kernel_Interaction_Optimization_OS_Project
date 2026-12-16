// KERNIVEX - basic system information for the capability report.
//
// The Windows build is read from the registry key
// HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion (values CurrentBuildNumber,
// UBR and DisplayVersion), because GetVersionEx is deprecated and may report
// an older version to programs without a compatibility manifest.
#include "probe_internal.hpp"

#include "kernivex/core/handle.hpp"
#include "kernivex/core/text.hpp"

namespace kernivex::telemetry {

namespace {

constexpr const wchar_t* kVersionKey = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";

std::string read_registry_string(const wchar_t* value_name) {
    wchar_t buffer[256] = {};
    DWORD size = sizeof(buffer);
    const LSTATUS status = ::RegGetValueW(HKEY_LOCAL_MACHINE, kVersionKey, value_name,
                                         RRF_RT_REG_SZ, nullptr, buffer, &size);
    if (status != ERROR_SUCCESS) {
        return {};
    }
    return core::to_utf8(buffer);
}

bool read_registry_dword(const wchar_t* value_name, DWORD& value) {
    DWORD size = sizeof(value);
    return ::RegGetValueW(HKEY_LOCAL_MACHINE, kVersionKey, value_name, RRF_RT_REG_DWORD, nullptr,
                          &value, &size) == ERROR_SUCCESS;
}

std::string architecture_name(WORD architecture) {
    switch (architecture) {
        case PROCESSOR_ARCHITECTURE_AMD64: return "x64";
        case PROCESSOR_ARCHITECTURE_ARM64: return "arm64";
        case PROCESSOR_ARCHITECTURE_INTEL: return "x86";
        default: return "other (" + std::to_string(architecture) + ")";
    }
}

}  // namespace

SystemInfo collect_system_info() {
    SystemInfo info;
    info.process_id = ::GetCurrentProcessId();

    const std::string build = read_registry_string(L"CurrentBuildNumber");
    DWORD update_revision = 0;
    if (build.empty()) {
        info.windows_build = "unknown";
    } else if (read_registry_dword(L"UBR", update_revision)) {
        info.windows_build = build + "." + std::to_string(update_revision);
    } else {
        info.windows_build = build;
    }
    const std::string display = read_registry_string(L"DisplayVersion");
    info.windows_display_version = display.empty() ? "unknown" : display;

    SYSTEM_INFO system{};
    ::GetNativeSystemInfo(&system);
    info.processor_architecture = architecture_name(system.wProcessorArchitecture);
    info.logical_processors = system.dwNumberOfProcessors;

    MEMORYSTATUSEX memory{};
    memory.dwLength = sizeof(memory);
    if (::GlobalMemoryStatusEx(&memory)) {
        info.total_physical_memory_bytes = memory.ullTotalPhys;
    }

    HANDLE raw_token = nullptr;
    if (::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, &raw_token)) {
        core::UniqueHandle token(raw_token);
        TOKEN_ELEVATION elevation{};
        DWORD returned = 0;
        if (::GetTokenInformation(token.get(), TokenElevation, &elevation, sizeof(elevation),
                                  &returned)) {
            info.elevated = elevation.TokenIsElevated != 0;
            info.elevation_known = true;
        }
    }
    return info;
}

}  // namespace kernivex::telemetry

// KERNIVEX - process-creation probe.
//
// Starts the current executable again with the argument "--probe-child".
// The child returns kProbeChildExitCode (42) at once. The parent checks the
// exit code, proving that CreateProcessW, process waiting and exit codes work.
#include "probe_internal.hpp"

#include "kernivex/core/handle.hpp"

#include <vector>

namespace kernivex::telemetry {

using core::UniqueHandle;
using namespace detail;

ProbeResult probe_process_creation() {
    ProbeResult result = make_result("process_creation", "Process creation (CreateProcessW)");

    // 1. Find our own executable path (long paths supported up to 32767 chars).
    std::vector<wchar_t> path(MAX_PATH);
    DWORD length = 0;
    for (;;) {
        length = ::GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (length == 0) {
            set_failed(result, "GetModuleFileNameW", ::GetLastError());
            return result;
        }
        if (length < path.size()) {
            break;
        }
        if (path.size() >= 32768) {
            set_failed_message(result, "executable path is longer than 32767 characters");
            return result;
        }
        path.resize(path.size() * 2);
    }
    const std::wstring executable(path.data(), length);

    // 2. Build a writable command line: "<path>" --probe-child
    std::wstring command = L"\"" + executable + L"\" " + kProbeChildArgument;
    std::vector<wchar_t> command_buffer(command.begin(), command.end());
    command_buffer.push_back(L'\0');

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION info{};

    // bInheritHandles = FALSE: the child receives none of our handles.
    // CREATE_NO_WINDOW: no console window flashes on screen.
    const BOOL created = ::CreateProcessW(executable.c_str(), command_buffer.data(), nullptr,
                                          nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
                                          &startup, &info);
    if (!created) {
        set_failed(result, "CreateProcessW", ::GetLastError());
        return result;
    }
    UniqueHandle process(info.hProcess);
    UniqueHandle thread(info.hThread);
    result.facts.push_back(ProbeFact::u64("child_process_id", info.dwProcessId));

    // 3. Wait (bounded) for the child to exit.
    const DWORD wait = ::WaitForSingleObject(process.get(), 10000);
    if (wait != WAIT_OBJECT_0) {
        const DWORD error = (wait == WAIT_FAILED) ? ::GetLastError() : WAIT_TIMEOUT;
        // Only ever terminate the child that this probe itself created.
        ::TerminateProcess(process.get(), 1);
        ::WaitForSingleObject(process.get(), kShortWaitMs);
        set_failed(result, "waiting for the child process", error);
        return result;
    }

    DWORD exit_code = 0;
    if (!::GetExitCodeProcess(process.get(), &exit_code)) {
        set_failed(result, "GetExitCodeProcess", ::GetLastError());
        return result;
    }
    result.facts.push_back(ProbeFact::u64("child_exit_code", exit_code));

    if (exit_code != static_cast<DWORD>(kProbeChildExitCode)) {
        set_failed_message(result, "child exited with code " + std::to_string(exit_code) +
                                       ", expected " + std::to_string(kProbeChildExitCode));
        return result;
    }

    set_supported(result, "child process started and exited with the expected code 42");
    return result;
}

}  // namespace kernivex::telemetry

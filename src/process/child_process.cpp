#include "kernivex/process/child_process.hpp"
#include <algorithm>
#include <cstdio>
#include <vector>

namespace kernivex::process {
DWORD remaining_ms(Deadline deadline) noexcept {
    const auto now = std::chrono::steady_clock::now();
    if (deadline <= now) return 0;
    const auto ms = std::chrono::ceil<std::chrono::milliseconds>(deadline - now).count();
    return static_cast<DWORD>(std::min<std::int64_t>(ms, 0xfffffffeLL));
}
std::wstring quote_argument(std::wstring_view arg) {
    // CommandLineToArgvW/MSVC CRT quoting: escape backslashes before a quote
    // and before the closing quote. Always quote to cover spaces and empty args.
    std::wstring out(1, L'"');
    std::size_t slashes = 0;
    for (wchar_t c : arg) {
        if (c == L'\\') { ++slashes; continue; }
        if (c == L'"') out.append(slashes * 2 + 1, L'\\');
        else out.append(slashes, L'\\');
        slashes = 0;
        out += c;
    }
    out.append(slashes * 2, L'\\');
    out += L'"';
    return out;
}
core::Result<std::filesystem::path> sibling_executable(std::wstring_view filename) {
    std::vector<wchar_t> path(32768);
    const DWORD n = ::GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (n == 0) return core::Error::last_win32("GetModuleFileNameW");
    if (n >= path.size()) return core::Error::kernivex("GetModuleFileNameW", "path too long", exit_code::kRuntimeError);
    return std::filesystem::path(std::wstring(path.data(), n)).parent_path() / std::filesystem::path(filename);
}
core::Result<std::unique_ptr<ChildProcess>> ChildProcess::spawn(
    const std::filesystem::path& executable, const SessionId& id) {
    if (!executable.is_absolute())
        return core::Error::kernivex("CreateProcessW", "absolute executable path required", exit_code::kUsageError);
    auto child = std::make_unique<ChildProcess>();
    child->job_.reset(::CreateJobObjectW(nullptr, nullptr));
    if (!child->job_) return core::Error::last_win32("CreateJobObjectW");
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
    info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!::SetInformationJobObject(child->job_.get(), JobObjectExtendedLimitInformation, &info, sizeof(info)))
        return core::Error::last_win32("SetInformationJobObject");
    const std::wstring executable_path = executable.wstring();
    std::wstring command = quote_argument(executable_path) + L" " + quote_argument(id_hex(id));
    if (command.size() >= 32767 || executable_path.find(L'\0') != std::wstring::npos)
        return core::Error::kernivex("CreateProcessW", "invalid or excessive command-line length", exit_code::kUsageError);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION pi{};
    // Explicit application path; only public session id on the command line.
    // No inherited handles, no shell, no elevation. Suspend until assigned to job.
    if (!::CreateProcessW(executable_path.c_str(), command.data(), nullptr, nullptr, FALSE,
        CREATE_SUSPENDED | CREATE_NO_WINDOW, nullptr, nullptr, &startup, &pi))
        return core::Error::last_win32("CreateProcessW");
    child->process_.reset(pi.hProcess);
    core::UniqueHandle thread(pi.hThread);
    child->pid_ = pi.dwProcessId;
    if (!::AssignProcessToJobObject(child->job_.get(), child->process_.get()))
        return core::Error::last_win32("AssignProcessToJobObject");
    if (::ResumeThread(thread.get()) == static_cast<DWORD>(-1))
        return core::Error::last_win32("ResumeThread");
    return child;
}
core::Result<DWORD> ChildProcess::wait(Deadline deadline) const {
    if (!process_) return core::Error::kernivex("child wait", "no child", exit_code::kRuntimeError);
    const DWORD result = ::WaitForSingleObject(process_.get(), remaining_ms(deadline));
    if (result == WAIT_TIMEOUT) return core::Error::kernivex("child wait", "deadline exceeded", exit_code::kTimeout);
    if (result != WAIT_OBJECT_0) return core::Error::last_win32("WaitForSingleObject(child)");
    DWORD code = 0;
    if (!::GetExitCodeProcess(process_.get(), &code)) return core::Error::last_win32("GetExitCodeProcess");
    return code;
}
core::Result<void> ChildProcess::terminate(Deadline deadline) {
    if (!process_) return {};
    if (::WaitForSingleObject(process_.get(), 0) != WAIT_OBJECT_0) {
        if (!::TerminateProcess(process_.get(), exit_code::kRuntimeError)) {
            const DWORD error = ::GetLastError();
            // Termination can race normal process exit.
            if (::WaitForSingleObject(process_.get(), 0) != WAIT_OBJECT_0)
                return core::Error::win32("TerminateProcess(own child)", error);
        }
    }
    auto result = wait(deadline);
    if (!result) return result.error();
    return {};
}
ChildProcess::~ChildProcess() {
    // Non-allocating emergency path for exceptions or forgotten explicit shutdown.
    if (process_ && ::WaitForSingleObject(process_.get(), 0) != WAIT_OBJECT_0) {
        ::TerminateProcess(process_.get(), exit_code::kRuntimeError);
        job_.reset(); // second safety net; private job contains only this child
        if (::WaitForSingleObject(process_.get(), 2000) != WAIT_OBJECT_0)
            std::fputs("KERNIVEX: child termination not confirmed before cleanup deadline\n", stderr);
    }
}
}

#include "kernivex/runtime/contention.hpp"
#include "kernivex/process/child_process.hpp"
#include "kernivex/core/platform.hpp"
#include <algorithm>
#include <string>

namespace kernivex::runtime {
namespace {
constexpr std::uint32_t memory_mib_per_thread = 32;
constexpr std::uint32_t memory_max_threads = 4; // at most 128 MiB in total
// Time for the helper's threads to start spinning before the measured run begins.
constexpr DWORD settle_ms = 300;
}
const char* name(ContentionKind kind) noexcept {
    switch (kind) {
    case ContentionKind::none: return "none";
    case ContentionKind::cpu: return "cpu";
    case ContentionKind::memory: return "memory";
    }
    return "unknown";
}
bool parse_contention(const std::string& text, ContentionKind& out) noexcept {
    for (auto kind : {ContentionKind::none, ContentionKind::cpu, ContentionKind::memory})
        if (text == name(kind)) { out = kind; return true; }
    return false;
}
bool ContentionLoad::running() const noexcept {
    return process_ && ::WaitForSingleObject(process_.get(), 0) == WAIT_TIMEOUT;
}
core::Result<std::unique_ptr<ContentionLoad>> ContentionLoad::start(ContentionKind kind, std::uint32_t max_seconds) {
    if (kind == ContentionKind::none) return std::unique_ptr<ContentionLoad>{};
    if (max_seconds < 1 || max_seconds > 7200)
        return core::Error::kernivex("contention", "invalid time limit", exit_code::kUsageError);
    auto exe = process::sibling_executable(L"kernivex_load.exe");
    if (!exe) return exe.error();
    const std::uint32_t logical = (std::max)(std::uint32_t{1}, static_cast<std::uint32_t>(::GetActiveProcessorCount(ALL_PROCESSOR_GROUPS)));
    std::uint32_t threads = (std::max)(std::uint32_t{1}, logical / 2); // half of the logical processors
    std::uint32_t mib = 0;
    if (kind == ContentionKind::memory) { threads = (std::min)(threads, memory_max_threads); mib = memory_mib_per_thread; }
    std::unique_ptr<ContentionLoad> load(new ContentionLoad());
    load->info_ = {kind, threads, mib};
    load->job_.reset(::CreateJobObjectW(nullptr, nullptr));
    if (!load->job_) return core::Error::last_win32("CreateJobObjectW(contention)");
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
    limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!::SetInformationJobObject(load->job_.get(), JobObjectExtendedLimitInformation, &limit, sizeof(limit)))
        return core::Error::last_win32("SetInformationJobObject(contention)");
    const std::wstring path = exe.value().wstring();
    std::wstring command = L"\"" + path + L"\" " + (kind == ContentionKind::cpu ? L"cpu " : L"memory ") +
        std::to_wstring(threads) + L" " + std::to_wstring(max_seconds) + L" " + std::to_wstring(mib == 0 ? 1 : mib);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION pi{};
    // Explicit application path, no shell, no inherited handles, no elevation.
    if (!::CreateProcessW(path.c_str(), command.data(), nullptr, nullptr, FALSE,
        CREATE_SUSPENDED | CREATE_NO_WINDOW, nullptr, nullptr, &startup, &pi))
        return core::Error::last_win32("CreateProcessW(contention)");
    load->process_.reset(pi.hProcess);
    load->pid_ = pi.dwProcessId;
    core::UniqueHandle thread(pi.hThread);
    if (!::AssignProcessToJobObject(load->job_.get(), load->process_.get())) {
        const auto error = core::Error::last_win32("AssignProcessToJobObject(contention)");
        (void)::TerminateProcess(load->process_.get(), 1);
        return error;
    }
    if (::ResumeThread(thread.get()) == static_cast<DWORD>(-1)) return core::Error::last_win32("ResumeThread(contention)");
    ::Sleep(settle_ms);
    if (!load->running())
        return core::Error::kernivex("contention", "load helper exited early", exit_code::kRuntimeError);
    return core::Result<std::unique_ptr<ContentionLoad>>(std::move(load));
}
}

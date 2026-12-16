#pragma once
#include "kernivex/process/identity.hpp"
#include "kernivex/memory/buffer_pool.hpp"
#include <filesystem>
#include <memory>

namespace kernivex::process {
using Deadline = memory::Deadline;
inline Deadline after(std::chrono::milliseconds duration) {
    return std::chrono::steady_clock::now() + duration;
}
// Round UP; INFINITE is never returned. All callers pass bounded absolute deadlines.
DWORD remaining_ms(Deadline deadline) noexcept;
std::wstring quote_argument(std::wstring_view arg);
core::Result<std::filesystem::path> sibling_executable(std::wstring_view filename);

// Only a process created by this object can be terminated. A private kill-on-close
// job also prevents a surviving consumer if its producer exits abnormally.
class ChildProcess {
public:
    ChildProcess() = default;
    ~ChildProcess();
    ChildProcess(const ChildProcess&) = delete;
    ChildProcess& operator=(const ChildProcess&) = delete;
    static core::Result<std::unique_ptr<ChildProcess>> spawn(
        const std::filesystem::path& executable, const SessionId& id);
    [[nodiscard]] HANDLE handle() const noexcept { return process_.get(); }
    [[nodiscard]] DWORD pid() const noexcept { return pid_; }
    core::Result<DWORD> wait(Deadline deadline) const;
    core::Result<void> terminate(Deadline deadline);
private:
    core::UniqueHandle job_;
    core::UniqueHandle process_;
    DWORD pid_ = 0;
};
}

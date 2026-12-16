#include "kernivex/telemetry/process_stats.hpp"
#include "kernivex/core/platform.hpp"
#include <psapi.h>
#include <algorithm>
namespace kernivex::telemetry {
namespace {
std::uint64_t ticks(FILETIME t) noexcept { return (std::uint64_t(t.dwHighDateTime)<<32)|t.dwLowDateTime; }
}
core::Result<void> ProcessMeter::sample(const memory::Budget& budget) {
    FILETIME created{},exited{},kernel{},user{};
    const auto p=::GetCurrentProcess();
    if(!::GetProcessTimes(p,&created,&exited,&kernel,&user)) return core::Error::last_win32("GetProcessTimes");
    const auto cpu=ticks(kernel)+ticks(user);
    if(!started_) { first_cpu_=cpu; started_=true; }
    if(cpu<first_cpu_) return core::Error::kernivex("CPU meter","counter moved backwards",exit_code::kRuntimeError);
    PROCESS_MEMORY_COUNTERS_EX mem{}; mem.cb=static_cast<DWORD>(sizeof(mem));
    if(!::GetProcessMemoryInfo(p,reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&mem),static_cast<DWORD>(sizeof(mem))))
        return core::Error::last_win32("GetProcessMemoryInfo");
    DWORD handles=0;
    if(!::GetProcessHandleCount(p,&handles)) return core::Error::last_win32("GetProcessHandleCount");
    stats_.cpu_100ns=cpu-first_cpu_;
    stats_.private_peak=(std::max)(stats_.private_peak,std::uint64_t(mem.PrivateUsage));
    stats_.working_set_peak=(std::max)(stats_.working_set_peak,std::uint64_t(mem.PeakWorkingSetSize));
    stats_.handles_peak=(std::max)(stats_.handles_peak,std::uint64_t(handles));
    stats_.buffer_peak=(std::max)(stats_.buffer_peak,std::uint64_t(budget.usage().peak));
    return {};
}
}

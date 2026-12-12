#include "core/ProcessMetrics.hpp"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#endif

namespace vsb {
ProcessMetrics sampleProcess() {
    ProcessMetrics result;
#ifdef _WIN32
    const auto process = GetCurrentProcess();
    PROCESS_MEMORY_COUNTERS memory{};
    memory.cb = sizeof(memory);
    if (GetProcessMemoryInfo(process, &memory, sizeof(memory)))
        result.rssBytes = memory.WorkingSetSize;
    FILETIME created{}, exited{}, user{}, kernel{};
    if (GetProcessTimes(process, &created, &exited, &kernel, &user)) {
        const auto ticks = [](FILETIME time) {
            return (std::uint64_t{time.dwHighDateTime} << 32u) | time.dwLowDateTime;
        };
        result.cpuMs = static_cast<double>(ticks(user) + ticks(kernel)) / 10000.0;
    }
#endif
    return result;
}
}

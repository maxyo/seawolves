#pragma once
// The operating system's facilities the engine needs beyond the standard library and SDL: thread ids, names and
// priority, a thread's processor time, the machine's memory, the local time. Linux and Android here; Windows in
// src/libs/util/windows/system.cpp, because windows.h must stay out of the engine's headers (its macros and types
// collide with the renderer's own HRESULT, DWORD, RECT).

#include <cstdint>
#include <ctime>

#if defined(__linux__)
#include <pthread.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#endif

namespace storm::platform::system
{
#if defined(_WIN32)
int ThreadId();
void NameThread(const char *name);
void LowerThreadPriority();
double ThreadCpuMs();
uint64_t PhysicalMemoryBytes();
#elif defined(__linux__)
// The kernel's id of the calling thread.
inline int ThreadId()
{
    return static_cast<int>(syscall(SYS_gettid));
}

// At most 15 characters (the kernel's limit).
inline void NameThread(const char *name)
{
    pthread_setname_np(pthread_self(), name);
}

// Below the game and render threads (nice 10), for work that must never take their time.
inline void LowerThreadPriority()
{
    setpriority(PRIO_PROCESS, static_cast<id_t>(ThreadId()), 10);
}

// The processor time the calling thread has used, in milliseconds.
inline double ThreadCpuMs()
{
    timespec t{};
    if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t) != 0)
        return 0.0;
    return static_cast<double>(t.tv_sec) * 1000.0 + static_cast<double>(t.tv_nsec) * 1e-6;
}

// The machine's physical memory; 0 when the system does not say.
inline uint64_t PhysicalMemoryBytes()
{
    const long pages = sysconf(_SC_PHYS_PAGES), page = sysconf(_SC_PAGE_SIZE);
    return pages > 0 && page > 0 ? static_cast<uint64_t>(pages) * static_cast<uint64_t>(page) : 0;
}
#else
#error "platform/system.hpp: no implementation for this platform"
#endif

// The device's memory as the engine's budgets take it: the machine's, or the one a check stands for (engine.ini
// device_memory_mb, set before the renderer starts).
inline uint64_t &AssumedMemoryBytes()
{
    static uint64_t bytes = 0;
    return bytes;
}
inline uint64_t DeviceMemoryBytes()
{
    return AssumedMemoryBytes() ? AssumedMemoryBytes() : PhysicalMemoryBytes();
}

// `time` in the local time zone; unlike std::localtime, safe on any thread.
inline std::tm LocalTime(std::time_t time)
{
    std::tm local{};
#if defined(_WIN32)
    localtime_s(&local, &time);
#else
    localtime_r(&time, &local);
#endif
    return local;
}
} // namespace storm::platform::system

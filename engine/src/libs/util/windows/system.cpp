// Windows implementations of platform/system.hpp, the process memory of platform/process_memory.hpp and the build ID
// of platform/module_build_id.hpp. The only engine source that includes windows.h.
#include "platform/module_build_id.hpp"
#include "platform/process_memory.hpp"
#include "platform/system.hpp"

#include "hex.hpp"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <psapi.h>

#include <cstring>
#include <stdexcept>
#include <string>

namespace storm::platform
{
namespace
{
double Seconds(const FILETIME &time) // FILETIME counts 100 ns
{
    return static_cast<double>((static_cast<uint64_t>(time.dwHighDateTime) << 32) | time.dwLowDateTime) * 1e-7;
}

constexpr double kMb = 1.0 / (1024.0 * 1024.0);
} // namespace

namespace system
{
int ThreadId()
{
    return static_cast<int>(GetCurrentThreadId());
}

void NameThread(const char *name)
{
    const int length = MultiByteToWideChar(CP_UTF8, 0, name, -1, nullptr, 0);
    std::wstring wide(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, name, -1, wide.data(), length);
    // Looked up at run time: older mingw-w64 headers do not declare it.
    using Describe = HRESULT(WINAPI *)(HANDLE, PCWSTR);
    static const auto describe = reinterpret_cast<Describe>(
        reinterpret_cast<void *>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "SetThreadDescription")));
    if (describe)
        describe(GetCurrentThread(), wide.c_str());
}

void LowerThreadPriority()
{
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
}

double ThreadCpuMs()
{
    FILETIME created, exited, kernel, user;
    if (!GetThreadTimes(GetCurrentThread(), &created, &exited, &kernel, &user))
        return 0.0;
    return (Seconds(kernel) + Seconds(user)) * 1000.0;
}

uint64_t PhysicalMemoryBytes()
{
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    return GlobalMemoryStatusEx(&status) ? status.ullTotalPhys : 0;
}
} // namespace system

namespace process_memory
{
// The working set is what is resident; Windows does not split it into anonymous and file pages (anon, file stay -1).
Memory ReadMemory()
{
    Memory memory;
    PROCESS_MEMORY_COUNTERS counters{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)))
    {
        memory.rss = static_cast<double>(counters.WorkingSetSize) * kMb;
        memory.peak = static_cast<double>(counters.PeakWorkingSetSize) * kMb;
    }
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    if (GlobalMemoryStatusEx(&status))
    {
        memory.available = static_cast<double>(status.ullAvailPhys) * kMb;
        memory.total = static_cast<double>(status.ullTotalPhys) * kMb;
    }
    return memory;
}

double ProcessSeconds()
{
    FILETIME created, exited, kernel, user, now;
    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user))
        return -1.0;
    GetSystemTimeAsFileTime(&now);
    return Seconds(now) - Seconds(created);
}
} // namespace process_memory

// The linker's --build-id writes a CodeView record ("RSDS", a 16-byte GUID made from the hash, the age) in the
// image's debug directory.
std::string moduleBuildId(const void *address)
{
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            static_cast<LPCWSTR>(address), &module))
        throw std::runtime_error("no loaded module contains the address");
    const auto *base = reinterpret_cast<const unsigned char *>(module);
    const auto *dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(base);
    const auto *nt = reinterpret_cast<const IMAGE_NT_HEADERS *>(base + dos->e_lfanew);
    const IMAGE_DATA_DIRECTORY &directory = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DEBUG];
    const auto *entries = reinterpret_cast<const IMAGE_DEBUG_DIRECTORY *>(base + directory.VirtualAddress);
    for (size_t i = 0; directory.VirtualAddress && i < directory.Size / sizeof(IMAGE_DEBUG_DIRECTORY); ++i)
    {
        const IMAGE_DEBUG_DIRECTORY &entry = entries[i];
        constexpr size_t kRecord = 4 + 16 + 4;
        if (entry.Type != IMAGE_DEBUG_TYPE_CODEVIEW || !entry.AddressOfRawData || entry.SizeOfData < kRecord)
            continue;
        const auto *record = reinterpret_cast<const char *>(base + entry.AddressOfRawData);
        if (std::memcmp(record, "RSDS", 4) == 0)
            return ToHex({record + 4, 16 + 4});
    }
    throw std::runtime_error("the module has no build ID (link it with -Wl,--build-id)");
}
} // namespace storm::platform

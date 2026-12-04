#pragma once
#include <cstddef>
namespace storm_archive
{
// Owns every wrapped C allocation made while it is current on this thread.
// Registration is intrusive: creating or cleaning an arena never allocates.
// libarchive owns no input/output descriptors: those remain C++ RAII objects.
struct CodecArena
{
    void *head = nullptr;
    CodecArena *previous = nullptr;
    bool poisoned = false;
    CodecArena() noexcept;
    ~CodecArena() noexcept;
    CodecArena(const CodecArena &) = delete;
    CodecArena &operator=(const CodecArena &) = delete;
};
void mark_allocation_failure() noexcept;
// What the codecs of this process may hold at once while an archive session reads a source (the device's budget the
// call carries); one session at a time per process. Outside a session nothing is capped: the library then reads only
// the APK's own script patch layer, a save (whose reader bounds every section) or names of a tree to remove.
class MemoryLimit
{
  public:
    explicit MemoryLimit(std::size_t bytes) noexcept;
    ~MemoryLimit() noexcept;
    MemoryLimit(const MemoryLimit &) = delete;
    MemoryLimit &operator=(const MemoryLimit &) = delete;
};
std::size_t memory_available() noexcept;
// Result documents outlive a reader, including reentrant callback calls.
void *allocate_result(std::size_t size) noexcept;
} // namespace storm_archive

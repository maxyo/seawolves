#pragma once

// A file whose bytes survive a power cut, and a lock between the processes that change one: what an atomic
// replacement (write a temporary file, rename it over the old one) is made of.

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>

#include <fcntl.h>
#if defined(_WIN32)
#include <io.h>
#include <sys/locking.h>
#include <sys/stat.h>
#else
#include <sys/file.h>
#include <unistd.h>
#endif

namespace storm::durable
{
namespace fs = std::filesystem;

namespace detail
{
inline std::string lastError(const char *what)
{
    return std::string(what) + ": " + std::generic_category().message(errno);
}

#if defined(_WIN32)
inline int openNew(const fs::path &path)
{
    return ::_wopen(path.c_str(), _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY | _O_NOINHERIT, _S_IREAD | _S_IWRITE);
}
inline long long writeSome(int fd, const char *data, size_t size)
{
    return ::_write(fd, data, static_cast<unsigned>(std::min<size_t>(size, 1u << 30)));
}
inline int flushFile(int fd)
{
    return ::_commit(fd); // FlushFileBuffers on the file's handle
}
inline int closeFile(int fd)
{
    return ::_close(fd);
}
#else
inline int openNew(const fs::path &path)
{
    return ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
}
inline long long writeSome(int fd, const char *data, size_t size)
{
    return ::write(fd, data, size);
}
inline int flushFile(int fd)
{
    return ::fsync(fd);
}
inline int closeFile(int fd)
{
    return ::close(fd);
}
#endif
} // namespace detail

// Write and flush to stable storage. Returns false with `error` set.
inline bool write(const fs::path &path, std::string_view data, std::string &error)
{
    const int fd = detail::openNew(path);
    if (fd < 0)
    {
        error = detail::lastError("create temporary file");
        return false;
    }
    bool ok = true;
    size_t written = 0;
    while (written < data.size())
    {
        const auto n = detail::writeSome(fd, data.data() + written, data.size() - written);
        if (n < 0)
        {
            if (errno == EINTR)
                continue;
            ok = false;
            error = detail::lastError("write temporary file");
            break;
        }
        written += static_cast<size_t>(n);
    }
    if (ok && detail::flushFile(fd) != 0)
    {
        ok = false;
        error = detail::lastError("sync temporary file");
    }
    if (detail::closeFile(fd) != 0 && ok)
    {
        ok = false;
        error = detail::lastError("close temporary file");
    }
    return ok;
}

// Make a rename durable. Some filesystems refuse directory fsync; that is not
// a reason to fail a save whose data is already synced. Windows has no directory
// flush: NTFS journals the rename itself.
inline void syncDirectory([[maybe_unused]] const fs::path &directory)
{
#if !defined(_WIN32)
    const int fd = ::open(directory.empty() ? "." : directory.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd >= 0)
    {
        (void)::fsync(fd);
        ::close(fd);
    }
#endif
}

// The file's whole new contents, written beside it and renamed: a full disk, a kill or a power cut leaves the old file
// whole. Throws. Two writers at once need a FileLock.
inline void replace(const fs::path &file, std::string_view data)
{
    auto temporary = file;
    temporary += ".storm-tmp";
    std::string error;
    if (!write(temporary, data, error))
        throw std::runtime_error(temporary.string() + ": " + error);
    fs::rename(temporary, file);
    syncDirectory(file.parent_path());
}

// Held by one process (and one object in it) at a time; the others wait. `path` is a file of its own, made here and
// left there: the changed file itself is replaced, and a lock on it would stay with the old one. The system drops the
// lock of a process that ended. Throws std::system_error.
class FileLock
{
  public:
    explicit FileLock(const fs::path &path)
    {
#if defined(_WIN32)
        fd_ = ::_wopen(path.c_str(), _O_RDWR | _O_CREAT | _O_BINARY | _O_NOINHERIT, _S_IREAD | _S_IWRITE);
        if (fd_ < 0)
            fail("open", path);
        while (::_locking(fd_, _LK_NBLCK, 1) != 0)
        {
            if (errno != EACCES) // held by another
                fail("lock", path);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
#else
        fd_ = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
        if (fd_ < 0)
            fail("open", path);
        while (::flock(fd_, LOCK_EX) != 0)
            if (errno != EINTR)
                fail("lock", path);
#endif
    }
    ~FileLock()
    {
#if defined(_WIN32)
        ::_lseek(fd_, 0, SEEK_SET);
        ::_locking(fd_, _LK_UNLCK, 1);
#endif
        detail::closeFile(fd_);
    }
    FileLock(const FileLock &) = delete;
    FileLock &operator=(const FileLock &) = delete;

  private:
    [[noreturn]] void fail(const char *what, const fs::path &path)
    {
        const std::error_code error(errno, std::generic_category());
        if (fd_ >= 0)
            detail::closeFile(fd_);
        throw std::system_error(error, std::string("Cannot ") + what + " " + path.string());
    }

    int fd_ = -1;
};
} // namespace storm::durable

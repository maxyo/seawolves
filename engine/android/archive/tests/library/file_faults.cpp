// Preloaded: counts the process's changes of the file system from the mkdir of a path that ends in "/faults-from-here"
// (which makes nothing) and ends the process (code 17) right before the CRASH_AT-th, fails the FAIL_AT-th as a full
// disk does, or fails the FAIL_FROM-th and all after it: a disk that stays full. Every state a killed process can leave
// between two system calls is so reached in turn, whoever makes the change: Java, the JNI library, the C++ runtime.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <atomic>

namespace
{
std::atomic<bool> counting{false};
std::atomic<int> changes{0};

int number(const char *variable)
{
    const char *text = getenv(variable);
    return text ? atoi(text) : 0;
}

// False: this change fails.
bool change()
{
    if (!counting)
        return true;
    static const int crash = number("CRASH_AT"), fail = number("FAIL_AT"), full = number("FAIL_FROM");
    const int now = ++changes;
    if (now == crash)
        _exit(17);
    errno = ENOSPC;
    return now != fail && !(full && now >= full);
}

template <class Function> Function next(Function, const char *name)
{
    return reinterpret_cast<Function>(dlsym(RTLD_NEXT, name));
}

mode_t mode(int flags, va_list arguments)
{
    return flags & O_CREAT ? va_arg(arguments, mode_t) : 0;
}

// A file that is there and keeps its contents opens on a full disk too.
bool opening(const char *path, int flags)
{
    const bool makes = (flags & O_TRUNC) || ((flags & O_CREAT) && access(path, F_OK) != 0);
    return !makes || change();
}
} // namespace

extern "C"
{
    int mkdir(const char *path, mode_t mode)
    {
        static const char marker[] = "/faults-from-here";
        const size_t length = strlen(path);
        if (length >= sizeof marker - 1 && !strcmp(path + length - (sizeof marker - 1), marker))
        {
            counting = true;
            return 0;
        }
        if (!change())
            return -1;
        return next(&mkdir, "mkdir")(path, mode);
    }
    int rename(const char *from, const char *to)
    {
        if (!change())
            return -1;
        return next(&rename, "rename")(from, to);
    }
    int remove(const char *path)
    {
        if (!change())
            return -1;
        return next(&remove, "remove")(path);
    }
    int unlink(const char *path)
    {
        if (!change())
            return -1;
        return next(&unlink, "unlink")(path);
    }
    int unlinkat(int directory, const char *path, int flags)
    {
        if (!change())
            return -1;
        return next(&unlinkat, "unlinkat")(directory, path, flags);
    }
    int rmdir(const char *path)
    {
        if (!change())
            return -1;
        return next(&rmdir, "rmdir")(path);
    }
    int fsync(int file)
    {
        if (!change())
            return -1;
        return next(&fsync, "fsync")(file);
    }
    ssize_t write(int file, const void *data, size_t size)
    {
        if (!change())
            return -1;
        return next(&write, "write")(file, data, size);
    }
    int open(const char *path, int flags, ...)
    {
        va_list arguments;
        va_start(arguments, flags);
        const mode_t created = mode(flags, arguments);
        va_end(arguments);
        if (!opening(path, flags))
            return -1;
        return next(&open, "open")(path, flags, created);
    }
    int open64(const char *path, int flags, ...)
    {
        va_list arguments;
        va_start(arguments, flags);
        const mode_t created = mode(flags, arguments);
        va_end(arguments);
        if (!opening(path, flags))
            return -1;
        return next(&open64, "open64")(path, flags, created);
    }
}

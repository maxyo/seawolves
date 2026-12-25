// Files read straight into the caller's memory, in one request each. A file stream is the slow way to do it: libc++'s
// (Android) asks the system for 4 KB at a time and copies it out of its buffer, and an istreambuf_iterator takes one
// byte a call.
#pragma once

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace storm::io
{
class FileReader
{
  public:
    FileReader() = default;
    explicit FileReader(const std::filesystem::path &path)
#ifdef _WIN32
        : file_(_wfopen(path.c_str(), L"rb"))
#else
        : file_(std::fopen(path.c_str(), "rb"))
#endif
    {
    }
    bool is_open() const
    {
        return file_ != nullptr;
    }
    // Exactly `size` bytes, or false.
    bool read(void *data, size_t size)
    {
        return std::fread(data, 1, size, file_.get()) == size;
    }
    bool skip(size_t size)
    {
        return seek(static_cast<int64_t>(size), SEEK_CUR);
    }
    // The whole file's size, nullopt when it has none (a folder, a pipe); the position stays.
    std::optional<uint64_t> size()
    {
        const int64_t at = tell();
        if (at < 0 || !seek(0, SEEK_END))
            return std::nullopt;
        const int64_t end = tell();
        // A folder opens on Linux and ends at the largest offset there is.
        if (end < 0 || end == INT64_MAX || !seek(at, SEEK_SET))
            return std::nullopt;
        return static_cast<uint64_t>(end);
    }

  private:
    struct Close
    {
        void operator()(std::FILE *file) const
        {
            std::fclose(file);
        }
    };
    bool seek(int64_t offset, int from)
    {
#ifdef _WIN32
        return _fseeki64(file_.get(), offset, from) == 0;
#else
        return fseeko(file_.get(), offset, from) == 0;
#endif
    }
    int64_t tell()
    {
#ifdef _WIN32
        return _ftelli64(file_.get());
#else
        return ftello(file_.get());
#endif
    }

    std::unique_ptr<std::FILE, Close> file_;
};

// The whole file as `Bytes` (std::string, or a std::vector of bytes); nullopt when it cannot be opened or read.
template <typename Bytes = std::string> std::optional<Bytes> ReadFile(const std::filesystem::path &path)
{
    FileReader file(path);
    const std::optional<uint64_t> size = file.is_open() ? file.size() : std::nullopt;
    if (!size)
        return std::nullopt;
    std::optional<Bytes> bytes(std::in_place);
    bytes->resize(static_cast<size_t>(*size));
    if (!file.read(bytes->data(), bytes->size()))
        return std::nullopt;
    return bytes;
}
} // namespace storm::io

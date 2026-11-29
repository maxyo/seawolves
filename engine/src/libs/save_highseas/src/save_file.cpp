#include "internal.hpp"

#include <zlib.h>
#include <zstd.h>

#include <algorithm>
#include <cstring>

namespace storm::save_highseas
{
namespace
{
// The layout before the packed state: the info string, extOffset, extSize, rawSize, packedSize.
constexpr size_t kInfoBytes = 32;
constexpr size_t kStateAt = kInfoBytes + 4 * sizeof(uint32_t);
// Their loader's limits on the unpacked sizes.
constexpr uint32_t kMaxStateBytes = 0x8000000;
constexpr uint32_t kMaxDescriptionBytes = 0x4000000;
// The most a byte of the stream can unpack to, so a size no stream of that length can reach is refused before its
// buffer is allocated: deflate's maximum ratio, and zstd's 128 KiB block from 4 bytes (an RLE block).
constexpr uint64_t kZlibMaxRatio = 1032;
constexpr uint64_t kZstdMaxRatio = 32768;
// A picture is a JPEG or 960x540 RGBA; a 256x256 RGBA one marks the oldest saves, whose array counts differ.
constexpr uint32_t kRgbaPictureBytes = 960 * 540 * 4;
constexpr uint32_t kOldestPictureBytes = 256 * 256 * 4;
constexpr unsigned char kZstdMagic[] = {0x28, 0xb5, 0x2f, 0xfd};

uint32_t word(std::span<const char> image, size_t at)
{
    uint32_t value;
    std::memcpy(&value, image.data() + at, sizeof(value));
    return value;
}

bool isZlib(std::span<const char> packed)
{
    if (packed.size() < 2)
        return false;
    const auto first = static_cast<unsigned char>(packed[0]), second = static_cast<unsigned char>(packed[1]);
    return (first & 0x0f) == Z_DEFLATED && (first * 256 + second) % 31 == 0;
}

// A whole stream of `packed` that unpacks to exactly `declared` bytes.
bool unpack(std::span<const char> packed, uint32_t declared, uint32_t limit, const char *section, Compression &kind,
            std::vector<char> &out, std::string &error)
{
    const std::string name = section;
    if (declared == 0 || declared > limit)
    {
        error = name + ": unpacked size " + std::to_string(declared) + " is out of range";
        return false;
    }
    if (packed.size() >= sizeof(kZstdMagic) && std::memcmp(packed.data(), kZstdMagic, sizeof(kZstdMagic)) == 0)
        kind = Compression::Zstd;
    else if (isZlib(packed))
        kind = Compression::Zlib;
    else
    {
        error = name + ": the packed bytes are neither zstd nor zlib";
        return false;
    }
    const uint64_t ratio = kind == Compression::Zstd ? kZstdMaxRatio : kZlibMaxRatio;
    if (declared > packed.size() * ratio)
    {
        error = name + ": unpacked size " + std::to_string(declared) + " cannot come from " +
                std::to_string(packed.size()) + " packed bytes";
        return false;
    }
    out.resize(declared);
    if (kind == Compression::Zstd)
    {
        const size_t frame = ZSTD_findFrameCompressedSize(packed.data(), packed.size());
        if (ZSTD_isError(frame) || frame != packed.size())
        {
            error = name + ": the packed bytes are not one zstd frame" +
                    (ZSTD_isError(frame) ? std::string(" (") + ZSTD_getErrorName(frame) + ")" : std::string());
            return false;
        }
        const size_t size = ZSTD_decompress(out.data(), out.size(), packed.data(), packed.size());
        if (ZSTD_isError(size) || size != declared)
        {
            error =
                name + ": zstd " +
                (ZSTD_isError(size) ? std::string(ZSTD_getErrorName(size))
                                    : "unpacks to " + std::to_string(size) + " bytes, not " + std::to_string(declared));
            return false;
        }
        return true;
    }
    // The stream interface: uncompress2, which reports the bytes it consumed, needs Android API 28.
    z_stream stream{};
    if (inflateInit(&stream) != Z_OK)
    {
        error = name + ": zlib cannot start";
        return false;
    }
    stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(packed.data()));
    stream.avail_in = static_cast<uInt>(packed.size());
    stream.next_out = reinterpret_cast<Bytef *>(out.data());
    stream.avail_out = declared;
    const int result = inflate(&stream, Z_FINISH);
    const auto size = stream.total_out;
    const auto left = stream.avail_in;
    inflateEnd(&stream);
    if (result != Z_STREAM_END || size != declared || left != 0)
    {
        error = name + ": zlib " +
                (result == Z_DATA_ERROR   ? std::string("stream is corrupt")
                 : result != Z_STREAM_END ? "stream is truncated or longer than " + std::to_string(declared) + " bytes"
                 : size != declared ? "unpacks to " + std::to_string(size) + " bytes, not " + std::to_string(declared)
                                    : std::to_string(left) + " bytes follow the stream");
        return false;
    }
    return true;
}

// The description section: u32 text bytes, u32 picture bytes, the text (key=value lines ending in '\r', then a
// zero), the picture.
bool readDescription(const std::vector<char> &bytes, Description &description, std::string &error)
{
    if (bytes.size() < 2 * sizeof(uint32_t))
    {
        error = "description: " + std::to_string(bytes.size()) + " bytes are shorter than its two sizes";
        return false;
    }
    const std::span<const char> all(bytes);
    const uint32_t textBytes = word(all, 0), pictureBytes = word(all, 4);
    if (uint64_t{textBytes} + pictureBytes + 8 != bytes.size())
    {
        error = "description: text " + std::to_string(textBytes) + " and picture " + std::to_string(pictureBytes) +
                " bytes do not fill its " + std::to_string(bytes.size());
        return false;
    }
    const std::string_view text(bytes.data() + 8, textBytes);
    if (text.empty() || text.back() != '\0' || text.find('\0') != text.size() - 1)
    {
        error = "description: the text does not end with its only zero byte";
        return false;
    }
    description.entries.clear();
    std::string_view lines = text.substr(0, text.size() - 1);
    while (!lines.empty())
    {
        const size_t end = lines.find('\r');
        const auto line = lines.substr(0, end);
        const size_t equals = line.find('=');
        if (equals == std::string_view::npos || equals == 0)
        {
            error = "description: line '" + std::string(line) + "' is not key=value";
            return false;
        }
        const std::string key(line.substr(0, equals));
        if (std::any_of(description.entries.begin(), description.entries.end(),
                        [&](const auto &entry) { return entry.first == key; }))
        {
            error = "description: key '" + key + "' is written twice";
            return false;
        }
        description.entries.emplace_back(key, line.substr(equals + 1));
        lines = end == std::string_view::npos ? std::string_view() : lines.substr(end + 1);
    }
    const auto picture = all.subspan(8 + textBytes);
    if (picture.empty())
        description.pictureFormat = PictureFormat::None;
    else if (picture.size() >= 3 && static_cast<unsigned char>(picture[0]) == 0xff &&
             static_cast<unsigned char>(picture[1]) == 0xd8 && static_cast<unsigned char>(picture[2]) == 0xff)
        description.pictureFormat = PictureFormat::Jpeg;
    else if (picture.size() == kRgbaPictureBytes)
        description.pictureFormat = PictureFormat::Rgba960x540;
    else if (picture.size() == kOldestPictureBytes)
    {
        error = "description: a 256x256 picture marks a save of the game's oldest builds: not supported";
        return false;
    }
    else
    {
        error = "description: a picture of " + std::to_string(picture.size()) + " bytes is neither JPEG nor 960x540";
        return false;
    }
    description.picture.assign(picture.begin(), picture.end());
    return true;
}

bool fileSize(std::span<const char> image, std::string &error)
{
    if (image.size() < kStateAt)
    {
        error = "file: " + std::to_string(image.size()) + " bytes are shorter than the header";
        return false;
    }
    return true;
}

// The description lies right after the packed state and ends the file.
bool unpackDescription(std::span<const char> image, Description &description, Compression &kind, std::string &error)
{
    const uint32_t extOffset = word(image, 32), extSize = word(image, 36), packedSize = word(image, 44);
    if (uint64_t{kStateAt} + packedSize != extOffset)
    {
        error = "file: extOffset " + std::to_string(extOffset) + " is not the end of the packed state (" +
                std::to_string(uint64_t{kStateAt} + packedSize) + ")";
        return false;
    }
    if (extOffset > image.size() - sizeof(uint32_t))
    {
        error = "file: extOffset " + std::to_string(extOffset) + " leaves no description in " +
                std::to_string(image.size()) + " bytes";
        return false;
    }
    const uint32_t descriptionPacked = word(image, extOffset);
    const size_t start = extOffset + sizeof(uint32_t);
    if (descriptionPacked != image.size() - start)
    {
        error = "file: the description's packed size " + std::to_string(descriptionPacked) + " is not the " +
                std::to_string(image.size() - start) + " bytes left";
        return false;
    }
    if (extSize < 8)
    {
        error = "file: extSize " + std::to_string(extSize) + " is shorter than the description's sizes";
        return false;
    }
    std::vector<char> bytes;
    return unpack(image.subspan(start), extSize, kMaxDescriptionBytes, "description", kind, bytes, error) &&
           readDescription(bytes, description, error);
}
} // namespace

bool parseDescription(std::span<const char> image, Description &description, std::string &error)
{
    Compression kind;
    return fileSize(image, error) && unpackDescription(image, description, kind, error);
}

bool parse(std::span<const char> image, SaveFile &save, std::string &error)
{
    if (!fileSize(image, error) || !unpackDescription(image, save.description, save.descriptionCompression, error))
        return false;
    std::memcpy(save.info.data(), image.data(), kInfoBytes);
    const uint32_t rawSize = word(image, 40), packedSize = word(image, 44);
    std::vector<char> state;
    return unpack(image.subspan(kStateAt, packedSize), rawSize, kMaxStateBytes, "state", save.stateCompression, state,
                  error) &&
           readState(std::move(state), save.state, error) && readEvents(save.state, save.events, error);
}
} // namespace storm::save_highseas

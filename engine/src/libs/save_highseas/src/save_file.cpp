#include "internal.hpp"

#include <zlib.h>
#include <zstd.h>

#include <cstring>
#include <string_view>
#include <unordered_set>

namespace storm::save_highseas
{
namespace
{
// The layout before the packed state: the info string, extOffset, extSize, rawSize, packedSize.
constexpr size_t kInfoBytes = 32;
constexpr size_t kStateAt = kInfoBytes + 4 * sizeof(uint32_t);
// The game's limits on the unpacked sizes.
constexpr uint32_t kMaxStateBytes = 0x8000000;
constexpr uint32_t kMaxDescriptionBytes = 0x4000000;
// The most a byte of the stream can unpack to (deflate's maximum ratio; zstd's 128 KiB block from a 4-byte RLE
// block): a declared size no stream of that length can reach is refused. A small file may still ask for the full
// limit above: that is the game's own.
constexpr uint64_t kZlibMaxRatio = 1032;
constexpr uint64_t kZstdMaxRatio = 32768;
// A picture is a JPEG or 960x540 RGBA. A picture of 256x256 RGBA's size, whatever its bytes, marks the oldest saves,
// whose array counts the game reads differently.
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
bool unpack(std::span<const char> packed, size_t at, uint32_t declared, uint32_t limit, const char *section,
            Compression &kind, std::vector<char> &out, Error &error)
{
    const std::string name = section;
    const auto fail = [&](Problem problem, const std::string &what) {
        return refuse(error, Section::File, problem, at, name + ": " + what);
    };
    if (declared == 0 || declared > limit)
        return fail(Problem::UnpackedSizeRange, "unpacked size " + std::to_string(declared) + " is out of range");
    if (packed.size() >= sizeof(kZstdMagic) && std::memcmp(packed.data(), kZstdMagic, sizeof(kZstdMagic)) == 0)
        kind = Compression::Zstd;
    else if (isZlib(packed))
        kind = Compression::Zlib;
    else
        return fail(Problem::UnknownCompression, "the packed bytes are neither zstd nor zlib");
    const uint64_t ratio = kind == Compression::Zstd ? kZstdMaxRatio : kZlibMaxRatio;
    if (declared > packed.size() * ratio)
        return fail(Problem::ImpossibleRatio, "unpacked size " + std::to_string(declared) + " cannot come from " +
                                                  std::to_string(packed.size()) + " packed bytes");
    out.resize(declared);
    if (kind == Compression::Zstd)
    {
        const size_t frame = ZSTD_findFrameCompressedSize(packed.data(), packed.size());
        if (ZSTD_isError(frame) || frame != packed.size())
            return fail(Problem::NotOneFrame,
                        "the packed bytes are not one zstd frame" +
                            (ZSTD_isError(frame) ? std::string(" (") + ZSTD_getErrorName(frame) + ")" : std::string()));
        const size_t size = ZSTD_decompress(out.data(), out.size(), packed.data(), packed.size());
        if (ZSTD_isError(size))
            return fail(Problem::CorruptStream, std::string("zstd: ") + ZSTD_getErrorName(size));
        if (size != declared)
            return fail(Problem::UnpackedSizeMismatch,
                        "zstd unpacks to " + std::to_string(size) + " bytes, not " + std::to_string(declared));
        return true;
    }
    // The stream interface: uncompress2, which reports the bytes it consumed, needs Android API 28.
    z_stream stream{};
    if (inflateInit(&stream) != Z_OK)
        return fail(Problem::CorruptStream, "zlib cannot start");
    stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(packed.data()));
    stream.avail_in = static_cast<uInt>(packed.size());
    stream.next_out = reinterpret_cast<Bytef *>(out.data());
    stream.avail_out = declared;
    const int result = inflate(&stream, Z_FINISH);
    const auto size = stream.total_out;
    const auto left = stream.avail_in;
    inflateEnd(&stream);
    if (result == Z_DATA_ERROR)
        return fail(Problem::CorruptStream, "zlib stream is corrupt");
    if (result != Z_STREAM_END || size != declared)
        return fail(Problem::UnpackedSizeMismatch,
                    "zlib stream is truncated or does not unpack to " + std::to_string(declared) + " bytes");
    if (left != 0)
        return fail(Problem::BytesAfterStream, std::to_string(left) + " bytes follow the zlib stream");
    return true;
}

// The description section: u32 text bytes, u32 picture bytes, the text (key=value lines ending in '\r', then a
// zero), the picture.
bool readDescription(const std::vector<char> &bytes, Description &description, Error &error)
{
    const auto fail = [&](Problem problem, size_t at, const std::string &what) {
        return refuse(error, Section::Description, problem, at, what);
    };
    if (bytes.size() < 2 * sizeof(uint32_t))
        return fail(Problem::DescriptionSizes, 0,
                    std::to_string(bytes.size()) + " bytes are shorter than its two sizes");
    const std::span<const char> all(bytes);
    const uint32_t textBytes = word(all, 0), pictureBytes = word(all, 4);
    if (uint64_t{textBytes} + pictureBytes + 8 != bytes.size())
        return fail(Problem::DescriptionSizes, 0,
                    "text " + std::to_string(textBytes) + " and picture " + std::to_string(pictureBytes) +
                        " bytes do not fill its " + std::to_string(bytes.size()));
    const std::string_view text(bytes.data() + 8, textBytes);
    if (text.empty() || text.back() != '\0' || text.find('\0') != text.size() - 1)
        return fail(Problem::DescriptionText, 8, "the text does not end with its only zero byte");
    description.entries.clear();
    std::unordered_set<std::string_view> keys;
    std::string_view lines = text.substr(0, text.size() - 1);
    while (!lines.empty())
    {
        const size_t end = lines.find('\r');
        const auto line = lines.substr(0, end);
        const size_t equals = line.find('=');
        const size_t lineAt = static_cast<size_t>(line.data() - bytes.data());
        if (equals == std::string_view::npos || equals == 0)
            return fail(Problem::NotKeyValue, lineAt, "line " + quote(line) + " is not key=value");
        const auto key = line.substr(0, equals);
        if (!keys.insert(key).second)
            return fail(Problem::DuplicateKey, lineAt, "key " + quote(key) + " is written twice");
        description.entries.emplace_back(key, line.substr(equals + 1));
        lines = end == std::string_view::npos ? std::string_view() : lines.substr(end + 1);
    }
    const auto picture = all.subspan(8 + textBytes);
    if (picture.size() == kOldestPictureBytes)
        return fail(Problem::OldestPicture, 8 + textBytes,
                    "a 256x256 picture marks a save of the game's oldest builds: not supported");
    if (picture.empty())
        description.pictureFormat = PictureFormat::None;
    else if (picture.size() >= 3 && static_cast<unsigned char>(picture[0]) == 0xff &&
             static_cast<unsigned char>(picture[1]) == 0xd8 && static_cast<unsigned char>(picture[2]) == 0xff)
        description.pictureFormat = PictureFormat::Jpeg;
    else if (picture.size() == kRgbaPictureBytes)
        description.pictureFormat = PictureFormat::Rgba960x540;
    else
        return fail(Problem::UnknownPicture, 8 + textBytes,
                    "a picture of " + std::to_string(picture.size()) + " bytes is neither JPEG nor 960x540");
    description.picture.assign(picture.begin(), picture.end());
    return true;
}

bool fileSize(std::span<const char> image, Error &error)
{
    return image.size() >= kStateAt || refuse(error, Section::File, Problem::FileTooShort, 0,
                                              std::to_string(image.size()) + " bytes are shorter than the header");
}

// The description lies right after the packed state and ends the file.
bool unpackDescription(std::span<const char> image, Description &description, Compression &kind, Error &error)
{
    const auto fail = [&](Problem problem, size_t at, const std::string &what) {
        return refuse(error, Section::File, problem, at, what);
    };
    const uint32_t extOffset = word(image, 32), extSize = word(image, 36), packedSize = word(image, 44);
    if (uint64_t{kStateAt} + packedSize != extOffset)
        return fail(Problem::ExtOffset, 32,
                    "extOffset " + std::to_string(extOffset) + " is not the end of the packed state (" +
                        std::to_string(uint64_t{kStateAt} + packedSize) + ")");
    if (extOffset > image.size() - sizeof(uint32_t))
        return fail(Problem::ExtOffset, 32,
                    "extOffset " + std::to_string(extOffset) + " leaves no description in " +
                        std::to_string(image.size()) + " bytes");
    const uint32_t descriptionPacked = word(image, extOffset);
    const size_t start = extOffset + sizeof(uint32_t);
    if (descriptionPacked != image.size() - start)
        return fail(Problem::DescriptionPackedSize, extOffset,
                    "the description's packed size " + std::to_string(descriptionPacked) + " is not the " +
                        std::to_string(image.size() - start) + " bytes left");
    if (extSize < 8)
        return fail(Problem::UnpackedSizeRange, 36,
                    "extSize " + std::to_string(extSize) + " is shorter than the description's sizes");
    std::vector<char> bytes;
    return unpack(image.subspan(start), start, extSize, kMaxDescriptionBytes, "description", kind, bytes, error) &&
           readDescription(bytes, description, error);
}
} // namespace

std::string quote(std::string_view text)
{
    constexpr size_t kQuoted = 64;
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string quoted = "'";
    for (const unsigned char c : text.substr(0, kQuoted))
    {
        if (c < 0x20 || c == 0x7f)
            quoted += std::string("\\x") + kDigits[c >> 4] + kDigits[c & 15];
        else
            quoted += static_cast<char>(c);
    }
    quoted += "'";
    if (text.size() > kQuoted)
        quoted += " (" + std::to_string(text.size()) + " bytes)";
    return quoted;
}

bool refuse(Error &error, Section section, Problem problem, size_t offset, std::string text)
{
    static constexpr const char *kSections[] = {"file", "description", "state", "events"};
    error.section = section;
    error.problem = problem;
    error.offset = offset;
    error.text = section == Section::Events ? "events: " + std::move(text)
                                            : std::string(kSections[static_cast<int>(section)]) + " byte " +
                                                  std::to_string(offset) + ": " + std::move(text);
    return false;
}

bool parseDescription(std::span<const char> image, Description &description, Error &error)
{
    Compression kind;
    return fileSize(image, error) && unpackDescription(image, description, kind, error);
}

bool parse(std::span<const char> image, SaveFile &save, Error &error)
{
    if (!fileSize(image, error) || !unpackDescription(image, save.description, save.descriptionCompression, error))
        return false;
    std::memcpy(save.info.data(), image.data(), kInfoBytes);
    const uint32_t rawSize = word(image, 40), packedSize = word(image, 44);
    std::vector<char> state;
    return unpack(image.subspan(kStateAt, packedSize), kStateAt, rawSize, kMaxStateBytes, "state",
                  save.stateCompression, state, error) &&
           parseState(std::move(state), save.state, save.events, error);
}

bool parseState(std::vector<char> bytes, State &state, Events &events, Error &error)
{
    return readState(std::move(bytes), state, error) && readEvents(state, events, error);
}
} // namespace storm::save_highseas

#include "internal.hpp"

#include "save_file.hpp" // core's save container: the one that unpacks every save file

#include <cstring>
#include <string_view>
#include <unordered_set>

namespace storm::save_highseas
{
namespace
{
// A picture is a JPEG or 960x540 RGBA. A picture of 256x256 RGBA's size, whatever its bytes, marks the oldest saves,
// whose array counts the game reads differently.
constexpr uint32_t kRgbaPictureBytes = 960 * 540 * 4;
constexpr uint32_t kOldestPictureBytes = 256 * 256 * 4;

uint32_t word(std::span<const char> image, size_t at)
{
    uint32_t value;
    std::memcpy(&value, image.data() + at, sizeof(value));
    return value;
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

// The container's parts, unpacked by core's save container: the description (required: the game writes one with
// every save) and, when `state` is given, the state.
bool unpackParts(std::span<const char> image, Description &description, Compression &descriptionKind,
                 std::vector<char> *state, Compression *stateKind, Error &error)
{
    const storm::save::Bytes file(image.begin(), image.end());
    storm::save::Bytes ext;
    std::string why;
    if (!storm::save::readExtData(file, ext, why))
        return refuse(error, Section::File, Problem::Container, 0, "description: " + why);
    if (ext.empty())
        return refuse(error, Section::File, Problem::Container, 0, "the file has no description");
    const auto kind = [&](size_t at) {
        return storm::save::isZstdFrame(file.data() + at, file.size() - at) ? Compression::Zstd : Compression::Zlib;
    };
    descriptionKind = kind(word(image, 32) + sizeof(uint32_t)); // readExtData checked the offset
    if (state != nullptr)
    {
        if (!storm::save::readState(file, *state, why))
            return refuse(error, Section::File, Problem::Container, 0, "state: " + why);
        *stateKind = kind(sizeof(storm::save::Header) + 2 * sizeof(uint32_t));
    }
    return readDescription(ext, description, error);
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
    return unpackParts(image, description, kind, nullptr, nullptr, error);
}

bool parse(std::span<const char> image, SaveFile &save, Error &error)
{
    std::vector<char> state;
    if (!unpackParts(image, save.description, save.descriptionCompression, &state, &save.stateCompression, error))
        return false;
    std::memcpy(save.info.data(), image.data(), save.info.size()); // the container read a whole header
    return parseState(std::move(state), save.state, save.events, error);
}

bool parseState(std::vector<char> bytes, State &state, Events &events, Error &error)
{
    return readState(std::move(bytes), state, error) && readEvents(state, events, error);
}
} // namespace storm::save_highseas

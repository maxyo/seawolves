#include "texture_file.hpp"

#include "file_read.hpp"
#include "mips.hpp"
#include "storm/render/log.hpp"

#include <bimg/decode.h>
#include <bx/allocator.h>
#include <bx/error.h>
#include <format>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>

namespace storm::texture
{
namespace
{
constexpr char kDdsMagic[4] = {'D', 'D', 'S', ' '};
constexpr char kTxxMagic[8] = {'T', 'X', 'X', ' ', '1', '.', '0', ' '};
// "TXX 1.0 ", then nine int32: [1, format, width, height, 1, levels, row pitch, bits per pixel, 0], then the levels.
constexpr size_t kTxxHeaderBytes = sizeof(kTxxMagic) + 9 * sizeof(int32_t);

} // namespace

TextureContainer DetectTextureContainer(std::span<const uint8_t> head)
{
    if (head.size() >= sizeof(kDdsMagic) && std::memcmp(head.data(), kDdsMagic, sizeof(kDdsMagic)) == 0)
        return TextureContainer::Dds;
    if (head.size() >= sizeof(kTxxMagic) && std::memcmp(head.data(), kTxxMagic, sizeof(kTxxMagic)) == 0)
        return TextureContainer::Txx;
    return TextureContainer::Tx;
}

namespace
{
std::string Lower(std::string_view text)
{
    std::string lower(text);
    std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return lower;
}

// A name given from the game's root ("resource\\skins\\ships\\sails\\x.dds"), by its lower-case form.
bool FromGameRoot(std::string_view lower)
{
    return lower.starts_with("resource\\") || lower.starts_with("resource/");
}

// A name given from the game's root that is not under resource\textures: it is that file or none.
bool OutsideTextures(std::string_view name)
{
    std::string lower = Lower(name);
    std::ranges::replace(lower, '/', '\\');
    return FromGameRoot(lower) && !lower.starts_with("resource\\textures\\");
}
} // namespace

std::string TextureFilePath(std::string_view name)
{
    const std::string lower = Lower(name);
    std::string path = FromGameRoot(lower) ? "" : "resource\\textures\\";
    path += name;
    if (!lower.ends_with(".tx") && !lower.ends_with(".dds") && !lower.ends_with(".txx"))
        path += ".tx";
    const auto separator = [](char c) { return c == '\\' || c == '/'; };
    std::string file;
    for (const char c : path)
        if (!separator(c) || file.empty() || !separator(file.back()))
            file.push_back(c);
    return file;
}

namespace
{
std::optional<std::string> ResolveInFolder(std::string_view name,
                                           const std::function<bool(const std::string &)> &exists)
{
    std::string file = TextureFilePath(name);
    if (exists(file))
        return file;
    std::string base(name);
    const auto strip = [&base](std::string_view extension) {
        const bool has = base.size() > extension.size() &&
                         std::equal(extension.rbegin(), extension.rend(), base.rbegin(),
                                    [](char a, char b) { return a == std::tolower(static_cast<unsigned char>(b)); });
        if (has)
            base.resize(base.size() - extension.size());
        return has;
    };
    strip(".tx");
    for (const std::string_view image : {".png", ".tga", ".bmp", ".jpg", ".dds", ".txx"})
        if (strip(image))
            break;
    // .dds first, as Caribbean Legend's own engine tries it after the named file; the others for the names it would
    // not find (a .png name shipped as .tga.tx).
    for (const std::string_view extension : {".dds", ".tga.tx", ".tx", ".txx"})
        if (file = TextureFilePath(base + std::string(extension)); exists(file))
            return file;
    return std::nullopt;
}
} // namespace

bool IsScreenPicture(std::string_view name)
{
    std::string path = Lower(TextureFilePath(name));
    std::ranges::replace(path, '/', '\\');
    constexpr std::string_view kTextures = "resource\\textures\\";
    if (!path.starts_with(kTextures))
        return false;
    const std::string_view inside = std::string_view(path).substr(kTextures.size());
    return std::ranges::any_of(std::array<std::string_view, 4>{"interfaces\\", "battle_interface\\", "fonts\\", "loading\\"},
                               [inside](std::string_view folder) { return inside.starts_with(folder); });
}

std::optional<std::string> ResolveTextureFile(std::string_view name,
                                              const std::function<bool(const std::string &)> &exists)
{
    if (OutsideTextures(name))
        return ResolveInFolder(name, exists);
    // Caribbean Legend's models name maps in folders that it ships in a folder above ("buildings\x_AO.dds" for the
    // root's x_AO.tga.tx): each folder up to resource\textures is tried in turn.
    std::string path(name);
    while (true)
    {
        if (std::optional<std::string> file = ResolveInFolder(path, exists))
            return file;
        const size_t file_start = path.find_last_of("\\/");
        if (file_start == std::string::npos)
            return std::nullopt;
        std::string folder = path.substr(0, file_start);
        std::ranges::transform(folder, folder.begin(),
                               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (folder == "resource\\textures" || folder == "resource/textures")
            return std::nullopt;
        const size_t folder_start = folder.find_last_of("\\/");
        path =
            (folder_start == std::string::npos ? "" : path.substr(0, folder_start + 1)) + path.substr(file_start + 1);
    }
}

std::optional<std::string> TextureNameInLanguage(std::string_view name, std::string_view language,
                                                 std::string_view other)
{
    const std::string wanted = Lower(language);
    if (wanted.empty() || other.empty() || wanted == Lower(other))
        return std::nullopt;
    size_t start = 0;
    for (size_t end; (end = name.find_first_of("\\/", start)) != std::string_view::npos; start = end + 1)
        if (Lower(name.substr(start, end - start)) == wanted)
            return std::string(name.substr(0, start)).append(other).append(name.substr(end));
    return std::nullopt;
}

namespace
{
// "Resource\\Textures\\Ships\\Rig1.tga.tx" -> "rig1": the file part without .tx and one image extension.
std::string BaseName(std::string_view name)
{
    if (const size_t slash = name.find_last_of("\\/"); slash != std::string_view::npos)
        name.remove_prefix(slash + 1);
    std::string base = Lower(name);
    const auto strip = [&base](std::string_view extension) {
        const bool has = base.size() > extension.size() && base.ends_with(extension);
        if (has)
            base.resize(base.size() - extension.size());
        return has;
    };
    strip(".tx");
    for (const std::string_view image : {".png", ".tga", ".bmp", ".jpg", ".dds", ".txx"})
        if (strip(image))
            break;
    return base;
}
} // namespace

TextureTree::TextureTree(const std::vector<std::string> &files)
{
    for (const std::string &file : files)
        by_base_[BaseName(file)].push_back(Lower(file));
}

TextureTree::Found TextureTree::Find(std::string_view name) const
{
    return Choose(name, std::nullopt);
}

TextureTree::Found TextureTree::FindNear(std::string_view name) const
{
    std::string near = Lower(TextureFilePath(name));
    near.resize(std::min(near.size(), near.find_last_of("\\/")));
    return Choose(name, near);
}

TextureTree::Found TextureTree::Choose(std::string_view name, const std::optional<std::string> &near) const
{
    Found found;
    if (OutsideTextures(name))
        return found;
    const auto entry = by_base_.find(BaseName(name));
    if (entry == by_base_.end())
        return found;
    for (const std::string &file : entry->second)
    {
        std::string folder = file.substr(0, file.find_last_of("\\/"));
        if (std::ranges::find(found.folders, folder) == found.folders.end())
            found.folders.push_back(std::move(folder));
    }
    if (near && found.folders.size() > 1)
    {
        constexpr std::string_view kRoot = "resource\\textures";
        for (std::string above = *near; above.size() > kRoot.size() && above.starts_with(kRoot);
             above.resize(above.find_last_of('\\')))
        {
            std::vector<std::string> below;
            for (const std::string &folder : found.folders)
                if (folder == above || (folder.starts_with(above) && folder[above.size()] == '\\'))
                    below.push_back(folder);
            if (below.empty())
                continue;
            if (below.size() == 1)
                found.folders = std::move(below);
            break;
        }
    }
    if (found.folders.size() != 1)
        return found;
    const auto exists = [&](const std::string &path) {
        return std::ranges::find(entry->second, Lower(path)) != entry->second.end();
    };
    std::string_view file = name;
    if (const size_t slash = file.find_last_of("\\/"); slash != std::string_view::npos)
        file.remove_prefix(slash + 1);
    found.file = ResolveInFolder(found.folders.front() + "\\" + std::string(file), exists);
    found.folders.clear();
    return found;
}

std::span<const uint8_t> TextureFile::level(uint32_t face, uint32_t level) const
{
    size_t offset = payload_offset + face * (dxt_payload_size(layout) / layout.faces);
    for (uint32_t l = 0; l < level; ++l)
        offset += dxt_level_size(layout.format, layout.level_width(l), layout.level_height(l));
    return {bytes.data() + offset,
            dxt_level_size(layout.format, layout.level_width(level), layout.level_height(level))};
}

namespace
{
// The header of a DDS file that holds one texture (a cube map too).
std::optional<TextureFileProblem> ParseDdsHeader(std::span<const uint8_t> bytes, bimg::ImageContainer &image)
{
    if (DetectTextureContainer(bytes) != TextureContainer::Dds)
        return TextureFileProblem{"no DDS magic"};
    if (bytes.size() > UINT32_MAX)
        return TextureFileProblem{std::format("{} bytes: larger than bimg reads", bytes.size())};
    bx::Error error;
    if (!bimg::imageParse(image, bytes.data(), static_cast<uint32_t>(bytes.size()), &error) || !error.isOk())
        return TextureFileProblem{
            std::format("bimg cannot parse the header: {}",
                        std::string_view(error.getMessage().getCPtr(), error.getMessage().getLength()))};
    if (image.m_depth > 1)
        return TextureFileProblem{"a volume texture", true};
    if (image.m_numLayers > 1)
        return TextureFileProblem{std::format("a texture array of {} layers", image.m_numLayers), true};
    return std::nullopt;
}
} // namespace

std::optional<TextureFileProblem> DecodeDdsImage(std::span<const uint8_t> bytes, uint32_t &width, uint32_t &height,
                                                 std::vector<uint8_t> &rgba)
{
    bimg::ImageContainer image{};
    if (auto problem = ParseDdsHeader(bytes, image))
        return problem;
    if (image.m_cubeMap)
        return TextureFileProblem{"a cube map", true};
    bimg::ImageMip top;
    if (image.m_width == 0 || image.m_height == 0 ||
        !bimg::imageGetRawData(image, 0, 0, bytes.data(), static_cast<uint32_t>(bytes.size()), top) ||
        size_t(top.m_data - bytes.data()) + top.m_size > bytes.size())
        return TextureFileProblem{"the file is shorter than its largest level"};
    width = image.m_width;
    height = image.m_height;
    // Block formats decode whole blocks (and bimg rounds the level's size up to them).
    const bool blocks = bimg::isCompressed(top.m_format);
    const uint32_t row = blocks ? blocks_x(width) * 4 : width, rows = blocks ? blocks_x(height) * 4 : height;
    std::vector<uint8_t> texels(size_t(row) * rows * 4);
    bx::DefaultAllocator allocator;
    bimg::imageDecodeToRgba8(&allocator, texels.data(), top.m_data, row, rows, row * 4, top.m_format);
    rgba.resize(size_t(width) * height * 4);
    for (uint32_t y = 0; y < height; ++y)
        std::memcpy(rgba.data() + size_t(y) * width * 4, texels.data() + size_t(y) * row * 4, size_t(width) * 4);
    return std::nullopt;
}

std::optional<TextureFileProblem> ParseDdsTexture(std::vector<uint8_t> bytes, TextureFile &out)
{
    bimg::ImageContainer image{};
    if (auto problem = ParseDdsHeader(bytes, image))
        return problem;
    TextureFile file;
    switch (image.m_format)
    {
    case bimg::TextureFormat::BC1:
        file.layout.format = DxtFormat::Bc1;
        break;
    case bimg::TextureFormat::BC2:
        file.layout.format = DxtFormat::Bc2;
        break;
    case bimg::TextureFormat::BC3:
        file.layout.format = DxtFormat::Bc3;
        break;
    case bimg::TextureFormat::BC4:
        file.layout.format = DxtFormat::Bc4;
        break;
    case bimg::TextureFormat::BC7:
        file.layout.format = DxtFormat::Bc7;
        break;
    default:
        return TextureFileProblem{
            std::format("format {}: only BC1, BC2, BC3, BC4 and BC7 are read", bimg::getName(image.m_format)), true};
    }
    file.layout.width = image.m_width;
    file.layout.height = image.m_height;
    file.layout.levels = image.m_numMips;
    file.layout.faces = image.m_cubeMap ? 6 : 1;
    if (file.layout.width == 0 || file.layout.height == 0 || file.layout.levels == 0)
        return TextureFileProblem{
            std::format("{}x{} with {} levels", file.layout.width, file.layout.height, file.layout.levels)};
    if (image.m_cubeMap && file.layout.width != file.layout.height)
        return TextureFileProblem{std::format("a cube map of {}x{} faces", file.layout.width, file.layout.height)};
    file.source = std::format("DDS {}{}{}", bimg::getName(image.m_format), image.m_srgb ? " sRGB" : "",
                              image.m_cubeMap ? " cube" : "");
    file.payload_offset = image.m_offset;
    if (const uint64_t end = uint64_t(file.payload_offset) + dxt_payload_size(file.layout); end > bytes.size())
        return TextureFileProblem{std::format("the levels need {} bytes, the file has {}", end, bytes.size())};
    file.bytes = std::move(bytes);
    out = std::move(file);
    return std::nullopt;
}

std::optional<TextureFileProblem> ParseTxxTexture(std::vector<uint8_t> bytes, TextureFile &out)
{
    if (bytes.size() < kTxxHeaderBytes || DetectTextureContainer(bytes) != TextureContainer::Txx)
        return TextureFileProblem{"no TXX 1.0 header"};
    int32_t field[9];
    std::memcpy(field, bytes.data() + sizeof(kTxxMagic), sizeof(field));
    const int32_t format = field[1], width = field[2], height = field[3], levels = field[5], pitch = field[6],
                  bits = field[7];
    if (field[0] != 1 || field[4] != 1 || field[8] != 0)
        return TextureFileProblem{
            std::format("header fields {}, {}, {} where 1, 1, 0 are known", field[0], field[4], field[8])};
    // The formats seen in files, by their bits per pixel: 9 BC1 (4), 11 BC3 (8).
    TextureFile file;
    if (format == 9 && bits == 4)
        file.layout.format = DxtFormat::Bc1;
    else if (format == 11 && bits == 8)
        file.layout.format = DxtFormat::Bc3;
    else
        return TextureFileProblem{
            std::format("format {} with {} bits per pixel: only 9 (BC1, 4) and 11 (BC3, 8) are read", format, bits),
            true};
    if (width <= 0 || height <= 0 || levels <= 0 ||
        static_cast<uint32_t>(levels) > full_mip_levels(static_cast<uint32_t>(width), static_cast<uint32_t>(height)))
        return TextureFileProblem{std::format("{}x{} with {} levels", width, height, levels)};
    if (int64_t(pitch) * 8 != int64_t(width) * bits)
        return TextureFileProblem{std::format("row pitch {} for {} texels of {} bits", pitch, width, bits)};
    file.layout.width = static_cast<uint32_t>(width);
    file.layout.height = static_cast<uint32_t>(height);
    file.layout.levels = static_cast<uint32_t>(levels);
    file.payload_offset = kTxxHeaderBytes;
    const uint64_t expected = kTxxHeaderBytes + dxt_payload_size(file.layout);
    if (expected != bytes.size())
        return TextureFileProblem{std::format("the mip chain needs {} bytes, the file has {}", expected, bytes.size())};
    file.source = std::format("TXX {}", file.layout.format == DxtFormat::Bc1 ? "BC1" : "BC3");
    file.bytes = std::move(bytes);
    out = std::move(file);
    return std::nullopt;
}

uint64_t FileSource::bytes() const
{
    uint64_t total = 0;
    for (const Range &range : ranges)
        total += range.bytes;
    return total;
}

std::vector<uint8_t> FileSource::read() const
{
    std::vector<uint8_t> payload(static_cast<size_t>(bytes()));
    io::FileReader file(path);
    bool ok = file.is_open();
    uint64_t at = 0;
    size_t filled = 0;
    for (const Range &range : ranges)
    {
        ok = ok && range.offset >= at && file.skip(static_cast<size_t>(range.offset - at)) &&
             file.read(payload.data() + filled, static_cast<size_t>(range.bytes));
        at = range.offset + range.bytes;
        filled += static_cast<size_t>(range.bytes);
    }
    if (!ok)
    {
        render::Log().error("texture {}: its file cannot be read again", path.string());
        payload.clear();
    }
    return payload;
}
} // namespace storm::texture

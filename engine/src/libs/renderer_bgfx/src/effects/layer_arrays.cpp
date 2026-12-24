#include "effects/layer_arrays.hpp"

#include "shim/device.hpp"
#include "shim/texture_tier.hpp"
#include "storm/render/log.hpp"
#include "texture/core/cache.hpp"
#include "texture/core/service.hpp"
#include "texture/core/texture_file.hpp"
#include "texture/core/tx_header.hpp"

#include <chrono>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <set>

namespace storm::effects
{
namespace
{
// Arrays being made on a worker (asked for, not yet drawable): the worker or the service dropping its task takes them
// off, whether or not a draw ever asks for the array again.
std::atomic<uint32_t> g_building{0};

constexpr uint32_t kLayerArrayVersion = 1; // bump when the arrays' texels change
constexpr char kMagic[8] = {'S', 'T', 'L', 'A', 'Y', 'E', 'R', 'A'};

const char *KindName(render::EffectsLayerKind kind)
{
    constexpr std::array<const char *, render::kEffectsLayerKinds> names{"albedo", "rma", "normal", "painted colour",
                                                                         "painted normal"};
    return names[size_t(kind)];
}

// The painted ground's layers hold numbers in their alpha.
bool HasAlpha(render::EffectsLayerKind kind)
{
    return kind == render::EffectsLayerKind::PaintedColour || kind == render::EffectsLayerKind::PaintedNormal;
}

// A file that cannot be a layer, once per path.
void ReportOnce(const std::string &file, const std::string &why)
{
    static std::mutex mutex;
    static std::set<std::string> reported;
    std::lock_guard lock(mutex);
    if (reported.insert(file).second)
        render::Log().error("layers: {} is not drawn: {}", file, why);
}

struct LayerFile
{
    std::vector<uint8_t> bytes;
    texture::LayerSource source;
};

std::optional<LayerFile> ReadLayer(const std::string &path)
{
    std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
    if (!in)
    {
        ReportOnce(path, "it cannot be read");
        return std::nullopt;
    }
    LayerFile layer;
    layer.bytes.assign(std::istreambuf_iterator<char>(in), {});
    const texture::TextureContainer container = texture::DetectTextureContainer(layer.bytes);
    if (container == texture::TextureContainer::Tx)
    {
        texture::TxHeader header;
        if (layer.bytes.size() < texture::kTxHeaderBytes)
        {
            ReportOnce(path, "a damaged .tx file");
            return std::nullopt;
        }
        std::memcpy(&header, layer.bytes.data(), sizeof(header));
        const auto format = texture::TxFormat(header.format);
        if (const char *problem = texture::tx_header_problem(header))
        {
            ReportOnce(path, problem);
            return std::nullopt;
        }
        if (header.cube() || (format != texture::TxFormat::Dxt1 && format != texture::TxFormat::Dxt3 &&
                              format != texture::TxFormat::Dxt5))
        {
            ReportOnce(path, "a layer is a DXT1, DXT3 or DXT5 texture");
            return std::nullopt;
        }
        if (layer.bytes.size() < texture::kTxHeaderBytes + texture::tx_payload_bytes(header))
        {
            ReportOnce(path, "a damaged .tx file");
            return std::nullopt;
        }
        layer.source.layout.format = format == texture::TxFormat::Dxt1   ? texture::DxtFormat::Bc1
                                     : format == texture::TxFormat::Dxt3 ? texture::DxtFormat::Bc2
                                                                         : texture::DxtFormat::Bc3;
        layer.source.layout.width = header.width;
        layer.source.layout.height = header.height;
        layer.source.layout.levels = header.levels;
        layer.source.levels = std::span<const uint8_t>(layer.bytes).subspan(texture::kTxHeaderBytes);
        return layer;
    }
    texture::TextureFile file;
    const auto problem = container == texture::TextureContainer::Dds
                             ? texture::ParseDdsTexture(std::move(layer.bytes), file)
                             : texture::ParseTxxTexture(std::move(layer.bytes), file);
    if (problem || file.layout.faces != 1 || file.layout.format == texture::DxtFormat::Bc4)
    {
        ReportOnce(path, problem                  ? problem->reason
                         : file.layout.faces != 1 ? "a cube map"
                                                  : "a one-channel BC4 texture");
        return std::nullopt;
    }
    layer.source.layout = file.layout;
    layer.bytes = std::move(file.bytes);
    layer.source.levels = std::span<const uint8_t>(layer.bytes).subspan(file.payload_offset);
    return layer;
}
} // namespace

uint32_t LayerArraysPending()
{
    return g_building.load(std::memory_order_acquire);
}

LayerArrayResult MakeLayerArray(const std::vector<render::EffectsLayerFile> &files, render::EffectsLayerKind kind,
                                uint32_t max_side, texture::GpuFormat format)
{
    const auto started = std::chrono::steady_clock::now();
    std::vector<std::optional<LayerFile>> read(files.size()), alphas(files.size());
    std::vector<std::optional<texture::LayerSource>> sources(files.size());
    const bool colour = kind == render::EffectsLayerKind::Albedo || kind == render::EffectsLayerKind::PaintedColour;
    const texture::TexelSpace texels = colour ? texture::TexelSpace::Colour : texture::TexelSpace::Data;
    const uint32_t shape_key[4] = {kLayerArrayVersion, uint32_t(kind), max_side, uint32_t(format)};
    uint64_t key = texture::hash64(shape_key, sizeof(shape_key), texture::kEncoderVersion);
    LayerArrayResult result;
    for (size_t i = 0; i < files.size(); ++i)
    {
        if (!files[i].file.empty())
            read[i] = ReadLayer(files[i].file);
        if (read[i])
            sources[i] = read[i]->source;
        result.present.push_back(sources[i].has_value());
        key = result.present[i] ? texture::hash64(read[i]->bytes.data(), read[i]->bytes.size(), key)
                                : texture::hash64("absent", 6, key);
        if (read[i] && !files[i].alpha.empty() && (alphas[i] = ReadLayer(files[i].alpha)))
        {
            sources[i]->alpha = &alphas[i]->source;
            key = texture::hash64(alphas[i]->bytes.data(), alphas[i]->bytes.size(), key);
        }
    }
    if (sources.size() == 1)
        sources.push_back(sources.front()); // a texture of one layer is no array to the shaders' samplers
    result.shape = texture::layer_array_shape(sources, max_side);
    if (!result.shape.layers)
        return result;
    const std::filesystem::path &directory = texture::Service::instance().cache_directory();
    texture::DerivedShape shape;
    std::memcpy(shape.magic, kMagic, sizeof(kMagic));
    shape.version = kLayerArrayVersion;
    shape.width = result.shape.width;
    shape.height = result.shape.height;
    shape.levels = result.shape.levels;
    const size_t bytes = texture::layer_array_bytes(result.shape, format);
    if (!directory.empty())
        if (std::optional<texture::Blob> blob = texture::read_derived_file(directory, key, shape, bytes);
            blob && blob->size == bytes)
        {
            result.texels.assign(blob->data.get(), blob->data.get() + blob->size);
            result.cached = true;
        }
    if (!result.cached)
    {
        result.texels = texture::build_layer_array(sources, result.shape, format, texels);
        if (!directory.empty() &&
            texture::write_derived_file(directory, key, shape, result.texels.data(), result.texels.size()) == 0)
            render::Log().warn("layers: the {} array of {} could not be written to the cache", KindName(kind),
                               files[0].file);
    }
    std::string named;
    for (const render::EffectsLayerFile &file : files)
        named += (named.empty() ? "" : " | ") + (file.file.empty() ? "-" : file.file);
    render::Log().info(
        "layers: {} array {}x{}x{} ({} MB) of {} {} in {} ms", KindName(kind), result.shape.width, result.shape.height,
        result.shape.layers, (bytes + (1 << 19)) >> 20, named, result.cached ? "read" : "made",
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count());
    return result;
}
} // namespace storm::effects

namespace storm::render
{

struct EffectsLayerSet::Build
{
    std::atomic<bool> done{false};
    std::atomic<bool> dropped{false}; // the service stopped before making it: asked again by the next draw
    effects::LayerArrayResult result;
};

EffectsLayerSet::EffectsLayerSet(Files files, uint32_t skipped_levels)
    : files_(std::move(files)), skipped_levels_(std::min(skipped_levels, 4u))
{
}

EffectsLayerSet::~EffectsLayerSet()
{
    for (const Array &array : arrays_)
        if (bgfx::isValid(array.handle))
            bgfx::destroy(array.handle);
}

const EffectsLayerSet::Array &EffectsLayerSet::array(EffectsLayerKind kind)
{
    const size_t k = size_t(kind);
    Array &array = arrays_[k];
    if (bgfx::isValid(array.handle))
        return array;
    std::shared_ptr<Build> &build = builds_[k];
    if (build && build->dropped.load(std::memory_order_acquire))
        build.reset();
    if (!build)
    {
        static bool unsupported_logged = false;
        const std::optional<texture::GpuFormat> format = shim::compressed_2d_format(effects::HasAlpha(kind));
        if (!format || shim::Context::instance().caps()->limits.maxTextureLayers < files_[k].size())
        {
            if (Once(unsupported_logged))
                Log().error("layers: this GPU has no {}: the layered and painted materials draw their base only",
                            format ? "texture arrays" : "BC or ETC2 textures");
            build = std::make_shared<Build>(); // never done
            return array;
        }
        build = std::make_shared<Build>();
        collected_[k] = false;
        effects::g_building.fetch_add(1, std::memory_order_acq_rel);
        texture::Service::instance().post(
            [build, files = files_[k], kind,
             side = (effects::HasAlpha(kind) ? kMaxPaintedSide : kMaxSide) >> skipped_levels_, format = *format] {
                build->result = effects::MakeLayerArray(files, kind, side, format);
                build->done.store(true, std::memory_order_release);
                effects::g_building.fetch_sub(1, std::memory_order_acq_rel);
            },
            [build, file = files_[k][0].file] {
                Log().warn("layers: the texture service stopped before the array of {} was made: asked again",
                           file.empty() ? "-" : file);
                build->dropped.store(true, std::memory_order_release);
                effects::g_building.fetch_sub(1, std::memory_order_acq_rel);
            },
            texture::Service::Order::BeforeTranscodes); // the reveal waits for it
        return array;
    }
    if (collected_[k] || !build->done.load(std::memory_order_acquire))
        return array; // made (an array without any layer file has no texture), or still being made
    collected_[k] = true;
    effects::LayerArrayResult &made = build->result;
    if (made.shape.layers)
    {
        const auto gpu_format = [](texture::GpuFormat f) {
            return f == texture::GpuFormat::Bc1        ? bgfx::TextureFormat::BC1
                   : f == texture::GpuFormat::Bc3      ? bgfx::TextureFormat::BC3
                   : f == texture::GpuFormat::Etc2Rgb8 ? bgfx::TextureFormat::ETC2
                                                       : bgfx::TextureFormat::ETC2A;
        };
        const bgfx::TextureFormat::Enum format = gpu_format(*shim::compressed_2d_format(effects::HasAlpha(kind)));
        array.handle = bgfx::createTexture2D(uint16_t(made.shape.width), uint16_t(made.shape.height), true,
                                             uint16_t(made.shape.layers), format, BGFX_TEXTURE_NONE,
                                             bgfx::copy(made.texels.data(), uint32_t(made.texels.size())));
        if (!bgfx::isValid(array.handle))
            Log().error("layers: the {}x{} {} array could not be made: drawn from the base", made.shape.width,
                        made.shape.height, files_[k][0].file);
        else
            array.present = std::move(made.present);
    }
    build->result = {};
    return array;
}

namespace
{
// Models with the same layers share their arrays (a town's terrain pieces).
std::shared_ptr<EffectsLayerSet> SharedSet(const EffectsLayerSet::Files &files, uint32_t skipped_levels)
{
    static std::map<std::pair<EffectsLayerSet::Files, uint32_t>, std::weak_ptr<EffectsLayerSet>> made;
    std::erase_if(made, [](const auto &entry) { return entry.second.expired(); });
    std::weak_ptr<EffectsLayerSet> &entry = made[{files, skipped_levels}];
    std::shared_ptr<EffectsLayerSet> set = entry.lock();
    if (!set)
        entry = set = std::make_shared<EffectsLayerSet>(files, skipped_levels);
    return set;
}
} // namespace

std::shared_ptr<EffectsLayerSet> MakeEffectsLayerSet(const EffectsLayerFiles &files, uint32_t skipped_levels)
{
    EffectsLayerSet::Files by_kind;
    for (size_t kind = 0; kind < files.size(); ++kind)
        for (const std::string &file : files[kind])
            by_kind[kind].push_back({file, {}});
    return SharedSet(by_kind, skipped_levels);
}

std::shared_ptr<EffectsLayerSet> MakeEffectsPaintedMaps(const EffectsPaintedGround &ground, uint32_t skipped_levels)
{
    EffectsLayerSet::Files by_kind;
    by_kind[size_t(EffectsLayerKind::PaintedColour)] = ground.colour;
    by_kind[size_t(EffectsLayerKind::PaintedNormal)] = ground.normal;
    return SharedSet(by_kind, skipped_levels);
}

} // namespace storm::render

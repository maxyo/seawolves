// <folder>_interior_lighting.json and .irradiance: an interior's lighting volumes and the light baked into them.
#include "json_reader.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <span>

namespace storm::scene_data
{
namespace
{
using detail::Json;
using detail::Reader;

// The game engine's limits on a file (its reader refuses anything past them).
constexpr uint32_t kMaxGrids = 128;
constexpr uint32_t kMaxVolumeId = 64;
constexpr uint32_t kMaxPeriod = 3;
constexpr uint64_t kMaxProbes = 8192;
constexpr uint32_t kMaxWindows = 64;
constexpr size_t kProbeFloats = 32; // dc + valid, three first-band vectors (each with an unused w), 16 depths

// One key of a volume's settings of a period; false: it is none.
bool ReadPeriodKey(Reader &reader, const std::string &key, const Json &value, const std::string &path,
                   InteriorPeriodLighting &out)
{
    if (key == "tint")
        return reader.Color(value, path, out.tint), true;
    if (key == "window_bake_tint")
        return reader.Color(value, path, out.window_tint), true;
    if (key == "gi_rays")
        return reader.Int(value, path, out.gi_rays), true;
    float *field = key == "diffuse"                  ? &out.diffuse
                   : key == "tint_mix"               ? &out.tint_mix
                   : key == "exposure_ev"            ? &out.exposure_ev
                   : key == "exterior_ev"            ? &out.exterior_ev
                   : key == "gi_spacing"             ? &out.gi_spacing
                   : key == "gi_strength"            ? &out.gi_strength
                   : key == "gi_smoothing"           ? &out.gi_smoothing
                   : key == "gi_saturation"          ? &out.gi_saturation
                   : key == "gi_directionality"      ? &out.gi_directionality
                   : key == "gi_celestial"           ? &out.gi_celestial
                   : key == "gi_windows"             ? &out.gi_windows
                   : key == "gi_points"              ? &out.gi_points
                   : key == "gi_dark_fill_threshold" ? &out.gi_dark_fill_threshold
                   : key == "gi_dark_fill_strength"  ? &out.gi_dark_fill_strength
                                                     : nullptr;
    if (!field)
        return false;
    reader.Float(value, path, *field);
    return true;
}

void ReadVolume(Reader &reader, const Json &object, const std::string &path, InteriorLightingVolume &out)
{
    reader.Require(object, path, {"id", "position", "rotation", "size"});
    InteriorPeriodLighting day;
    const Json *by_period = nullptr;
    reader.Object(object, path, [&](const std::string &key, const Json &value, const std::string &child) {
        if (key == "id")
            return reader.String(value, child, out.id), true;
        if (key == "name")
            return reader.String(value, child, out.name), true;
        if (key == "enabled")
            return reader.Bool(value, child, out.enabled), true;
        if (key == "static_lighting")
            return reader.Bool(value, child, out.static_lighting), true;
        if (key == "position")
            return reader.Floats(value, child, out.position), true;
        if (key == "rotation")
            return reader.Floats(value, child, out.rotation), true;
        if (key == "size")
            return reader.Floats(value, child, out.size), true;
        if (key == "blend_distance")
            return reader.Float(value, child, out.blend_distance), true;
        if (key == "gi_by_period")
            return by_period = &value, true;
        return ReadPeriodKey(reader, key, value, child, day);
    });
    out.periods.fill(day);
    if (by_period)
    {
        // The day first, whatever the file's order: the others follow it.
        const std::string at = path + ".gi_by_period";
        std::array<const Json *, kPeriods> given{};
        reader.Object(*by_period, at, [&](const std::string &key, const Json &value, const std::string &) {
            const auto period = std::ranges::find(kPeriodNames, key);
            if (period == kPeriodNames.end())
                return false;
            given[size_t(period - kPeriodNames.begin())] = &value;
            return true;
        });
        const auto read = [&](int period, InteriorPeriodLighting &settings) {
            if (!given[size_t(period)])
                return;
            reader.Object(*given[size_t(period)], at + "." + std::string(kPeriodNames[size_t(period)]),
                          [&](const std::string &key, const Json &value, const std::string &child) {
                              return ReadPeriodKey(reader, key, value, child, settings);
                          });
        };
        read(kDay, day);
        out.periods.fill(day);
        for (int period = 0; period < kPeriods; ++period)
            if (period != kDay)
                read(period, out.periods[size_t(period)]);
    }
    for (int a = 0; a < 3; ++a)
        if (!(out.size[a] > 0.0f))
            reader.Error(path + ".size", "must be above 0 on every axis");
    if (out.blend_distance < 0.0f)
        reader.Error(path + ".blend_distance", "must not be negative");
}

// Little-endian reads that count down what is left of the file.
class Bytes
{
  public:
    explicit Bytes(std::string_view bytes) : data_(bytes)
    {
    }
    template <typename T> bool Read(T &out)
    {
        if (data_.size() < sizeof(T))
            return false;
        std::memcpy(&out, data_.data(), sizeof(T));
        data_.remove_prefix(sizeof(T));
        return true;
    }
    bool Take(size_t n, std::string_view &out)
    {
        if (data_.size() < n)
            return false;
        out = data_.substr(0, n);
        data_.remove_prefix(n);
        return true;
    }
    size_t left() const
    {
        return data_.size();
    }

  private:
    std::string_view data_;
};

bool Finite(std::span<const float> values)
{
    for (const float v : values)
        if (!std::isfinite(v))
            return false;
    return true;
}
} // namespace

InteriorLighting ParseInteriorLighting(std::string_view json, Report &report)
{
    Reader reader(report);
    InteriorLighting out;
    Json root;
    if (!reader.Parse(json, root))
        return out;
    reader.Require(root, "$", {"volumes"});
    reader.Object(root, "$", [&](const std::string &key, const Json &value, const std::string &path) {
        if (key == "version")
            return reader.Int(value, path, out.version), true;
        if (key == "window_lighting")
        {
            out.windows.enabled = true;
            reader.Object(value, path, [&](const std::string &k, const Json &v, const std::string &child) {
                if (k == "enabled")
                    return reader.Bool(v, child, out.windows.enabled), true;
                if (k != "day" && k != "night")
                    return false;
                float &intensity = k == "day" ? out.windows.day_intensity : out.windows.night_intensity;
                float &reach = k == "day" ? out.windows.day_reach : out.windows.night_reach;
                reader.Object(v, child, [&](const std::string &field, const Json &number, const std::string &at) {
                    if (field != "intensity" && field != "reach")
                        return false;
                    float &target = field == "intensity" ? intensity : reach;
                    reader.Float(number, at, target);
                    if (target < 0.0f)
                        reader.Error(at, "must not be negative");
                    return true;
                });
                return true;
            });
            return true;
        }
        if (key == "reversed_windows")
        {
            if (!value.is_array())
                return reader.Error(path, "expected a list of window numbers"), true;
            for (size_t i = 0; i < value.size(); ++i)
                reader.Int(value[i], path + "[" + std::to_string(i) + "]", out.reversed_windows.emplace_back());
            return true;
        }
        if (key != "volumes")
            return false;
        if (!value.is_array())
        {
            reader.Error(path, "expected a list of volumes");
            return true;
        }
        for (size_t i = 0; i < value.size(); ++i)
        {
            InteriorLightingVolume volume;
            const size_t errors = report.errors.size();
            ReadVolume(reader, value[i], path + "[" + std::to_string(i) + "]", volume);
            if (report.errors.size() == errors)
                out.volumes.push_back(std::move(volume));
        }
        return true;
    });
    return out;
}

InteriorIrradiance ParseInteriorIrradiance(std::string_view bytes, Report &report)
{
    InteriorIrradiance out;
    const auto fail = [&](const std::string &what) {
        report.errors.push_back("irradiance: " + what);
        return InteriorIrradiance{};
    };
    Bytes in(bytes);
    std::string_view magic;
    uint32_t count = 0;
    if (!in.Take(8, magic) || (magic != "HSEGI001" && magic != "HSEGI002"))
        return fail("not an HSEGI001 or HSEGI002 file");
    const bool with_windows = magic == "HSEGI002";
    if (!in.Read(count) || count > kMaxGrids)
        return fail("expected at most 128 grids");
    for (uint32_t g = 0; g < count; ++g)
    {
        const std::string at = "grid " + std::to_string(g) + ": ";
        uint32_t id_length = 0, period = 0;
        std::string_view id;
        if (!in.Read(id_length) || !in.Read(period))
            return fail(at + "the file ends in its header");
        if (id_length < 1 || id_length > kMaxVolumeId || period > kMaxPeriod)
            return fail(at + "a volume id of 1..64 bytes and a period of 0..3 expected");
        if (!in.Take(id_length, id))
            return fail(at + "the file ends in its volume id");
        IrradianceGrid grid;
        grid.volume = std::string(id);
        grid.period = static_cast<int>(period);
        std::array<uint32_t, 3> dims{};
        std::array<float, 9> box{};
        for (uint32_t &d : dims)
            if (!in.Read(d))
                return fail(at + "the file ends in its dimensions");
        for (float &f : box)
            if (!in.Read(f))
                return fail(at + "the file ends in its box");
        if (!in.Read(grid.key))
            return fail(at + "the file ends in its key");
        if (!Finite(box) || !(box[6] > 0.0f && box[7] > 0.0f && box[8] > 0.0f))
            return fail(at + "its box must be finite with a positive size");
        const uint64_t probes = uint64_t(dims[0]) * dims[1] * dims[2];
        if (probes < 1 || probes > kMaxProbes)
            return fail(at + "1..8192 probes expected");
        if (in.left() < probes * kProbeFloats * sizeof(float))
            return fail(at + "the file ends in its probes");
        for (int a = 0; a < 3; ++a)
        {
            grid.dims[a] = static_cast<int>(dims[a]);
            grid.position[a] = box[a];
            grid.rotation[a] = box[3 + a];
            grid.size[a] = box[6 + a];
        }
        grid.probes.resize(probes);
        for (IrradianceProbe &probe : grid.probes)
        {
            std::array<float, kProbeFloats> f{};
            for (float &v : f)
                in.Read(v);
            if (!Finite(f))
                return fail(at + "a probe value is not finite");
            probe.dc = {f[0], f[1], f[2]};
            probe.valid = f[3] >= 0.5f;
            for (int b = 0; b < 3; ++b)
                probe.l1[b] = {f[4 + 4 * b], f[5 + 4 * b], f[6 + 4 * b]};
            std::memcpy(probe.depth.data(), f.data() + 16, sizeof(probe.depth));
        }
        if (uint32_t windows = 0; with_windows)
        {
            if (!in.Read(windows))
                return fail(at + "the file ends before its windows");
            if (windows > kMaxWindows)
                return fail(at + "at most 64 windows expected");
            grid.windows = static_cast<int>(windows);
            if (windows > 0 && !in.Read(grid.window_key))
                return fail(at + "the file ends in its windows' key");
            // A probe's row is made of vec4s of whole numbers below 2^24, each three windows' bytes, the lowest first.
            const size_t words = (windows + 11) / 12 * 4;
            if (in.left() < probes * words * sizeof(float))
                return fail(at + "the file ends in its windows");
            grid.window_sight.reserve(probes * windows);
            for (uint64_t probe = 0; probe < probes; ++probe)
                for (uint32_t word = 0; word < words; ++word)
                {
                    float packed = 0.0f;
                    in.Read(packed);
                    if (!(packed >= 0.0f && packed < 16777216.0f) || packed != std::floor(packed))
                        return fail(at + "a window word is not three bytes");
                    const uint32_t bytes = static_cast<uint32_t>(packed);
                    for (uint32_t b = 0; b < 3 && word * 3 + b < windows; ++b)
                        grid.window_sight.push_back(static_cast<uint8_t>(bytes >> (8 * b)));
                }
        }
        out.grids.push_back(std::move(grid));
    }
    if (in.left() != 0)
        return fail(std::to_string(in.left()) + " bytes after the last grid");
    return out;
}
} // namespace storm::scene_data

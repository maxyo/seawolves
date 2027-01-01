#include "storm/fx/place_probes.hpp"

#include "storm/fx/bakes.hpp"
#include "storm/fx/hash.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <map>

#include "platform/system.hpp"

namespace storm::fx
{

namespace
{

constexpr float kOpenElevation = 0.258819f;    // sin 15°: "open" counts the directions above this
constexpr uint32_t kFileMagic = 0x43414c50u;   // "PLAC"
constexpr uint32_t kProbesMagic = 0x42525050u; // "PPRB"

struct Reader
{
    std::span<const uint8_t> bytes;
    size_t at = 0;
    bool Take(void *out, size_t size)
    {
        if (size > bytes.size() - at)
            return false;
        std::memcpy(out, bytes.data() + at, size);
        at += size;
        return true;
    }
    template <class T> bool Take(T &value)
    {
        return Take(&value, sizeof(value));
    }
};

void Put(std::vector<uint8_t> &out, const void *data, size_t size)
{
    out.insert(out.end(), static_cast<const uint8_t *>(data), static_cast<const uint8_t *>(data) + size);
}
template <class T> void Put(std::vector<uint8_t> &out, const T &value)
{
    Put(out, &value, sizeof(value));
}

uint8_t Byte(float unit)
{
    return static_cast<uint8_t>(std::lround(255.0f * std::clamp(unit, 0.0f, 1.0f)));
}

// The occlusion raised so that the floor one walks on reads as an open one (ao_volume.hpp kAoWalkLift): what the
// volume adds is local (under a table, behind a barrel, in a corner). Where the whole place is narrow or low (a ship's
// corridor, a hold between its ribs, a hut) the floor has walls within the radius everywhere and sees less than an
// open floor does: the place would go dark as a whole, though its baked colours already hold how light it is.
float LiftToWalk(AoVolume &volume, std::span<const glm::vec3> walk)
{
    std::vector<float> seen;
    seen.reserve(walk.size());
    for (const glm::vec3 &point : walk)
    {
        const glm::vec3 above{point[0], point[1] + volume.cell, point[2]}; // as the receivers read it
        bool within = true;
        for (int k = 0; k < 3; ++k)
            within = within && above[k] >= volume.origin[k] &&
                     above[k] < volume.origin[k] + static_cast<float>(volume.size[k]) * volume.cell;
        if (within)
            seen.push_back(volume.Sample(above, {0.0f, 1.0f, 0.0f}));
    }
    if (seen.empty())
        return 1.0f;
    const auto middle = seen.begin() + static_cast<std::ptrdiff_t>(seen.size() / 2);
    std::nth_element(seen.begin(), middle, seen.end());
    const float lift = std::clamp(kAoOpenSurface / std::max(*middle, 0.05f), 1.0f, kAoWalkLift);
    if (lift > 1.0f)
        for (uint8_t &value : volume.visibility)
            value = static_cast<uint8_t>(std::min(255.0f, std::round(static_cast<float>(value) * lift)));
    return lift;
}

// Ray `r` of the kProbeRays over the whole sphere (a spherical Fibonacci set), turned about y by `turn` radians.
glm::vec3 SphereDirection(int r, float turn)
{
    const float y = 1.0f - (2.0f * static_cast<float>(r) + 1.0f) / static_cast<float>(kProbeRays);
    const float radius = std::sqrt(std::max(0.0f, 1.0f - y * y)), phi = 2.3999632f * static_cast<float>(r) + turn;
    return {radius * std::cos(phi), y, radius * std::sin(phi)};
}

// Ray `r` of the kSkyRays over the upper hemisphere, cosine-weighted around +y (a spiral): each stands for the same
// share of the sky's light.
glm::vec3 SkyDirection(int r, float turn)
{
    const float u = (static_cast<float>(r) + 0.5f) / static_cast<float>(kSkyRays);
    const float radius = std::sqrt(u), phi = 2.3999632f * static_cast<float>(r) + turn;
    return {radius * std::cos(phi), std::sqrt(std::max(0.0f, 1.0f - u)), radius * std::sin(phi)};
}

// The turn of a cell's rays where the cells are turned against each other (no banding between them).
float ProbeTurn(size_t cell)
{
    return static_cast<float>((cell * 2654435761u) % 1000) * 0.0062831853f;
}

constexpr float kEyeHeight = 1.6f; // metres over the floor one walks on

// Whether no sky gets into a room: from the eyes of one who walks there, no surface seen has a way out to the sky
// (nor has the eye itself). A room with a window, a mouth or a hole one can see the light of has; most rooms are shells
// closed all round, whose windows are pictures.
bool Sealed(const Occluders &occluders, std::span<const glm::vec3> walk, float reach, uint64_t &rays)
{
    for (size_t w = 0; w < walk.size(); ++w)
    {
        const glm::vec3 eye = walk[w] + glm::vec3(0.0f, kEyeHeight, 0.0f);
        for (int r = 0; r < kProbeRays; ++r)
        {
            const glm::vec3 d = SphereDirection(r, ProbeTurn(w));
            const std::optional<Occluders::Hit> seen = occluders.Closest(eye, d, reach);
            ++rays;
            if (!seen)
            {
                if (d.y > 0.0f)
                    return false;
                continue;
            }
            // In front of the surface, not on it: a ray from the surface itself may start behind it.
            const glm::vec3 at = eye + d * std::max(seen->t - 0.02f, 0.0f);
            for (int s = 0; s < kSkyRays; ++s)
            {
                ++rays;
                if (!occluders.Occluded(at, SkyDirection(s, ProbeTurn(w * kProbeRays + r)), reach))
                    return false;
            }
        }
    }
    return true;
}

// Cells whose every ray up is closed (inside the geometry) next to open ones: the most closed of those.
void CloseInside(VisibilityVolume &v, const std::vector<uint8_t> &closed)
{
    const std::vector<uint8_t> baked = v.sky_open;
    const size_t count = v.Cells();
    const int step[3] = {1, v.size[0], v.size[0] * v.size[1]};
    for (size_t c = 0; c < count; ++c)
    {
        if (!closed[c])
            continue;
        const int at[3] = {static_cast<int>(c % v.size[0]), static_cast<int>((c / v.size[0]) % v.size[1]),
                           static_cast<int>(c / (static_cast<size_t>(v.size[0]) * v.size[1]))};
        int least[2] = {256, 256};
        for (int k = 0; k < 3; ++k)
            for (int s = -1; s <= 1; s += 2)
            {
                if (at[k] + s < 0 || at[k] + s >= v.size[k])
                    continue;
                const size_t o = c + static_cast<size_t>(static_cast<std::ptrdiff_t>(s) * step[k]);
                if (closed[o])
                    continue;
                least[0] = std::min<int>(least[0], baked[o * 2]);
                least[1] = std::min<int>(least[1], baked[o * 2 + 1]);
            }
        if (least[0] < 256)
        {
            v.sky_open[c * 2] = static_cast<uint8_t>(least[0]);
            v.sky_open[c * 2 + 1] = static_cast<uint8_t>(least[1]);
        }
    }
}

} // namespace

PlaceProbes BakePlaceProbes(const Occluders &occluders, std::span<const glm::vec3> positions,
                            std::span<const uint32_t> indices, const ProbeParams &params)
{
    PlaceProbes probes;
    if (indices.empty() || occluders.Empty())
        return probes;
    glm::vec3 lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f};
    for (const uint32_t i : indices)
        if (i < positions.size())
        {
            lo = glm::min(lo, positions[i]);
            hi = glm::max(hi, positions[i]);
        }
    const float diagonal = glm::distance(lo, hi);
    if (params.lo[0] <= params.hi[0])
    {
        lo = glm::max(lo, params.lo);
        hi = glm::min(hi, params.hi);
    }
    for (int k = 0; k < 3; ++k)
        if (!(lo[k] <= hi[k]))
            return probes;
    // One cell of margin on every side; the cell grows until the grid fits the budget and a 3D texture.
    float cell = std::max(params.cell, 0.05f);
    std::array<int, 3> size{};
    for (;; cell *= 1.1f)
    {
        size_t cells = 1;
        bool fits = true;
        for (int k = 0; k < 3; ++k)
        {
            size[k] = static_cast<int>(std::ceil((hi[k] - lo[k]) / cell)) + 2;
            cells *= static_cast<size_t>(size[k]);
            fits = fits && size[k] <= (params.ao_radius > 0.0f && k == 1 ? kProbeMaxSide / 2 : kProbeMaxSide);
        }
        if (fits && cells <= params.max_cells)
            break;
    }
    VisibilityVolume &v = probes.visibility;
    v.cell = cell;
    v.size = size;
    v.origin = lo - cell;
    const size_t count = v.Cells();
    v.sky_open.assign(count * 2, 0);
    const bool near = params.near_sky > 0.0f, ao = params.ao_radius > 0.0f;
    if (near)
        probes.near_sky.assign(count, 0);
    if (ao)
    {
        probes.ao.size = size;
        probes.ao.origin = v.origin;
        probes.ao.cell = cell;
        probes.ao.visibility.assign(count * kAoLobes, 255);
    }
    const float reach = std::min(params.reach, diagonal + cell);
    const float ao_radius = ao ? std::max(params.ao_radius, kAoRadiusCells * cell) : 0.0f;
    // Below, the ground or floor is met at ao_radius in every place: an open figure or wall foot reads as in a room
    // whatever the cell (with the wider reach the ground within 4 m darkened every figure on open ground).
    const float ao_below = ao ? params.ao_radius : 0.0f;
    std::vector<uint8_t> closed(count, 0);
    // A room no sky gets into: none for any cell, the ones behind its walls too. These are thinner than a cell, the
    // filter reads both their sides, and the open sky out there would light the joints and edges in here.
    probes.sealed = !params.walk.empty() && Sealed(occluders, params.walk, reach, probes.rays);
    const int sky_rays = probes.sealed ? 0 : kSkyRays;
    std::atomic<uint64_t> rays{0}, cpu_us{0};
    ParallelRanges(count, params.threads, [&](size_t first, size_t last) {
        const double began = storm::platform::system::ThreadCpuMs(); // what a bake costs whatever else runs
        uint64_t traced = 0;
        for (size_t c = first; c < last; ++c)
        {
            const int x = static_cast<int>(c % size[0]), y = static_cast<int>((c / size[0]) % size[1]),
                      z = static_cast<int>(c / (static_cast<size_t>(size[0]) * size[1]));
            const glm::vec3 o = v.origin + (glm::vec3(x, y, z) + 0.5f) * cell;
            const float turn = params.turned ? ProbeTurn(c) : 0.0f;
            float up = 0.0f, sky = 0.0f, sky_near = 0.0f;
            float high = 0.0f, high_open = 0.0f;
            // The sky: its own rays, spread by their cosine to +y (each counts the same), to the place's bounds. They
            // are the same whether or not the lobes are baked: the rain, the sun's reach and the sky light read them.
            for (int r = 0; r < sky_rays; ++r)
            {
                const glm::vec3 d = SkyDirection(r, turn);
                const std::optional<Occluders::Hit> hit = occluders.Closest(o, d, reach);
                ++traced;
                up += 1.0f;
                sky += hit ? 0.0f : 1.0f;
                sky_near += hit && hit->t < params.near_sky ? 0.0f : 1.0f;
                if (d[1] > kOpenElevation)
                {
                    // Open: the directions the sun can stand in (a strip of low sky seen under the edge of a roof
                    // opens a place little: by the same shares).
                    high += 1.0f;
                    high_open += hit ? 0.0f : 1.0f;
                }
            }
            // The occlusion lobes: the whole sphere, never turned (fine cells must agree with their neighbours), each
            // ray no further than the occlusion's radius on its side. Each lobe weighs the directions by their cosine
            // to its axis (the receiver's hemisphere). An occluder at distance t counts 1 - (t / radius)²: table tops
            // and barrels a little away still count nearly fully and only the far end of the radius fades. Whichever
            // side of it the ray meets: the places' models are not wound one way. (A cell behind a wall is dark
            // towards the room for it; the receivers read one cell off their surface, where no such cell is mixed in.)
            float occlusion[kAoLobes] = {}, lobe_total[kAoLobes] = {};
            for (int r = 0; ao && r < kProbeRays; ++r)
            {
                const glm::vec3 d = SphereDirection(r, 0.0f);
                const float radius = d[1] > 0.0f ? ao_radius : ao_below;
                const std::optional<Occluders::Hit> hit = occluders.Closest(o, d, radius);
                ++traced;
                const float t = hit && hit->t < radius ? hit->t / radius : 1.0f;
                for (int k = 0; k < kAoLobes; ++k)
                {
                    const float w = std::max(glm::dot(d, AoLobeAxes()[k]), 0.0f);
                    lobe_total[k] += w;
                    if (t < 1.0f)
                        occlusion[k] += (1.0f - t * t) * w;
                }
            }
            v.sky_open[c * 2] = Byte(up > 0.0f ? sky / up : 0.0f);
            v.sky_open[c * 2 + 1] = Byte(high > 0.0f ? high_open / high : 0.0f);
            closed[c] = sky <= 0.0f ? 1 : 0;
            if (near)
                probes.near_sky[c] = Byte(up > 0.0f ? sky_near / up : 0.0f);
            if (ao)
                for (int k = 0; k < kAoLobes; ++k)
                    probes.ao.visibility[c * kAoLobes + k] = Byte(1.0f - occlusion[k] / lobe_total[k]);
        }
        rays += traced;
        cpu_us += static_cast<uint64_t>(std::max(0.0, storm::platform::system::ThreadCpuMs() - began) * 1000.0);
    });
    probes.rays += rays.load();
    probes.cpu_ms = static_cast<double>(cpu_us.load()) / 1000.0;
    CloseInside(v, closed);
    if (ao && !params.walk.empty())
        probes.walk_lift = LiftToWalk(probes.ao, params.walk);
    if (ao)
        probes.contact =
            BakeContactOcclusion(occluders, positions, indices, params.ground, v, params.threads, probes.contact_stats);
    return probes;
}

uint64_t PlaceKey(const PlaceGeometry &geometry, const ProbeParams &params)
{
    Hasher h;
    h.Value(kPlaceBakeVersion).Value(kProbeRays).Value(kSkyRays);
    h.Span(geometry.positions).Span(geometry.indices);
    // The alpha masks: each one's texels once, then per triangle which mask and its reference; the texture
    // coordinates only where they place a mask.
    std::map<const AlphaMask *, uint32_t> masks;
    for (size_t t = 0; t < geometry.cut.size(); ++t)
    {
        const Occluders::Cut &cut = geometry.cut[t];
        if (!cut.mask)
            continue;
        auto [at, added] = masks.try_emplace(cut.mask.get(), static_cast<uint32_t>(masks.size()));
        if (added)
            h.Value(cut.mask->width).Value(cut.mask->height).Span(std::span<const uint8_t>(cut.mask->alpha));
        h.Value(static_cast<uint64_t>(t)).Value(at->second).Value(cut.reference);
        if (geometry.uvs.size() == geometry.positions.size())
            for (int k = 0; k < 3; ++k)
                h.Span(std::span<const float>(geometry.uvs[geometry.indices[3 * t + k]]));
    }
    h.Bytes(&params.lo, sizeof(params.lo)).Bytes(&params.hi, sizeof(params.hi));
    h.Value(params.cell).Value(params.max_cells).Value(params.reach).Value(params.turned).Value(params.near_sky);
    h.Value(params.ao_radius).Span(std::span<const glm::vec3>(params.walk));
    h.Span(std::span<const glm::vec3>(params.ground));
    return h.Result();
}

std::span<const uint8_t> PlaceFile::Find(PlaceSection kind, uint64_t key) const
{
    for (const Section &s : sections_)
        if (s.kind == kind && s.key == key)
            return s.bytes;
    return {};
}

void PlaceFile::Put(PlaceSection kind, uint64_t key, std::vector<uint8_t> bytes, size_t keep)
{
    std::erase_if(sections_, [&](const Section &s) { return s.kind == kind && s.key == key; });
    sections_.push_back({kind, key, std::move(bytes)});
    size_t of_kind = 0;
    for (const Section &s : sections_)
        of_kind += s.kind == kind ? 1 : 0;
    for (auto it = sections_.begin(); of_kind > std::max<size_t>(1, keep) && it != sections_.end();)
        if (it->kind == kind)
        {
            it = sections_.erase(it); // the oldest first
            --of_kind;
        }
        else
            ++it;
}

std::vector<uint8_t> PlaceFile::Encode(uint64_t place_key) const
{
    std::vector<uint8_t> out;
    fx::Put(out, kFileMagic);
    fx::Put(out, kPlaceBakeVersion);
    fx::Put(out, place_key);
    fx::Put(out, static_cast<uint32_t>(sections_.size()));
    for (const Section &s : sections_)
    {
        fx::Put(out, static_cast<uint32_t>(s.kind));
        fx::Put(out, s.key);
        fx::Put(out, static_cast<uint64_t>(s.bytes.size()));
        fx::Put(out, s.bytes.data(), s.bytes.size());
    }
    return out;
}

std::optional<PlaceFile> PlaceFile::Decode(std::span<const uint8_t> bytes, uint64_t place_key, std::string &error)
{
    Reader in{bytes};
    uint32_t magic = 0, version = 0, count = 0;
    uint64_t key = 0;
    if (!in.Take(magic) || !in.Take(version) || !in.Take(key) || !in.Take(count))
    {
        error = "shorter than its header";
        return std::nullopt;
    }
    if (magic != kFileMagic || version != kPlaceBakeVersion || key != place_key)
    {
        error = "another place or version";
        return std::nullopt;
    }
    PlaceFile file;
    for (uint32_t i = 0; i < count; ++i)
    {
        uint32_t kind = 0;
        uint64_t section_key = 0, size = 0;
        if (!in.Take(kind) || !in.Take(section_key) || !in.Take(size) || size > bytes.size() - in.at)
        {
            error = "a section runs past its end";
            return std::nullopt;
        }
        std::vector<uint8_t> data(bytes.begin() + static_cast<std::ptrdiff_t>(in.at),
                                  bytes.begin() + static_cast<std::ptrdiff_t>(in.at + size));
        in.at += size;
        file.sections_.push_back({static_cast<PlaceSection>(kind), section_key, std::move(data)});
    }
    if (in.at != bytes.size())
    {
        error = "bytes after its last section";
        return std::nullopt;
    }
    return file;
}

std::vector<uint8_t> EncodeProbes(const PlaceProbes &probes)
{
    const VisibilityVolume &v = probes.visibility;
    std::vector<uint8_t> out;
    out.reserve(64 + v.sky_open.size() + probes.near_sky.size() + probes.ao.visibility.size());
    fx::Put(out, kProbesMagic);
    fx::Put(out, v.size.data(), 12);
    fx::Put(out, v.origin);
    fx::Put(out, v.cell);
    fx::Put(out, probes.rays);
    const uint8_t parts[2] = {static_cast<uint8_t>(probes.near_sky.empty() ? 0 : 1),
                              static_cast<uint8_t>(probes.ao.Empty() ? 0 : 1)};
    fx::Put(out, parts, 2);
    fx::Put(out, v.sky_open.data(), v.sky_open.size());
    fx::Put(out, probes.near_sky.data(), probes.near_sky.size());
    fx::Put(out, probes.ao.visibility.data(), probes.ao.visibility.size());
    const ContactOcclusion &contact = probes.contact;
    fx::Put(out, static_cast<uint32_t>(contact.side));
    fx::Put(out, contact.own);
    fx::Put(out, static_cast<uint32_t>(contact.Bricks()));
    fx::Put(out, contact.brick.data(), contact.brick.size() * sizeof(uint16_t));
    fx::Put(out, contact.lobes.data(), contact.lobes.size());
    return out;
}

std::optional<PlaceProbes> DecodeProbes(std::span<const uint8_t> bytes, std::string &error)
{
    Reader in{bytes};
    PlaceProbes probes;
    VisibilityVolume &v = probes.visibility;
    uint32_t magic = 0;
    uint8_t parts[2] = {};
    if (!in.Take(magic) || !in.Take(v.size.data(), 12) || !in.Take(v.origin) || !in.Take(v.cell) ||
        !in.Take(probes.rays) || !in.Take(parts, 2) || magic != kProbesMagic)
    {
        error = "no probes header";
        return std::nullopt;
    }
    for (int k = 0; k < 3; ++k)
        if (v.size[k] <= 0 || v.size[k] > kProbeMaxSide)
        {
            error = "a grid no 3D texture holds";
            return std::nullopt;
        }
    const size_t cells = v.Cells();
    if (!(v.cell > 0.0f) || parts[0] > 1 || parts[1] > 1 ||
        bytes.size() - in.at < cells * (2 + (parts[0] ? 1 : 0) + (parts[1] ? kAoLobes : 0)))
    {
        error = "its size does not match its cells";
        return std::nullopt;
    }
    v.sky_open.resize(cells * 2);
    in.Take(v.sky_open.data(), v.sky_open.size());
    if (parts[0])
    {
        probes.near_sky.resize(cells);
        in.Take(probes.near_sky.data(), cells);
    }
    if (parts[1])
    {
        probes.ao.size = v.size;
        probes.ao.origin = v.origin;
        probes.ao.cell = v.cell;
        probes.ao.visibility.resize(cells * kAoLobes);
        in.Take(probes.ao.visibility.data(), probes.ao.visibility.size());
    }
    ContactOcclusion &contact = probes.contact;
    uint32_t side = 0, bricks = 0;
    if (!in.Take(side) || !in.Take(contact.own) || !in.Take(bricks) || side >= kProbeMaxSide || bricks > 0xffffu)
    {
        error = "no contact occlusion header";
        return std::nullopt;
    }
    contact.side = static_cast<int>(side);
    const size_t samples = side ? bricks * contact.SamplesPerBrick() * kAoLobes : 0;
    if (bytes.size() - in.at != (side ? cells * sizeof(uint16_t) : 0) + samples)
    {
        error = "its contact occlusion does not match its cells";
        return std::nullopt;
    }
    if (side)
    {
        contact.brick.resize(cells);
        in.Take(contact.brick.data(), cells * sizeof(uint16_t));
        contact.lobes.resize(samples);
        in.Take(contact.lobes.data(), samples);
        if (*std::max_element(contact.brick.begin(), contact.brick.end()) > bricks)
        {
            error = "a cell names a brick that is not there";
            return std::nullopt;
        }
    }
    return probes;
}

} // namespace storm::fx

#include "storm/fx/contact_occlusion.hpp"

#include "storm/fx/bakes.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <utility>

#include "platform/system.hpp"

namespace storm::fx
{

namespace
{

// How far from where one walks things still get it, in metres, rounded up to whole cells: crates stand on no walkable
// ground.
constexpr float kBeside = 1.4f, kAbove = 1.4f;
constexpr int kLeastSide = 3; // finer cells (a deck's) show what stands on the floor in their own occlusion
constexpr int kReceiverRays = 16;
constexpr float kLeastOcclusion = 0.1f; // of a surface's sky: less cannot be seen

constexpr float kGoldenAngle = 2.3999632f;
// Of a lobe, what the half of space behind a plane holds that stands across it at the cosine 1 / sqrt(3) to its axis.
constexpr float kBehindPlane = 0.5f * (1.0f - 0.57735027f);

float Closeness(float distance)
{
    return std::clamp((kContactReach - distance) / (kContactFalloff * kContactReach), 0.0f, 1.0f);
}

const std::array<glm::vec3, kContactRays> &SphereRays()
{
    static const std::array<glm::vec3, kContactRays> rays = [] {
        std::array<glm::vec3, kContactRays> out;
        for (int r = 0; r < kContactRays; ++r)
        {
            const float y = 1.0f - (2.0f * static_cast<float>(r) + 1.0f) / static_cast<float>(kContactRays);
            const float radius = std::sqrt(std::max(0.0f, 1.0f - y * y)), phi = kGoldenAngle * static_cast<float>(r);
            out[r] = {radius * std::cos(phi), y, radius * std::sin(phi)};
        }
        return out;
    }();
    return rays;
}

// The visible share of each lobe where `distance` tells how far a ray runs (the reach or more: nothing).
template <class Distance> std::array<float, kAoLobes> Lobes(const Distance &distance)
{
    std::array<float, kAoLobes> taken{}, total{};
    for (const glm::vec3 &d : SphereRays())
    {
        const float closeness = Closeness(distance(d));
        for (int k = 0; k < kAoLobes; ++k)
        {
            const float w = std::max(glm::dot(d, AoLobeAxes()[k]), 0.0f);
            total[k] += w;
            taken[k] += closeness * w;
        }
    }
    for (int k = 0; k < kAoLobes; ++k)
        taken[k] = 1.0f - taken[k] / total[k];
    return taken;
}

// What an open floor takes of its lobes, read one step above it between samples that stand anywhere against it: the
// most of any such standing, so an open floor is never darkened.
float OwnPlane(float step)
{
    const auto seen = [&](float height) {
        const std::array<float, kAoLobes> lobes =
            Lobes([&](const glm::vec3 &d) { return d.y < 0.0f ? height / -d.y : kContactReach; });
        return AoVolume::Combine(lobes.data(), {0.0f, 1.0f, 0.0f});
    };
    float least = 1.0f;
    for (int i = 0; i <= 8; ++i)
    {
        const float low = static_cast<float>(i) / 8.0f;
        least = std::min(least, glm::mix(seen((1.0f + low) * step), seen(low * step), low));
    }
    return (1.0f - least) / kBehindPlane;
}

// Calls `at(point, face normal)` over the triangle, the points no farther than `step` apart.
template <class At>
void OverTriangle(const glm::vec3 &a, const glm::vec3 &b, const glm::vec3 &c, float step, const At &at)
{
    const glm::vec3 cross = glm::cross(b - a, c - a);
    const float area = glm::length(cross);
    if (area < 1e-8f)
        return;
    const float longest = std::max({glm::distance(a, b), glm::distance(b, c), glm::distance(a, c)});
    const int rows = std::max(1, static_cast<int>(std::ceil(longest / step)));
    const float scale = 1.0f / static_cast<float>(rows);
    for (int i = 0; i < rows; ++i)
        for (int j = 0; j < 2 * (rows - i) - 1; ++j)
        {
            // The middles of the small triangles it falls into.
            const float in = j & 1 ? 2.0f / 3.0f : 1.0f / 3.0f;
            const float u = (static_cast<float>(i) + in) * scale, v = (static_cast<float>(j / 2) + in) * scale;
            at(a + (b - a) * u + (c - a) * v, cross / area);
        }
}

struct Cells
{
    const VisibilityVolume &grid;

    glm::ivec3 of(const glm::vec3 &world) const
    {
        return glm::ivec3(glm::floor((world - grid.origin) / grid.cell));
    }
    bool holds(const glm::ivec3 &c) const
    {
        return c.x >= 0 && c.y >= 0 && c.z >= 0 && c.x < grid.size[0] && c.y < grid.size[1] && c.z < grid.size[2];
    }
    size_t index(const glm::ivec3 &c) const
    {
        return (static_cast<size_t>(c.z) * grid.size[1] + c.y) * grid.size[0] + c.x;
    }
};

// The cells within reach of where one walks.
std::vector<uint8_t> NearGround(const Cells &cells, std::span<const glm::vec3> ground)
{
    std::vector<uint8_t> walked(cells.grid.Cells(), 0), near(walked.size(), 0);
    for (size_t t = 0; t + 2 < ground.size(); t += 3)
        OverTriangle(ground[t], ground[t + 1], ground[t + 2], 0.5f * cells.grid.cell,
                     [&](const glm::vec3 &p, const glm::vec3 &) {
                         if (const glm::ivec3 c = cells.of(p); cells.holds(c))
                             walked[cells.index(c)] = 1;
                     });
    const auto reach = [&](float metres) { return static_cast<int>(std::ceil(metres / cells.grid.cell)); };
    const glm::ivec3 low{-reach(kBeside), 0, -reach(kBeside)}, high{reach(kBeside), reach(kAbove), reach(kBeside)};
    glm::ivec3 c;
    for (c.z = 0; c.z < cells.grid.size[2]; ++c.z)
        for (c.y = 0; c.y < cells.grid.size[1]; ++c.y)
            for (c.x = 0; c.x < cells.grid.size[0]; ++c.x)
            {
                if (!walked[cells.index(c)])
                    continue;
                glm::ivec3 o;
                for (o.z = low.z; o.z <= high.z; ++o.z)
                    for (o.y = low.y; o.y <= high.y; ++o.y)
                        for (o.x = low.x; o.x <= high.x; ++o.x)
                            if (cells.holds(c + o))
                                near[cells.index(c + o)] = 1;
            }
    return near;
}

// What the things around take of a surface's sky, read at `from` off it.
float Taken(const Occluders &occluders, const glm::vec3 &from, const glm::vec3 &normal)
{
    const glm::vec3 side = glm::normalize(
        glm::cross(normal, std::abs(normal.y) < 0.9f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f)));
    const glm::vec3 other = glm::cross(normal, side);
    float taken = 0.0f;
    for (int r = 0; r < kReceiverRays; ++r)
    {
        const float u = (static_cast<float>(r) + 0.5f) / static_cast<float>(kReceiverRays),
                    phi = kGoldenAngle * static_cast<float>(r);
        const glm::vec3 d =
            (side * std::cos(phi) + other * std::sin(phi)) * std::sqrt(u) + normal * std::sqrt(1.0f - u);
        if (const std::optional<Occluders::Hit> hit = occluders.Closest(from, d, kContactReach))
            taken += Closeness(hit->t);
    }
    return taken / static_cast<float>(kReceiverRays);
}

} // namespace

float ContactOcclusion::Light(const VisibilityVolume &grid, const glm::vec3 &world, const glm::vec3 &normal) const
{
    if (Empty())
        return 1.0f;
    const Cells cells{grid};
    const float steps = static_cast<float>(side);
    const glm::vec3 from = world + normal * (grid.cell / steps);
    const glm::ivec3 cell = cells.of(from);
    if (!cells.holds(cell) || brick[cells.index(cell)] == 0)
        return 1.0f;
    const size_t edge = static_cast<size_t>(side) + 1,
                 first = (brick[cells.index(cell)] - 1u) * SamplesPerBrick() * kAoLobes;
    const glm::vec3 at =
        glm::clamp(((from - grid.origin) / grid.cell - glm::vec3(cell)) * steps, glm::vec3(0.0f), glm::vec3(steps));
    const glm::ivec3 low = glm::min(glm::ivec3(at), glm::ivec3(side - 1));
    const glm::vec3 share = at - glm::vec3(low);
    float seen[kAoLobes] = {};
    for (int corner = 0; corner < 8; ++corner)
    {
        const glm::ivec3 o{corner & 1, (corner >> 1) & 1, corner >> 2}, c = low + o;
        float w = 1.0f;
        for (int k = 0; k < 3; ++k)
            w *= o[k] ? share[k] : 1.0f - share[k];
        const size_t sample = first + ((c.z * edge + c.y) * edge + c.x) * kAoLobes;
        for (int k = 0; k < kAoLobes; ++k)
            seen[k] += w * static_cast<float>(lobes[sample + k]) / 255.0f;
    }
    float sum = 0.0f, squares = 0.0f;
    for (const glm::vec3 &axis : AoLobeAxes())
    {
        const float w = std::max(glm::dot(normal, axis), 0.0f);
        sum += w;
        squares += w * w;
    }
    const float open = 1.0f - 0.5f * own * (1.0f - squares / sum);
    return std::pow(std::min(AoVolume::Combine(seen, normal) / open, 1.0f), kContactPower);
}

ContactOcclusion BakeContactOcclusion(const Occluders &occluders, std::span<const glm::vec3> positions,
                                      std::span<const uint32_t> indices, std::span<const glm::vec3> ground,
                                      const VisibilityVolume &grid, unsigned threads, ContactStats &stats)
{
    stats = {};
    ContactOcclusion contact;
    const int side = static_cast<int>(std::lround(grid.cell / kContactCell));
    if (ground.empty() || side < kLeastSide)
        return contact;
    const Cells cells{grid};
    const std::vector<uint8_t> near = NearGround(cells, ground);
    std::atomic<uint64_t> rays{0}, cpu_us{0};
    const auto timed = [&](auto &&work) {
        return [&, work](size_t first, size_t last) {
            const double began = storm::platform::system::ThreadCpuMs();
            rays += work(first, last);
            cpu_us += static_cast<uint64_t>(std::max(0.0, storm::platform::system::ThreadCpuMs() - began) * 1000.0);
        };
    };

    // The cells some surface is occluded in, as it will read them. Either face of it: the places' models are not wound
    // one way.
    std::vector<std::atomic<uint8_t>> needed(near.size());
    const float step = grid.cell / static_cast<float>(side);
    ParallelRanges(indices.size() / 3, threads, timed([&](size_t first, size_t last) {
                       uint64_t traced = 0;
                       for (size_t t = first; t < last; ++t)
                       {
                           const glm::vec3 &a = positions[indices[3 * t]], &b = positions[indices[3 * t + 1]],
                                           &c = positions[indices[3 * t + 2]];
                           const glm::ivec3 low = glm::max(cells.of(glm::min(a, glm::min(b, c)) - step), glm::ivec3(0)),
                                            high = glm::min(cells.of(glm::max(a, glm::max(b, c)) + step),
                                                            glm::ivec3(grid.size[0], grid.size[1], grid.size[2]) - 1);
                           bool any = false;
                           glm::ivec3 o;
                           for (o.z = low.z; o.z <= high.z && !any; ++o.z)
                               for (o.y = low.y; o.y <= high.y && !any; ++o.y)
                                   for (o.x = low.x; o.x <= high.x && !any; ++o.x)
                                       any = near[cells.index(o)] &&
                                             !needed[cells.index(o)].load(std::memory_order_relaxed);
                           if (!any)
                               continue;
                           OverTriangle(a, b, c, 2.0f * step, [&](const glm::vec3 &p, const glm::vec3 &face) {
                               for (const glm::vec3 &normal : {face, -face})
                               {
                                   const glm::vec3 from = p + normal * step;
                                   const glm::ivec3 cell = cells.of(from);
                                   if (!cells.holds(cell) || !near[cells.index(cell)] ||
                                       needed[cells.index(cell)].load(std::memory_order_relaxed))
                                       continue;
                                   traced += kReceiverRays;
                                   if (Taken(occluders, from, normal) >= kLeastOcclusion)
                                       needed[cells.index(cell)].store(1, std::memory_order_relaxed);
                               }
                           });
                       }
                       return traced;
                   }));
    std::vector<uint32_t> bricks;
    for (size_t c = 0; c < needed.size(); ++c)
        if (needed[c].load(std::memory_order_relaxed))
            bricks.push_back(static_cast<uint32_t>(c));

    const auto fits = [&] {
        const ContactOcclusion::Stack stack = contact.StackOf(bricks.size(), grid);
        return stack.across > 0 && 2 * static_cast<size_t>(grid.size[1]) + stack.rows <= kProbeMaxSide &&
               bricks.size() * contact.SamplesPerBrick() * kAoLobes <= kContactBytes;
    };
    for (contact.side = side; contact.side > 1 && !fits();)
        --contact.side;
    stats.rays = rays.load();
    if (bricks.empty() || contact.side < 2)
    {
        stats.refused = bricks.size();
        return {};
    }
    contact.own = OwnPlane(grid.cell / static_cast<float>(contact.side));
    contact.brick.assign(near.size(), 0);
    contact.lobes.resize(bricks.size() * contact.SamplesPerBrick() * kAoLobes);
    for (size_t b = 0; b < bricks.size(); ++b)
        contact.brick[bricks[b]] = static_cast<uint16_t>(b + 1);
    // Neighbours repeat the samples on their shared side: the first brick of those a sample is in traces it, the others
    // copy it.
    const int edge = contact.side + 1;
    const auto lobes_of = [&](size_t b, const glm::ivec3 &s) {
        return contact.lobes.data() + (b * contact.SamplesPerBrick() + (s.z * edge + s.y) * edge + s.x) * kAoLobes;
    };
    const auto traced_in = [&](size_t b, const glm::ivec3 &cell, const glm::ivec3 &s) {
        std::pair<size_t, glm::ivec3> out{b, s};
        glm::ivec3 o;
        for (o.z = s.z == 0 ? -1 : 0; o.z <= (s.z == contact.side ? 1 : 0); ++o.z)
            for (o.y = s.y == 0 ? -1 : 0; o.y <= (s.y == contact.side ? 1 : 0); ++o.y)
                for (o.x = s.x == 0 ? -1 : 0; o.x <= (s.x == contact.side ? 1 : 0); ++o.x)
                    if (cells.holds(cell + o))
                        if (const size_t n = contact.brick[cells.index(cell + o)]; n && n - 1 < out.first)
                            out = {n - 1, s - o * contact.side};
        return out;
    };
    const auto each_sample = [&](size_t b, const auto &at) {
        const size_t c = bricks[b], row = grid.size[0], layer = row * grid.size[1];
        const glm::ivec3 cell{static_cast<int>(c % row), static_cast<int>(c % layer / row),
                              static_cast<int>(c / layer)};
        glm::ivec3 s;
        for (s.z = 0; s.z < edge; ++s.z)
            for (s.y = 0; s.y < edge; ++s.y)
                for (s.x = 0; s.x < edge; ++s.x)
                    at(cell, s, traced_in(b, cell, s));
    };
    ParallelRanges(bricks.size(), threads, timed([&](size_t first, size_t last) {
                       uint64_t traced = 0;
                       for (size_t b = first; b < last; ++b)
                           each_sample(b, [&](const glm::ivec3 &cell, const glm::ivec3 &s, const auto &owner) {
                               if (owner.first != b)
                                   return;
                               const glm::vec3 from =
                                   grid.origin +
                                   grid.cell * (glm::vec3(cell) + glm::vec3(s) / static_cast<float>(contact.side));
                               const std::array<float, kAoLobes> seen = Lobes([&](const glm::vec3 &d) {
                                   const std::optional<Occluders::Hit> hit = occluders.Closest(from, d, kContactReach);
                                   return hit ? hit->t : kContactReach;
                               });
                               uint8_t *out = lobes_of(b, s);
                               for (int k = 0; k < kAoLobes; ++k)
                                   out[k] = static_cast<uint8_t>(std::lround(255.0f * std::clamp(seen[k], 0.0f, 1.0f)));
                               traced += kContactRays;
                           });
                       return traced;
                   }),
                   8);
    for (size_t b = 0; b < bricks.size(); ++b)
        each_sample(b, [&](const glm::ivec3 &, const glm::ivec3 &s, const auto &owner) {
            if (owner.first != b)
                std::copy_n(lobes_of(owner.first, owner.second), kAoLobes, lobes_of(b, s));
        });
    stats.rays = rays.load();
    stats.cpu_ms = static_cast<double>(cpu_us.load()) / 1000.0;
    return contact;
}

} // namespace storm::fx

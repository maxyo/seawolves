#include "ship_foam_patches.hpp"

#include <algorithm>
#include <cmath>

namespace storm::sea
{
namespace
{

constexpr float kKnotsPerMetrePerSecond = 1.9438446f;
constexpr float kMaxStep = 0.25f;         // seconds: a longer frame advances the patches by this much
constexpr uint32_t kMaxLaidPerFrame = 32; // per source

// A uniform number in [0, 1) from an integer (a 32-bit integer mixer, 24 bits of it), so a hull's patches are the
// same in every run.
float Hash(uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return static_cast<float>(x & 0xffffffu) / 16777216.0f;
}

float Smoothstep(float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    return (3.0f - 2.0f * t) * t * t;
}

bool Finite(const ShipFoamHull &h)
{
    return std::isfinite(h.middle.x) && std::isfinite(h.middle.y) && std::isfinite(h.forward.x) &&
           std::isfinite(h.forward.y) && std::isfinite(h.length) && std::isfinite(h.beam) && std::isfinite(h.speed);
}

// The waterline's half beam at `share` of its length from the stern (0..1), between its stations.
float HalfBeamAt(const ShipFoamHull &hull, float share)
{
    const float at = std::clamp(share * 8.0f - 0.5f, 0.0f, 7.0f);
    const int k = std::min(static_cast<int>(at), 6);
    const float half = hull.half_beam[k] + (hull.half_beam[k + 1] - hull.half_beam[k]) * (at - static_cast<float>(k));
    return half > 0.0f ? half : 0.32f * hull.beam; // a hull without stations: that engine's share of its beam
}

double Distance(glm::dvec2 a, glm::dvec2 b)
{
    return glm::length(a - b);
}

} // namespace

size_t ShipFoamPatches::Count() const
{
    size_t count = 0;
    for (const Track &t : tracks_)
        count += t.patches.size();
    return count;
}

void ShipFoamPatches::Update(const scene_data::FftShipFoamPatches &settings, std::span<const ShipFoamHull> hulls,
                             glm::dvec3 camera, float dt)
{
    dt = std::isfinite(dt) ? std::clamp(dt, 0.0f, kMaxStep) : 0.0f;
    if (settings.strength <= 0.0f || settings.maximum_ships <= 0 || settings.maximum_patches <= 0)
        return tracks_.clear();

    // The hulls within reach of the camera (or whose patches are), nearest first, the player's before all; a hull
    // that already has patches counts as nearer, so two at about the same distance do not trade places.
    struct Candidate
    {
        const ShipFoamHull *hull;
        float rank;
    };
    std::vector<Candidate> chosen;
    const auto eye = [&](glm::dvec2 p) {
        return std::sqrt(glm::dot(p - glm::dvec2{camera.x, camera.z}, p - glm::dvec2{camera.x, camera.z}) +
                         camera.y * camera.y);
    };
    for (const ShipFoamHull &h : hulls)
    {
        if (!Finite(h) || h.length <= 0.0f || h.beam <= 0.0f || glm::dot(h.forward, h.forward) < 0.001f)
            continue;
        double distance = eye(h.middle);
        const auto track =
            std::find_if(tracks_.begin(), tracks_.end(), [&](const Track &t) { return t.identity == h.identity; });
        if (track != tracks_.end())
            for (const Patch &p : track->patches)
                distance = std::min(distance, eye(p.origin));
        if (distance > settings.far_distance + 0.5 * h.length)
            continue;
        const float rank = h.player ? -1.0f : static_cast<float>(distance) * (track != tracks_.end() ? 0.85f : 1.0f);
        chosen.push_back({&h, rank});
    }
    std::stable_sort(chosen.begin(), chosen.end(),
                     [](const Candidate &a, const Candidate &b) { return a.rank < b.rank; });
    if (chosen.size() > static_cast<size_t>(settings.maximum_ships))
        chosen.resize(static_cast<size_t>(settings.maximum_ships));

    std::vector<Track> kept;
    kept.reserve(chosen.size());
    const size_t ships = chosen.size();
    for (size_t k = 0; k < ships; ++k)
    {
        const ShipFoamHull &h = *chosen[k].hull;
        const auto old =
            std::find_if(tracks_.begin(), tracks_.end(), [&](const Track &t) { return t.identity == h.identity; });
        const bool fresh = old == tracks_.end();
        kept.push_back(fresh ? Track{} : std::move(*old));
        // the patches shared evenly, the remainder to the nearest
        const size_t patches = static_cast<size_t>(settings.maximum_patches);
        const size_t budget = std::min(patches / ships + (k < patches % ships ? 1 : 0), kMaxPerShip);
        Advance(settings, h, kept.back(), fresh, budget, dt);
    }
    tracks_ = std::move(kept);
}

void ShipFoamPatches::Advance(const scene_data::FftShipFoamPatches &s, const ShipFoamHull &hull, Track &track,
                              bool fresh, size_t budget, float dt)
{
    const glm::vec2 forward = glm::normalize(hull.forward);
    const glm::vec2 side{-forward.y, forward.x};
    const glm::dvec2 f{forward}, l{side};
    // The sources: the bow's sides at their station behind the stem, on the waterline; the stern's point.
    const float bow_station = (0.5f - s.bow_trail_position * 0.8f) * hull.length;
    const float bow_half = HalfBeamAt(hull, bow_station / hull.length + 0.5f);
    const std::array<glm::dvec2, 3> point = {
        hull.middle + f * static_cast<double>(bow_station) - l * static_cast<double>(bow_half),
        hull.middle + f * static_cast<double>(bow_station) + l * static_cast<double>(bow_half),
        hull.middle - f * static_cast<double>(0.5f * hull.length + s.stern_offset)};
    if (fresh)
    {
        track.identity = hull.identity;
        track.middle = hull.middle;
        track.forward = forward;
        track.point = point;
    }
    // A hull farther than it could have sailed since the last frame was moved (a new scene, a jump): its trail starts
    // again.
    const float jump = std::min(dt * hull.speed * 4.0f + 2.0f, 20.0f);
    if (Distance(hull.middle, track.middle) > jump)
    {
        track.patches.clear();
        track.to_next = {};
        track.point = point;
        track.forward = forward;
        fresh = true;
    }
    track.middle = hull.middle;

    for (Patch &p : track.patches)
        p.age += dt;
    std::erase_if(track.patches, [](const Patch &p) { return p.age >= p.lifetime; });
    const auto drop_oldest = [&] {
        track.patches.erase(std::max_element(track.patches.begin(), track.patches.end(),
                                             [](const Patch &a, const Patch &b) { return a.age < b.age; }));
    };
    while (track.patches.size() > budget)
        drop_oldest();

    // The speed's share between the slow and the full speed: the trail's length and the patches' sizes.
    const float fast =
        Smoothstep((hull.speed * kKnotsPerMetrePerSecond - s.minimum_speed) / (s.full_speed - s.minimum_speed));
    const float slow = 1.0f - fast;
    const float trail = fast * s.fast_length + slow * s.slow_length;
    const float reach = std::min(trail, hull.length * 1.14f);
    // A patch every so many metres, farther apart when the budget would not cover the trail.
    const float spacing = std::max(0.28f / s.emission_rate * s.eddy_size,
                                   budget > 0 ? (2.0f * reach + 1.25f * trail) / static_cast<float>(budget) : 0.0f);
    const bool moving = hull.speed * kKnotsPerMetrePerSecond > s.minimum_speed && dt > 0.0f && budget > 0;
    const uint32_t id = static_cast<uint32_t>(hull.identity ^ (hull.identity >> 32));

    for (uint32_t source = 0; source < 3; ++source)
    {
        const bool stern = source == 2;
        // the gaps between patches: a share of the spacing between these (the stern's patches closer)
        const float near_share = stern ? 0.6375f : 0.75f, far_share = stern ? 1.0625f : 1.25f;
        float &to_next = track.to_next[source];
        if (fresh)
            to_next = spacing * ((stern ? 0.1275f : 0.15f) + (stern ? 0.51f : 0.7f) * Hash(id * 31u + source * 991u));
        const glm::dvec2 from = track.point[source], to = point[source];
        const float travelled = static_cast<float>(Distance(from, to));
        uint32_t laid = 0;
        while (moving && travelled >= 1e-5f && to_next <= travelled && laid < kMaxLaidPerFrame)
        {
            ++laid;
            const uint32_t n = ++track.laid;
            const float along = to_next / travelled;
            const float r1 = Hash(n * 3u + id * 7349u + source), r2 = Hash(source * 199u + n * 3137u + id);
            to_next += spacing * (near_share * (1.0f - r2) + far_share * r2);
            glm::vec2 d = track.forward * (1.0f - along) + forward * along;
            d = glm::dot(d, d) > 1e-8f ? glm::normalize(d) : forward;
            const glm::vec2 across{-d.y, d.x};

            Patch p;
            float offset = 0.0f, outward = 0.0f;
            // which way it is pushed off the hull: the bow's to its side, the stern's to the side it was laid on
            const float sign = stern ? (r1 < 0.5f ? -1.0f : 1.0f) : (source == 0 ? -1.0f : 1.0f);
            if (stern)
            {
                const float edge = std::abs(2.0f * r1 - 1.0f);
                p.density = (1.0f - edge) * s.core_strength + edge * s.edge_strength;
                p.length = ((1.0f - r1) * 0.3f + r1 * 0.42f) * s.eddy_size * (slow * 0.55f + fast);
                p.width = hull.beam * s.stern_width * 0.28f;
                if (n & 1u)
                    offset = ((r2 - 0.5f) * 0.12f + 0.06f) * hull.beam * s.stern_width;
                outward = 0.5f * hull.beam + s.spread * hull.speed * 0.15f * 0.28f * fast;
                p.drift = sign * across * (s.spread * hull.speed * 0.02f);
                p.lifetime = std::min(trail / std::max(hull.speed, 0.1f), s.lifetime);
                p.growth = ((1.0f - r2) * 0.2f + r2 * 0.3f) * hull.speed * s.spread;
                p.drag = s.flow_drag;
                p.density *= s.stern_strength * (slow * 0.12f + fast) * 0.4f;
            }
            else
            {
                p.density = s.edge_strength;
                const float eddy = (r1 * 0.34f + (1.0f - r1) * 0.24f) * s.eddy_size;
                p.length = std::max(spacing * 1.28f, eddy) * (slow * 0.55f + fast);
                p.width = std::max(s.bow_width * 0.65f, hull.beam * 0.32f) * ((1.0f - r2) * 0.85f + r2 * 1.15f) *
                          (slow * 0.7f + fast);
                if (n & 1u)
                    offset = sign * p.width * 0.25f;
                outward = std::max(0.5f * hull.beam - bow_half, 0.0f);
                p.lifetime = s.lifetime;
                p.growth = ((1.0f - r2) * 0.8f + r2 * 1.2f) * hull.speed * s.bow_spread;
                p.drag = s.flow_drag * 1.1f;
                p.density *= s.bow_strength * (slow * 0.12f + fast) * 1.1f;
            }
            const glm::dvec2 at = from + (to - from) * static_cast<double>(along);
            p.origin = at + glm::dvec2{across} * static_cast<double>(offset) -
                       glm::dvec2{d} * static_cast<double>(p.length * 0.82f);
            // pushed so that it comes to rest `outward` metres off its source, carried along with the hull
            const float settle = std::max(1.0f - std::exp(-p.drag), 0.01f);
            p.velocity = sign * across * (outward * p.drag / settle) + d * (hull.speed * s.advection);
            p.drift -= d * (hull.speed * s.drift * 0.2f);
            const float turn = (r1 - 0.5f) * 0.5f; // radians off the hull's way
            p.axis = d * std::cos(turn) + across * std::sin(turn);
            p.age = dt * (1.0f - along); // laid during this frame
            p.seed = r1;
            p.stern = stern;
            if (track.patches.size() >= budget)
                drop_oldest();
            track.patches.push_back(p);
        }
        to_next = std::max(to_next - travelled, 0.0f);
    }
    track.point = point;
    track.forward = forward;
}

void ShipFoamPatches::Patches(const scene_data::FftShipFoamPatches &s, glm::dvec2 origin, glm::dvec3 camera,
                              std::vector<render::EffectsShipFoamPatch> &out) const
{
    out.clear();
    const float span = s.far_distance - s.near_distance;
    for (const Track &t : tracks_)
        for (const Patch &p : t.patches)
        {
            const float life = p.age / p.lifetime;
            const float fade = 1.0f - Smoothstep((life - 0.64f) / 0.36f);
            const float pushed = p.drag > 0.0f ? (1.0f - std::exp(-p.drag * p.age)) / p.drag : p.age;
            const glm::dvec2 at = p.origin + glm::dvec2{p.velocity * pushed + p.drift * p.age};
            const glm::dvec2 eye = at - glm::dvec2{camera.x, camera.z};
            const float distance = static_cast<float>(std::sqrt(glm::dot(eye, eye) + camera.y * camera.y));
            const float near = 1.0f - Smoothstep((distance - s.near_distance) / span);
            const float density = std::exp(-s.decay * life) * fade * near * p.density;
            if (density <= 1e-4f)
                continue;
            const float stretched =
                1.0f - std::exp(-s.animation_speed * (0.8f + 0.4f * p.seed) / s.animation_duration * p.age);
            const float grown = p.growth * 4.8f * (1.0f - std::exp(-0.4583f * p.age));
            const glm::vec2 place = glm::vec2{at - origin};
            out.push_back({{place.x, place.y, p.axis.x, p.axis.y},
                           {p.length * (1.0f + stretched * s.stretch) + 0.3f * grown, p.width + grown, density, p.seed},
                           {life, p.age, p.stern ? 1.0f : 0.0f, 0.0f}});
        }
}

} // namespace storm::sea

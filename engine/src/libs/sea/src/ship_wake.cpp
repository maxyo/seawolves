#include "ship_wake.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace storm::sea
{
namespace
{
using scene_data::FftShipWake;
using scene_data::FftWakeArm;

constexpr float kKnotsPerMetrePerSecond = 1.9438446f;

float Smooth(float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// An arm at a speed (knots): its slow shape turning into its fast one between its slow and fast speeds, rising from
// its minimum speed, with that engine's limits on each field.
struct Arm
{
    float height, half_width, length, slope, decay, tail_width, offset, hull_length;
};
Arm ArmAt(const FftWakeArm &arm, float knots)
{
    const float minimum = std::max(arm.minimum_speed, 0.0f);
    const float slow = std::max(arm.slow_speed, minimum + 0.01f);
    const float fast = std::max(arm.fast_speed, slow + 0.01f);
    const float s = Smooth((knots - slow) / std::max(fast - slow, 0.01f));
    const auto at = [&](float scene_data::FftWakeShape::*field) {
        return std::lerp(arm.slow.*field, arm.fast.*field, s);
    };
    Arm out{};
    out.height = arm.enabled ? std::max(at(&scene_data::FftWakeShape::height), 0.0f) *
                                   Smooth((knots - minimum) / std::max(slow - minimum, 0.01f))
                             : 0.0f;
    out.half_width = std::max(std::max(arm.thickness, 0.01f) * at(&scene_data::FftWakeShape::width) * 0.5f, 0.025f);
    out.length = std::max(at(&scene_data::FftWakeShape::length), 0.1f);
    const float angle = std::clamp(at(&scene_data::FftWakeShape::angle), 0.0f, 70.0f);
    out.slope = std::tan(angle * std::numbers::pi_v<float> / 180.0f);
    out.decay = std::max(at(&scene_data::FftWakeShape::decay), 0.0f);
    out.tail_width = std::clamp(at(&scene_data::FftWakeShape::tail_width), 0.1f, 4.0f);
    out.offset = arm.offset + at(&scene_data::FftWakeShape::offset);
    out.hull_length = std::clamp(at(&scene_data::FftWakeShape::hull_length), 0.0f, 2.0f);
    return out;
}

// What an emitter reaches, along its heading from the hull's middle (ahead positive) and to either side.
struct Reach
{
    float ahead, astern, side;
};

struct Built
{
    render::EffectsShipWakeEmitter emitter;
    Reach reach;
};

Built Build(const FftShipWake &wake, const ShipWakeHull &hull)
{
    const float knots = std::max(hull.speed, 0.0f) * kKnotsPerMetrePerSecond;
    const Arm bow = ArmAt(wake.bow, knots), stern = ArmAt(wake.stern, knots), keel = ArmAt(wake.keel, knots);
    const float length = std::max(hull.length, 0.1f), beam = std::max(hull.beam, 0.1f);
    glm::vec2 forward = hull.forward;
    const float norm = glm::length(forward);
    forward = norm > 0.0001f ? forward / norm : glm::vec2(0.0f, 1.0f);

    // How far the bow's arm follows the hull's side: from the slow shape's to the fast one's between the bend's speeds.
    const float bend_start = std::max(wake.bow_bend_start_speed, 0.0f);
    const float bend_range = std::max(std::max(wake.bow_bend_end_speed, bend_start + 0.01f) - bend_start, 0.01f);
    const float bend =
        std::pow(Smooth((knots - bend_start) / bend_range), std::clamp(wake.bow_bend_power, 0.25f, 4.0f));
    const float follow =
        std::lerp(std::max(wake.bow.slow.hull_follow, 0.0f), std::clamp(wake.bow.fast.hull_follow, 0.0f, 1.0f), bend);

    render::EffectsShipWakeEmitter e;
    e.pose = {0.0f, 0.0f, forward.x, forward.y};
    e.hull = {length, beam, 1.0f, follow};
    e.bow = {bow.height, bow.half_width, bow.length, bow.slope};
    e.stern = {stern.height, stern.half_width, stern.length, stern.slope};
    e.keel = {keel.height, keel.half_width, keel.length, keel.slope};
    // The hull's contact foam: its strength times the foam's (0 with the foam disabled).
    e.decay = {bow.decay, stern.decay, keel.decay,
               std::clamp(wake.contact_strength, 0.0f, 1.0f) * std::max(wake.foam_strength, 0.0f)};
    for (int k = 0; k < 8; ++k)
        e.waterline[k / 4][k % 4] = std::max(hull.half_beam[k], 0.0f);
    e.shape = {std::clamp(wake.bow_flare_start, 0.1f, 1.5f), std::clamp(wake.stern_separation, 0.0f, 1.0f),
               std::clamp(wake.keel_crest, 0.1f, 0.8f), std::clamp(wake.keel_trough, 0.0f, 1.0f)};
    e.offsets = {bow.offset, stern.offset, keel.offset, wake.bow_tip_offset};
    e.geometry = {length * bow.hull_length + bow.length, length * std::clamp(wake.bow_hull_reach, 0.05f, 1.0f),
                  length * std::clamp(wake.bow_flare_smoothing, 0.01f, 1.0f),
                  std::clamp(wake.keel_trough_length, 0.02f, 0.5f)};
    e.widths = {bow.tail_width, stern.tail_width, keel.tail_width, std::clamp(wake.keel_crest_length, 0.02f, 0.5f)};

    // The reach (not that engine's own box: one that holds every ridge and its foam): the bow's arm starts its offset
    // and tip ahead of the hull's front, the arms run their length astern, each ridge as wide as its widened tail
    // measured across the arm's slant, plus a metre.
    const float half = 0.5f * length;
    const float tip = std::abs(wake.bow_tip_offset);
    const float foam_width = std::max({1.0f, wake.bow_foam_width, wake.stern_foam_width});
    const auto ridge = [&](const Arm &arm) {
        return arm.half_width * std::max(arm.tail_width, 1.0f) * foam_width * std::sqrt(1.0f + arm.slope * arm.slope);
    };
    Reach reach;
    reach.ahead = half + std::max(bow.offset, 0.0f) + tip + 1.0f;
    reach.astern = std::max({e.geometry.x - half - bow.offset + tip, half + stern.offset + stern.length,
                             half + keel.offset + keel.length}) +
                   1.0f;
    reach.side = std::max({0.5f * beam + e.geometry.x * bow.slope + ridge(bow), 0.5f * beam + 2.0f * wake.foam_radius,
                           0.5f * beam * e.shape.y + stern.length * stern.slope + ridge(stern),
                           keel.length * keel.slope + ridge(keel)}) +
                 1.0f;
    return {e, reach};
}

// The box's centre (from the hull's middle, along the heading) and its bounds about it.
glm::vec2 BoxCentre(const Built &b)
{
    return glm::vec2(b.emitter.pose.z, b.emitter.pose.w) * (0.5f * (b.reach.ahead - b.reach.astern));
}
glm::vec2 BoxHalf(const Built &b)
{
    const float along = 0.5f * (b.reach.ahead + b.reach.astern);
    const float fx = std::abs(b.emitter.pose.z), fz = std::abs(b.emitter.pose.w);
    return {fx * along + fz * b.reach.side, fz * along + fx * b.reach.side};
}
} // namespace

render::EffectsShipWakeEmitter BuildShipWakeEmitter(const FftShipWake &wake, const ShipWakeHull &hull,
                                                    glm::dvec2 origin)
{
    Built b = Build(wake, hull);
    const glm::vec2 middle(hull.middle - origin);
    const glm::vec2 centre = middle + BoxCentre(b), extent = BoxHalf(b);
    b.emitter.pose.x = middle.x;
    b.emitter.pose.y = middle.y;
    b.emitter.bounds = {centre.x - extent.x, centre.y - extent.y, centre.x + extent.x, centre.y + extent.y};
    return b.emitter;
}

ShipWakeSquare ShipWakeSquareOf(const FftShipWake &wake, const ShipWakeHull *around, glm::dvec2 fallback)
{
    const float smallest = std::max(wake.minimum_world_size, 64.0f);
    if (!around)
        return {fallback, smallest};
    const Built b = Build(wake, *around);
    const float diagonal = std::hypot(2.0f * b.reach.side, b.reach.ahead + b.reach.astern);
    return {around->middle + glm::dvec2(BoxCentre(b)), std::max(smallest, 1.25f * diagonal)};
}

size_t ShipWakeEmitters(const FftShipWake &wake, std::span<const ShipWakeHull> hulls, const ShipWakeSquare &square,
                        size_t limit, std::vector<render::EffectsShipWakeEmitter> &out)
{
    out.clear();
    struct Near
    {
        double distance;
        render::EffectsShipWakeEmitter emitter;
    };
    std::vector<Near> meeting;
    const float half = 0.5f * square.size;
    for (const ShipWakeHull &hull : hulls)
    {
        const render::EffectsShipWakeEmitter e = BuildShipWakeEmitter(wake, hull, square.centre);
        if (e.bow.x <= 0.0f && e.stern.x <= 0.0f && e.keel.x <= 0.0f && e.decay.w <= 0.0f)
            continue; // too slow for any arm, no contact foam
        if (e.bounds.x > half || e.bounds.y > half || e.bounds.z < -half || e.bounds.w < -half)
            continue;
        meeting.push_back({glm::length(glm::dvec2(e.pose.x, e.pose.y)), e});
    }
    std::sort(meeting.begin(), meeting.end(), [](const Near &a, const Near &b) { return a.distance < b.distance; });
    for (size_t i = 0; i < meeting.size() && i < limit; ++i)
        out.push_back(meeting[i].emitter);
    return meeting.size();
}

} // namespace storm::sea

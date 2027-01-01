#include "sea_lid.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace storm::sea
{
namespace
{
// The surface is looked at on arcs around the eye, each farther out by this share, from one to the other (metres):
// beyond the last a metre of wave is a pixel or two. Up to kNear the arcs are close enough for the second cascade's
// waves too (its crests are not guessed there: a harbour calms them); farther out only the long ones are read and the
// others may stand anywhere on them.
constexpr float kFirst = 2.0f, kNear = 30.0f, kLast = 600.0f;
constexpr float kFartherNear = 1.15f, kFarther = 1.2f;
constexpr int kAcross = 13;      // the points of an arc
constexpr float kMargin = 0.08f; // over the waves (metres): they and the eye move until the plane is used
constexpr float kBelowEye = 0.25f;
constexpr float kSteep = 0.9f; // a look this far down sees the water all round: a level plane
// The plane is as low as it gets at this distance (metres): what stands near fills most of the picture.
constexpr float kLowestAt = 20.0f;
constexpr int kHeights = 5; // the plane's heights tried at the eye
} // namespace

std::optional<Lid> SeaLid(const ocean::Field &field, const glm::vec3 &eye, const glm::vec3 &look, float half_width)
{
    const bool round = std::abs(look.y) > kSteep;
    const glm::vec2 flat = round ? glm::vec2(1.0f, 0.0f) : glm::normalize(glm::vec2(look.x, look.z));
    const glm::vec2 side(-flat.y, flat.x);
    const float turn = round ? 3.14159265f : half_width;
    const size_t cascades = field.Layout().size(), near_cascades = std::min<size_t>(2, cascades);
    const float above_near = field.MeanLevel() + field.HighestFrom(near_cascades) + kMargin;
    const float above_far = field.MeanLevel() + field.HighestFrom(1) + kMargin;
    struct Crest
    {
        float ahead, height;
    };
    std::vector<Crest> crests;
    float highest_crest = -1.0e9f;
    float lowest = -1.0e9f; // the plane's height at the eye must be over the water the eye stands over
    for (float r = kFirst; r < kLast; r *= r < kNear ? kFartherNear : kFarther)
    {
        const bool near = r < kNear;
        for (int i = 0; i < kAcross; ++i)
        {
            const float a = turn * (2.0f * static_cast<float>(i) / (kAcross - 1) - 1.0f);
            const glm::vec2 at = (flat * std::cos(a) + side * std::sin(a)) * r;
            const glm::vec3 offset = field.Offset(eye.x + at.x, eye.z + at.y, near ? near_cascades : 1);
            const float ahead = glm::dot(at + glm::vec2(offset.x, offset.z), flat);
            const float height = offset.y + (near ? above_near : above_far);
            highest_crest = std::max(highest_crest, height);
            if (round || ahead < kFirst)
                lowest = std::max(lowest, height);
            else
                crests.push_back({ahead, height});
        }
    }
    for (const Crest &c : crests)
        if (c.ahead <= 2.0f * kFirst)
            lowest = std::max(lowest, c.height);
    const float highest = eye.y - kBelowEye;
    if (lowest > highest)
        return std::nullopt;
    // Between the water under the eye and the eye: the height whose slope over the crests farther out brings the plane
    // lowest at kLowestAt.
    const float low = std::min(std::max(lowest, above_near), highest);
    float best_height = highest, best_slope = 0.0f, best = 1.0e9f;
    for (int i = 0; i < kHeights; ++i)
    {
        const float height = glm::mix(low, highest, static_cast<float>(i) / (kHeights - 1));
        float slope = 0.0f;
        for (const Crest &c : crests)
            slope = std::max(slope, (c.height - height) / c.ahead);
        if (height + slope * kLowestAt < best)
            best = height + slope * kLowestAt, best_height = height, best_slope = slope;
    }
    const glm::vec3 normal(best_slope * flat.x, -1.0f, best_slope * flat.y);
    const float w = best_height - best_slope * glm::dot(glm::vec2(eye.x, eye.z), flat);
    return Lid{glm::vec4(normal, w) / glm::length(normal), highest_crest};
}
} // namespace storm::sea

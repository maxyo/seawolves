#include "gun_crew.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <tuple>

namespace
{

constexpr float kPlaceBelowGun = 0.6f; // metres from the deck under the gunner to the bore
constexpr std::array<float, kCoverClips> kShotMoment{0.6333f, 0.7333f, 0.8f, 0.8333f};
constexpr float kSlowestCover = 0.8f;
constexpr float kFastestCover = 1.8f;

} // namespace

std::vector<int> MatchGunPlaces(std::span<const GunPlace> places, const ShipGuns &guns)
{
    std::vector<std::tuple<float, int, int>> pairs; // distance squared, place, gun
    for (int place = 0; place < static_cast<int>(places.size()); ++place)
    {
        for (int gun = 0; gun < static_cast<int>(guns.size()); ++gun)
        {
            if (places[place].side != guns[gun].side)
                continue;
            const auto from = guns[gun].position - places[place].position;
            const bool broadside = guns[gun].side == ShipGun::Side::Left || guns[gun].side == ShipGun::Side::Right;
            const float along = broadside ? from.z : from.x;
            const float above = from.y - kPlaceBelowGun;
            pairs.emplace_back(along * along + above * above, place, gun);
        }
    }
    std::ranges::sort(pairs);

    std::vector<int> gunOf(places.size(), -1);
    std::vector<bool> taken(guns.size(), false);
    for (const auto &[distance, place, gun] : pairs)
    {
        if (gunOf[place] >= 0 || taken[gun])
            continue;
        gunOf[place] = gun;
        taken[gun] = true;
    }
    return gunOf;
}

bool TimeToTakeCover(int cover, float seconds)
{
    return seconds <= kShotMoment[cover] / kSlowestCover;
}

GunClip CoverClip(int cover, float seconds)
{
    const float moment = kShotMoment[cover];
    GunClip clip;
    clip.fade = std::clamp(0.42f * seconds, 0.07f, 0.17f);
    clip.speed = std::clamp(moment / std::max(seconds, 0.001f), kSlowestCover, kFastestCover);
    clip.start = std::max(moment - seconds * clip.speed, 0.0f);
    return clip;
}

float LoadClipSpeed(float clipSeconds, float seconds)
{
    if (seconds <= 0.0f || clipSeconds <= 0.0f)
        return 1.0f;
    const float times = std::max(std::round(seconds / clipSeconds), 1.0f);
    return std::clamp(times * clipSeconds / seconds, 0.8f, 1.3f);
}

// What a gunner does at his gun: which gun his place on deck belongs to, and how a clip is fitted to the gun's time.
#pragma once

#include "shared/sea_ai/ship_guns.hpp"

#include <span>
#include <vector>

struct GunPlace
{
    ShipGun::Side side;
    glm::vec3 position;
};

// The gun of each place, -1 where none is left: the nearest pairs of a side first, one place to a gun.
[[nodiscard]] std::vector<int> MatchGunPlaces(std::span<const GunPlace> places, const ShipGuns &guns);

struct GunClip
{
    float start = 0.0f; // seconds into the clip
    float speed = 1.0f;
    float fade = 0.0f; // seconds of blending from the pose before
};

// The clips in which the gunner takes cover are numbered from 0; the shot falls at a set moment of each.
constexpr int kCoverClips = 4;
// Whether it is time to begin clip `cover` for a shot `seconds` ahead.
[[nodiscard]] bool TimeToTakeCover(int cover, float seconds);
[[nodiscard]] GunClip CoverClip(int cover, float seconds);

// The rate of a loading clip of `clipSeconds` for a gun with `seconds` of loading left: as many clips as fit the time
// end with it.
[[nodiscard]] float LoadClipSpeed(float clipSeconds, float seconds);

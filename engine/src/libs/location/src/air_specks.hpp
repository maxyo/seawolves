// What drifts in a place's air: a green place's fireflies by night, the dust of a room. A few dozen specks in a box
// before the camera: one that leaves the box on one side comes back on the other, faded out at its sides, so the air is
// never empty and nothing is made or dropped.
#pragma once

#include <storm_glm.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace storm::location
{

struct AirSpeck
{
    glm::vec3 pos{0.0f};
    float alpha = 0.0f;
};

struct AirSpecksKind
{
    float reach;     // metres from the box's middle to its sides
    float height;    // the box's height over its width
    float size;      // metres across a speck's glow; its bright middle is a fifth of it
    float sway;      // metres it wanders about its place
    float pace;      // how fast
    float near_fade; // metres before the camera it fades in over, from a third of them on
    bool blinks;     // lit for about two seconds of every three to six, else steady
};
inline constexpr AirSpecksKind kFireflies{10.0f, 0.35f, 0.18f, 1.6f, 0.45f, 1.5f, true};
inline constexpr AirSpecksKind kRoomDust{3.5f, 0.6f, 0.05f, 0.5f, 0.3f, 1.2f, false};

class AirSpecks
{
  public:
    static constexpr size_t kCount = 96;

    explicit AirSpecks(const AirSpecksKind &kind) : kind_(kind)
    {
    }
    const AirSpecksKind &kind() const
    {
        return kind_;
    }

    // Moves them by `seconds`; `eye` the camera, `ahead` the way it looks (a unit vector), `shown` 0 none .. 1 all.
    void Update(float seconds, const glm::vec3 &eye, const glm::vec3 &ahead, float shown)
    {
        time_ = std::fmod(time_ + std::clamp(seconds, 0.0f, 0.1f), kTimeWrap);
        // The eye itself stays inside the box, past its faded sides.
        const glm::vec3 middle = eye + glm::vec3(ahead.x, 0.0f, ahead.z) * (0.65f * kind_.reach);
        for (size_t i = 0; i < kCount; ++i)
        {
            const glm::vec3 own = Random(i);
            AirSpeck &speck = specks_[i];
            speck.pos = Around(own, Sway(own), middle);
            const float beat = std::fmod(time_ / (3.0f + 3.0f * own.x) + own.y, 1.0f);
            const float light =
                kind_.blinks ? std::max(std::sin(std::min(beat * 2.2f, 1.0f) * kPi), 0.0f) : 0.4f + 0.6f * own.z;
            speck.alpha = shown * light * light * Seen(speck.pos, eye, middle);
        }
    }

    const std::array<AirSpeck, kCount> &all() const
    {
        return specks_;
    }

  private:
    static constexpr float kPi = 3.14159265f;
    static constexpr float kTimeWrap = 36000.0f;

    // Three numbers of 0..1 of a speck's own.
    static glm::vec3 Random(size_t index)
    {
        uint32_t h = static_cast<uint32_t>(index + 1) * 2654435761u;
        glm::vec3 r;
        for (int i = 0; i < 3; ++i)
        {
            h ^= h >> 15;
            h *= 2246822519u;
            h ^= h >> 13;
            r[i] = static_cast<float>(h & 0xffff) / 65535.0f;
        }
        return r;
    }

    // Its wandering about its place, metres.
    glm::vec3 Sway(const glm::vec3 &own) const
    {
        const float t = time_ * kind_.pace;
        return kind_.sway * glm::vec3(std::sin(t * (0.7f + own.x) + 20.0f * own.y),
                                      0.4f * std::sin(t * (0.9f + own.y) + 20.0f * own.z),
                                      std::cos(t * (0.8f + own.z) + 20.0f * own.x));
    }

    // Its place in the box about `middle`: where it is in the world, by whole boxes.
    glm::vec3 Around(const glm::vec3 &own, const glm::vec3 &moved, const glm::vec3 &middle) const
    {
        const glm::vec3 side(2.0f * kind_.reach * glm::vec3(1.0f, kind_.height, 1.0f));
        glm::vec3 p = own * side + moved;
        for (int i = 0; i < 3; ++i)
            p[i] = middle[i] + std::remainder(p[i] - middle[i], side[i]);
        return p;
    }

    // Faded out at the box's sides and right before the camera.
    float Seen(const glm::vec3 &p, const glm::vec3 &eye, const glm::vec3 &middle) const
    {
        const glm::vec3 d = glm::abs(p - middle) / (kind_.reach * glm::vec3(1.0f, kind_.height, 1.0f));
        return (1.0f - glm::smoothstep(0.7f, 1.0f, std::max({d.x, d.y, d.z}))) *
               glm::smoothstep(kind_.near_fade / 3.0f, kind_.near_fade, glm::distance(p, eye));
    }

    AirSpecksKind kind_;
    float time_ = 0.0f;
    std::array<AirSpeck, kCount> specks_{};
};

} // namespace storm::location

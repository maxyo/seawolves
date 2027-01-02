// The fireflies of a green place's night: a few dozen lights in a box before the camera. One that leaves the box on one
// side comes back on the other, faded out at its sides, so the night is never empty and nothing is made or dropped.
#pragma once

#include <storm_glm.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace storm::location
{

struct Firefly
{
    glm::vec3 pos{0.0f};
    float alpha = 0.0f;
};

class Fireflies
{
  public:
    static constexpr size_t kCount = 96;
    static constexpr float kReach = 10.0f;  // metres from the box's middle to its sides
    static constexpr float kHeight = 0.35f; // the box's height over its width
    static constexpr float kGlow = 0.18f;   // metres across a light's glow; its bright middle is a fifth of it

    // Moves them by `seconds`; `eye` the camera, `ahead` the way it looks (a unit vector), `shown` 0 none .. 1 all.
    void Update(float seconds, const glm::vec3 &eye, const glm::vec3 &ahead, float shown)
    {
        time_ = std::fmod(time_ + std::clamp(seconds, 0.0f, 0.1f), kTimeWrap);
        // The eye itself stays inside the box, past its faded sides.
        const glm::vec3 middle = eye + glm::vec3(ahead.x, 0.0f, ahead.z) * (0.65f * kReach);
        for (size_t i = 0; i < kCount; ++i)
        {
            const glm::vec3 own = Random(i);
            Firefly &fly = flies_[i];
            fly.pos = Around(own, Sway(own), middle);
            // Lit for about two seconds of every three to six.
            const float beat = std::fmod(time_ / (3.0f + 3.0f * own.x) + own.y, 1.0f);
            const float light = std::max(std::sin(std::min(beat * 2.2f, 1.0f) * kPi), 0.0f);
            fly.alpha = shown * light * light * Seen(fly.pos, eye, middle);
        }
    }

    const std::array<Firefly, kCount> &all() const
    {
        return flies_;
    }

  private:
    static constexpr float kPi = 3.14159265f;
    static constexpr float kTimeWrap = 36000.0f;

    // Three numbers of 0..1 of a fly's own.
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
        const float t = time_ * 0.45f;
        return 1.6f * glm::vec3(std::sin(t * (0.7f + own.x) + 20.0f * own.y),
                                0.4f * std::sin(t * (0.9f + own.y) + 20.0f * own.z),
                                std::cos(t * (0.8f + own.z) + 20.0f * own.x));
    }

    // Its place in the box about `middle`: where it is in the world, by whole boxes.
    static glm::vec3 Around(const glm::vec3 &own, const glm::vec3 &moved, const glm::vec3 &middle)
    {
        const glm::vec3 side(2.0f * kReach, 2.0f * kReach * kHeight, 2.0f * kReach);
        glm::vec3 p = own * side + moved;
        for (int i = 0; i < 3; ++i)
            p[i] = middle[i] + std::remainder(p[i] - middle[i], side[i]);
        return p;
    }

    // Faded out at the box's sides and right before the camera.
    static float Seen(const glm::vec3 &p, const glm::vec3 &eye, const glm::vec3 &middle)
    {
        const glm::vec3 d = glm::abs(p - middle) / glm::vec3(kReach, kReach * kHeight, kReach);
        return (1.0f - glm::smoothstep(0.7f, 1.0f, std::max({d.x, d.y, d.z}))) *
               glm::smoothstep(0.5f, 1.5f, glm::distance(p, eye));
    }

    float time_ = 0.0f;
    std::array<Firefly, kCount> flies_{};
};

} // namespace storm::location

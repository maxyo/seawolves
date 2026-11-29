// Where the shards of a grapeshot go (Caribbean Legend's engine): over an ellipse `width` x `height` metres across,
// standing 30 m along the aim: shard i of n (1..n) in the i-th of n slices of its width, at a random height inside.
#pragma once

#include <cmath>

namespace storm::location
{

inline constexpr float kShardsDistance = 30.0f; // m along the aim
inline constexpr float kShardsWidth = 8.0f;      // m, when the gun gives none
inline constexpr float kShardsHeight = 4.0f;     // m

struct ShardOffset
{
    float right, up; // m from the aim point
};

// Shard `index` (1..count; 0 is the aim point itself); u, v uniform in [0, 1).
inline ShardOffset shardOffset(int index, int count, float width, float height, float u, float v)
{
    if (index == 0 || count < 2)
        return {0.0f, 0.0f};
    const float slice = width / static_cast<float>(count);
    const float right = (static_cast<float>(index - 1) + u) * slice - width * 0.5f;
    const float halfUp = std::sqrt(std::fmax(0.0f, 1.0f - 4.0f * right * right / (width * width))) * height * 0.5f;
    return {right, (2.0f * v - 1.0f) * halfUp};
}

} // namespace storm::location

#pragma once

#include <algorithm>
#include <bit>
#include <cstdint>

// IEEE half floats, without branches: a loop over them runs on vectors (glm's packHalf takes ~4 ns a value in software
// and _Float16 is a library call on x86 without F16C). They round to the nearest, to the even of two as near; infinity
// and NaN stay so. armv8-a has the conversions as instructions, of one value and of four.
namespace storm
{
inline uint16_t HalfFromFloat(float value)
{
#if defined(__aarch64__)
    return std::bit_cast<uint16_t>(static_cast<__fp16>(value));
#else
    const uint32_t bits = std::bit_cast<uint32_t>(value), sign = bits & 0x80000000u;
    const float size = std::bit_cast<float>(bits ^ sign);
    // The power of two at or under it, the least normal half's at least. 2^13 of them added leave of the sum's bits
    // those a half has, rounded; with the exponent in place of what was added they are the half.
    constexpr float kLeastNormal = 0x1p-14f;
    const float power = std::max(std::bit_cast<float>(bits & 0x7f800000u), kLeastNormal), anchor = power * 0x1p13f;
    const uint32_t kept = std::bit_cast<uint32_t>(size + anchor) - std::bit_cast<uint32_t>(anchor);
    const uint32_t half = ((std::bit_cast<uint32_t>(power) - std::bit_cast<uint32_t>(kLeastNormal)) >> 13) + kept;
    // A mask, not a choice: GCC keeps a branch around float sums that only one side of a choice reads.
    const uint32_t finite = 0u - static_cast<uint32_t>(size < 65520.0f), beyond = size == size ? 0x7c00u : 0x7e00u;
    return static_cast<uint16_t>((half & finite) | (beyond & ~finite) | sign >> 16);
#endif
}

inline float FloatFromHalf(uint16_t half)
{
#if defined(__aarch64__)
    return std::bit_cast<__fp16>(half);
#else
    // The half's bits in the float's places, their exponent short by the difference of the two biases.
    const float size = std::bit_cast<float>((half & 0x7fffu) << 13) * 0x1p112f;
    const uint32_t beyond = size < 65536.0f ? 0u : 0x7f800000u; // infinity or NaN
    return std::bit_cast<float>(std::bit_cast<uint32_t>(size) | beyond | (static_cast<uint32_t>(half) & 0x8000u) << 16);
#endif
}

// Two values as one texel of an RG16F texture (x in the low bits).
inline uint32_t PackHalves(float x, float y)
{
    return static_cast<uint32_t>(HalfFromFloat(x)) | static_cast<uint32_t>(HalfFromFloat(y)) << 16;
}
} // namespace storm

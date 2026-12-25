// A bone's animation between two frames (src/libs/animation/src/bone.cpp): its packed rotation keys and the root's
// position, at interior frames and at the last one, which holds.
#include "core.h"
#include "bone.h"

#include <catch2/catch.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

TestCore core;

namespace
{
bool Same(const glm::quat &a, const glm::quat &b)
{
    return std::memcmp(&a, &b, sizeof(a)) == 0;
}

glm::quat Blend(Bone &bone, int32_t frame, float k)
{
    glm::quat q(4, 1, 2, 3);
    bone.BlendFrame(frame, k, q);
    return q;
}

// Keys A, A, B: the first pair is equal (its decoding is shared), the second is not.
struct Track
{
    Bone bone;
    glm::quat a = glm::normalize(glm::quat(0.9f, 0.1f, 0.3f, -0.2f));
    glm::quat b = glm::normalize(glm::quat(0.2f, -0.7f, 0.4f, 0.5f));
    Track()
    {
        glm::vec3 start(0.0f);
        bone.SetNumFrames(3, start);
        const glm::quat keys[3] = {a, a, b};
        bone.SetAngles(keys, 3);
    }
};
} // namespace

TEST_CASE("equal keys give one rotation at every blend")
{
    Track track;
    const glm::quat start = Blend(track.bone, 0, 0.0f);
    for (const float k : {0.375f, 1.0f, 1.25f})
        CHECK(Same(Blend(track.bone, 0, k), start));
}

TEST_CASE("different keys blend from one to the other")
{
    Track track;
    const glm::quat from = Blend(track.bone, 1, 0.0f), to = Blend(track.bone, 1, 1.0f);
    CHECK(Same(from, Blend(track.bone, 0, 0.0f)));
    CHECK_FALSE(Same(from, to));
    CHECK(glm::abs(glm::dot(to, track.b)) > 0.9999f);
    const glm::quat middle = Blend(track.bone, 1, 0.5f);
    CHECK_FALSE(Same(middle, from));
    CHECK_FALSE(Same(middle, to));
    // The blend is clamped to the pair.
    CHECK(Same(Blend(track.bone, 1, 1.25f), to));
    CHECK(Same(Blend(track.bone, 1, -0.25f), from));
}

TEST_CASE("a key holds the arcsine of each part, cut to a whole step")
{
    // Floats all over 0..1 with either sign, and those next to the steps' own values.
    std::vector<float> parts = {0.0f, -0.0f, 1.0f, -1.0f, 0.5f, 1.5f, -1.5f};
    for (uint32_t bits = 0; bits < std::bit_cast<uint32_t>(1.0f); bits += 97 * 16)
        parts.push_back(std::bit_cast<float>(bits ^ (bits & 16 ? 0x80000000u : 0u)));
    for (int step = 0; step <= 32767; ++step)
    {
        const auto at = static_cast<float>(sin(step / 32767.0 * (PI * 0.5)));
        parts.insert(parts.end(), {at, std::nextafter(at, 0.0f), -std::nextafter(at, 1.0f)});
    }
    parts.resize(parts.size() / 4 * 4);
    std::vector<glm::quat> keys(parts.size() / 4);
    std::memcpy(keys.data(), parts.data(), parts.size() * sizeof(float));
    Bone bone;
    bone.SetNumFrames(static_cast<int32_t>(keys.size()), glm::vec3(0.0f));
    bone.SetAngles(keys.data(), static_cast<int32_t>(keys.size()));
    const auto *const packed = &bone.ang[0].x;
    size_t wrong = 0;
    for (size_t i = 0; i < parts.size(); ++i)
    {
        const float v = std::clamp(parts[i], -1.0f, 1.0f);
        wrong += packed[i] != static_cast<short>(static_cast<float>(asin(v) / (PI * 0.5)) * 32767.0f);
    }
    CHECK(wrong == 0);
}

TEST_CASE("the last frame holds")
{
    Track track;
    const glm::quat last = Blend(track.bone, 1, 1.0f);
    CHECK(Same(Blend(track.bone, 2, 0.5f), last));
    CHECK(Same(Blend(track.bone, 5, 0.0f), last));
}

TEST_CASE("the root's position holds at the last frame, without a read past the track")
{
    Bone bone;
    glm::vec3 start(0.0f);
    bone.SetNumFrames(3, start, true);
    const glm::vec3 positions[3] = {glm::vec3(0.0f), glm::vec3(2.0f, 4.0f, 6.0f), glm::vec3(10.0f)};
    bone.SetPositions(positions, 3);
    CHECK(bone.BlendPosition(0, 0.5f) == glm::vec3(1.0f, 2.0f, 3.0f));
    CHECK(bone.BlendPosition(1, 0.0f) == positions[1]);
    CHECK(bone.BlendPosition(2, 0.0f) == positions[2]);
    CHECK(bone.BlendPosition(2, 0.75f) == positions[2]);
    bone.SetNumFrames(1, start, true);
    bone.SetPositions(positions, 1);
    CHECK(bone.BlendPosition(0, 0.5f) == positions[0]);
}

TEST_CASE("every packed angle decodes to its sine, within one step of a float")
{
    // Unit quaternions (cos a, sin a, 0, 0): the packed angle of each component runs over the whole range.
    constexpr int32_t kKeys = 20001;
    std::vector<glm::quat> keys(kKeys);
    for (int32_t i = 0; i < kKeys; ++i)
    {
        const float a = 6.2831853f * static_cast<float>(i) / static_cast<float>(kKeys - 1);
        keys[i] = glm::quat(std::cos(a), std::sin(a), 0.0f, 0.0f);
    }
    Bone bone;
    glm::vec3 start(0.0f);
    bone.SetNumFrames(kKeys, start);
    bone.SetAngles(keys.data(), kKeys);
    int32_t wrong = 0;
    for (int32_t i = 0; i + 1 < kKeys; ++i)
    {
        const glm::quat q = Blend(bone, i, 0.0f);
        for (const auto [key, got] : {std::pair{keys[i].x, q.x}, std::pair{keys[i].w, q.w}})
        {
            // the packing's own rounding: to the nearest or the lower of the two packed angles around the key's
            const auto packed = static_cast<int32_t>(std::asin(glm::clamp(key, -1.0f, 1.0f)) / 1.57079633f * 32767.0f);
            bool found = false;
            for (int32_t p = packed - 1; p <= packed + 1; ++p)
            {
                const float sine = sinf((static_cast<short>(p) * (1.0f / 32767.0f)) * PI * 0.5f);
                found |= got == sine || got == std::nextafter(sine, 2.0f) || got == std::nextafter(sine, -2.0f);
            }
            wrong += !found;
        }
    }
    CHECK(wrong == 0);
}

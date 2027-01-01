// The arithmetic of the hulls' wakes in the Sea2 pixel shader (shaders/include/sea_wakes_math.sh, the file
// sea_wakes.sh includes): the wakes' reach, the lace's two readings of the foam texture, its cover and its light; the
// FFT ship wake's ridges as its target carries them.
#include "../../tests/check.hpp"
#include "shader_scalars.hpp"

#include <cmath>
#include <cstdio>

namespace shader
{
#include "../../shaders/include/sea_wakes_math.sh"
} // namespace shader

namespace
{
// A straight ridge of height 1 as the FFT ship wake's pass writes it (fs_ship_wake.sc) and the sea reads it: at texels
// of `texel` metres, filtered between them. `along` and `across` the crest at `angle`, `offset` metres off a texel.
struct Ridge
{
    float half_width, texel, angle, offset;

    float Texel(float column, float row) const
    {
        const float away = texel * (row * std::cos(angle) - column * std::sin(angle)) - offset;
        return shader::shipWakeCarriedHeight(half_width, texel) *
               shader::shipWakeRidge(away, shader::shipWakeCarried(half_width, texel));
    }
    float At(float along, float across) const
    {
        const float away = across + offset;
        const float x = (along * std::cos(angle) - away * std::sin(angle)) / texel;
        const float y = (along * std::sin(angle) + away * std::cos(angle)) / texel;
        const float column = std::floor(x), row = std::floor(y);
        return std::lerp(std::lerp(Texel(column, row), Texel(column + 1.0f, row), x - column),
                         std::lerp(Texel(column, row + 1.0f), Texel(column + 1.0f, row + 1.0f), x - column), y - row);
    }
};

// Whatever width a game gives a ridge, the sea has one even crest along it, not a row of spikes, and as much water
// raised as the game's ridge has.
void CheckRidges()
{
    for (const float texel : {0.5f, 1.0f, 2.0f})
        for (const float half_width : {0.025f, 0.06f, 0.5f, 0.96f, 1.67f, 4.0f})
            for (int a = 0; a <= 9; ++a)
                for (int o = 0; o < 4; ++o)
                {
                    const Ridge ridge{half_width, texel, static_cast<float>(a) * 0.1745329f,
                                      static_cast<float>(o) * 0.25f * texel};
                    float lowest = 1.0f, highest = 0.0f, raised = 0.0f;
                    constexpr int kAlong = 64, kAcross = 64;
                    const float reach = half_width + 4.0f * texel;
                    for (int i = 0; i < kAlong; ++i)
                    {
                        const float along = static_cast<float>(i) * 0.37f * texel;
                        const float crest = ridge.At(along, 0.0f);
                        lowest = std::min(lowest, crest), highest = std::max(highest, crest);
                        for (int k = 0; k < kAcross; ++k)
                            raised += ridge.At(along, reach * (2.0f * (static_cast<float>(k) + 0.5f) / kAcross - 1.0f));
                    }
                    raised *= 2.0f * reach / (kAlong * kAcross);
                    CHECK(lowest >= 0.65f * highest);
                    CHECK(highest <= 1.0f);
                    const float own = 32.0f / 35.0f * half_width; // (1 - q^2)^3 over its width
                    CHECK(std::fabs(raised - own) <= 0.05f * own);
                }
    // A ridge the target carries is the game's own.
    CHECK(shader::shipWakeCarried(1.67f, 0.5f) == 1.67f && shader::shipWakeCarriedHeight(1.67f, 0.5f) == 1.0f);
}
} // namespace

int main()
{
    CheckRidges();

    // The wakes' reach: everything around the camera, nothing at the target's border or beyond it in any
    // direction, by the distance from the centre alone.
    CHECK(shader::seaWakeReach(0.5f, 0.5f) == 1.0f && shader::seaWakeReach(0.5f, 0.9f) == 1.0f);
    CHECK(shader::seaWakeReach(0.0f, 0.5f) == 0.0f && shader::seaWakeReach(0.5f, 1.0f) == 0.0f);
    CHECK(shader::seaWakeReach(0.1f, 0.1f) == 0.0f && shader::seaWakeReach(0.87f, 0.87f) == 0.0f);
    CHECK(shader::seaWakeReach(0.5f, 0.97f) > 0.0f && shader::seaWakeReach(0.5f, 0.97f) < 1.0f);
    CHECK(std::fabs(shader::seaWakeReach(0.5f, 0.97f) - shader::seaWakeReach(0.97f, 0.5f)) < 1e-5f);
    CHECK(std::fabs(shader::seaWakeReach(0.5f, 0.97f) -
                    shader::seaWakeReach(0.5f + 0.47f * 0.7071068f, 0.5f + 0.47f * 0.7071068f)) < 1e-4f);

    // The foam's light: without the sun never more than the sky that lights it, in any channel; with the sun,
    // brighter; never over the albedo.
    for (const float sky : {0.05f, 0.35f, 0.9f})
        for (const float channel : {0.6f, 1.0f, 1.3f})
        {
            const float lit = shader::seaFoamLight(sky * channel, sky, 0.0f);
            CHECK(lit <= std::max(sky, sky * channel) && lit > 0.0f);
            CHECK(shader::seaFoamLight(sky * channel, sky, 0.6f) > lit || lit >= kSeaFoamAlbedo - 1e-6f);
            CHECK(shader::seaFoamLight(sky * channel, sky, 2.0f) <= kSeaFoamAlbedo + 1e-6f);
        }

    // The finer reading of the foam texture is the same pattern when the first reading's coordinate moves by whole
    // repeats (the sea's vertex origin passing a repeat of the texture).
    for (const float u : {0.0f, 0.13f, 0.5f, 0.999f})
        for (const float repeats : {1.0f, -1.0f, 37.0f})
        {
            const float a = shader::seaFoamFine(u, 0.37f), b = shader::seaFoamFine(u + repeats, 0.37f);
            CHECK(std::fabs((b - a) - std::round(b - a)) < 1e-4f);
        }

    // The wake's foam: none without foam, more with more foam and on the texture's brighter streaks, never opaque.
    for (int s = 0; s <= 10; ++s)
    {
        const float streak = static_cast<float>(s) / 10.0f;
        CHECK(shader::seaWakeLace(streak, 0.0f) == 0.0f);
        for (int f = 1; f <= 10; ++f)
        {
            const float foam = static_cast<float>(f) / 10.0f;
            CHECK(shader::seaWakeLace(streak, foam) >= shader::seaWakeLace(streak, foam - 0.1f));
            CHECK(shader::seaWakeLace(streak, foam) <= 0.8f);
            if (s > 0)
                CHECK(shader::seaWakeLace(streak, foam) >= shader::seaWakeLace(streak - 0.1f, foam));
        }
    }
    CHECK(shader::seaWakeLace(1.0f, 1.0f) == 0.8f && shader::seaWakeAerated(0.0f) == 0.0f);

    std::printf("sea wakes math checks: %s\n", failures ? "FAILED" : "PASS");
    return failures ? 1 : 0;
}

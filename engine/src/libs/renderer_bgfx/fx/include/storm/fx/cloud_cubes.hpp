// Cloud layers for a game that ships no cloud textures, made at load in the textured layers' form (renderer_bgfx/fx
// README, "Clouds"): opacity and the response to light from the six axes, drawn by the same path.
#pragma once

#include <storm_glm.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace storm::fx
{

// One layer's two cubes, faces in bgfx's order (+x, -x, +y, -y, +z, -z), rows from the top, RGBA8. A: the response to
// light from +x, +y, +z times the opacity, the opacity in alpha; B: the same from -x, -y, -z, alpha unused (the
// ambient response is the mean of the six). Responses are shown times `radiance_scale`; their channels hold them
// sRGB-encoded (EncodeResponse) and the sky samples them as sRGB textures, the alphas linear.
struct CloudCube
{
    int size = 0;
    std::vector<uint8_t> a, b;
    float radiance_scale = 1.0f;
};

// A response (0..1) in a cube's colour channel and back: the dim responses inside the clouds keep their steps small.
uint8_t EncodeResponse(float response);
float DecodeResponse(uint8_t channel);

inline constexpr int kCoverSteps = 16;

// The cut a generated layer is shown by: `threshold[i]` keeps the share i / kCoverSteps of the sky above the horizon
// (by solid angle) at or above it; the opacity rises from 0 to 1 over `edge` of the alpha about the threshold.
struct CoverCut
{
    std::array<float, kCoverSteps + 1> threshold{};
    float edge = 1.0f;
    // The opacity at alpha `a` is clamp((a - from) * scale, 0, 1).
    struct Remap
    {
        float from = 0.0f, scale = 1.0f;
    };
    // For the cover 0..1.
    Remap ForCover(float cover) const;
};

struct GeneratedClouds
{
    CloudCube base, upper, rain;
    CoverCut base_cut, upper_cut;
};

// Face sizes: 512 texels over 90 degrees make a texel of the cumulus 0.18 degrees, about 5.6 pixels of a 2400-pixel
// width over a 75-degree view (the sky adds detail at the cut between them); the thinner upper layer and the rain deck
// are softer.
inline constexpr int kBaseCloudSize = 512, kUpperCloudSize = 256, kRainCloudSize = 128;
// The sizes the cumulus' shape may be worked out at (Settings::cloud_alpha_size): half the face, cheaper to make anew,
// or the whole face, twice the detail along each axis.
inline constexpr std::array<int, 2> kCumulusAlphaSizes = {kBaseCloudSize / 2, kBaseCloudSize};
// The layers' base (metres); the height of the highest cumulus top over it; the rain deck's depth; the upper layer's
// height (altocumulus of the middle troposphere).
inline constexpr float kCloudBase = 1500.0f, kCloudDepth = 2200.0f, kRainDepth = 2000.0f, kUpperBase = 5500.0f;
// The upper layer covers this share of the weather's cover: a sheet over and between the cumulus, not a second deck.
inline constexpr float kUpperCoverShare = 0.5f;

// The layers' heights the sky moves them by (fs_fx_sky.sc fxDrift): a layer's drift turns into a direction there.
inline constexpr std::array<float, 3> kDriftHeight = {kUpperBase, 2000.0f, kCloudBase}; // upper, base, rain

// A generated layer drawn up to `share` of its `height` from where it was made is asked for anew every this many metres
// of its drift (0: never).
inline float CloudRemakePeriod(float share, float height)
{
    return 2.0f * share * height;
}
// A layer asked for at `shift` metres from where it began, drifting `drift` metres a second, is made one period ahead
// along its drift: it fades in over the next period and out over the one after, so it is drawn on either side of where
// it was made, and weighs most where it is nearest.
inline glm::vec2 CloudMadeAhead(glm::vec2 shift, glm::vec2 drift, float period)
{
    const float speed = glm::length(drift);
    return period <= 0.0f || speed <= 0.0f ? shift : shift + drift * (period / speed);
}
// Asked for anew once it has drifted a period from where it was last asked for (`asked`).
inline bool CloudRemakeDue(glm::vec2 shift, glm::vec2 asked, float period)
{
    return period > 0.0f && glm::length(shift - asked) >= period;
}
// The share a layer's new cubes are drawn with, `shift` metres from where they were taken in (`taken`): it grows with
// the drift over a whole period, so the old cubes turn into the new ones as slowly as the clouds move, never by a step
// in time. A new making is taken in only once this is 1 (the cubes before the old ones are no longer drawn).
inline float CloudFadeIn(glm::vec2 shift, glm::vec2 taken, float period)
{
    return period <= 0.0f ? 1.0f : std::min(glm::length(shift - taken) / period, 1.0f);
}

// The generated layers GenerateClouds makes: upper, base, rain (the order of kDriftHeight).
using CloudLayerSet = std::array<bool, 3>;

// The `layers` asked for (the rest of the result is empty), the upper and base ones' pattern drawn by `seed` (one sky a
// seed; the rain deck is the same for every seed), each moved `shift` metres over its plane (upper, base, rain), the
// cumulus' shape worked out on a cube of `alpha_size` texels a face (kCumulusAlphaSizes), on `threads` threads besides
// the caller's.
GeneratedClouds GenerateClouds(CloudLayerSet layers, uint32_t seed, const std::array<glm::vec2, 3> &shift,
                               int alpha_size, unsigned threads);

} // namespace storm::fx

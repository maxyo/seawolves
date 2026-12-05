// Cloud layers for a game that ships no cloud textures, made at load in the textured layers' form (renderer_bgfx/fx
// README, "Clouds"): opacity and the response to light from the six axes, drawn by the same path.
#pragma once

#include <storm_glm.h>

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
// The layers' base (metres); the height of the highest cumulus top over it; the rain deck's depth; the upper layer's
// height (altocumulus of the middle troposphere).
inline constexpr float kCloudBase = 1500.0f, kCloudDepth = 2200.0f, kRainDepth = 2000.0f, kUpperBase = 5500.0f;
// The upper layer covers this share of the weather's cover: a sheet over and between the cumulus, not a second deck.
inline constexpr float kUpperCoverShare = 0.5f;

// The layers' heights the sky moves them by (fs_fx_sky.sc fxDrift): a layer's drift turns into a direction there.
inline constexpr std::array<float, 3> kDriftHeight = {kUpperBase, 2000.0f, kCloudBase}; // upper, base, rain

// The rain layer, and when `base` the base and upper layers of a game without its own, their pattern drawn by `seed`
// (one sky a seed; the rain deck is the same for every seed), each moved `shift` metres over its plane (upper, base,
// rain), on `threads` threads besides the caller's.
GeneratedClouds GenerateClouds(bool base, uint32_t seed, const std::array<glm::vec2, 3> &shift, unsigned threads);

} // namespace storm::fx

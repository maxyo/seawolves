#pragma once
// The layout of a GPU-skinned source vertex (GEOS::AVERTEX0, the model's gpu_skinning.hpp copies it into a static
// vertex buffer), shared by the model and the renderer's effects (the characters' skin colour, effects/lighting.cpp).
#include <cmath>
#include <cstdint>

namespace storm::render
{

inline constexpr uint32_t kSkinnedSourceStride = 56;
inline constexpr uint32_t kSkinnedWeightOffset = 12; // float x 3: bones 0..2's blend weights, bone 3 has the rest
inline constexpr uint32_t kSkinnedSkinOffset = 24;   // float: the skin and torso shares (SkinShares), by the model
inline constexpr uint32_t kSkinnedBonesOffset = 28;  // uint8 x 4: bones 0..3
inline constexpr uint32_t kSkinnedNormalOffset = 32; // float x 3
inline constexpr uint32_t kSkinnedUvOffset = 48;     // float x 2

// How much of a vertex the bones whose skin shows move and how much the torso and arm bones move it, 0..255 each, in
// the one float the vertex has for them (a_weight.w in the shader, ff_vertex.sh): skin + 256 * torso, exact in a
// float.
inline float SkinShares(uint8_t skin, uint8_t torso)
{
    return float(skin) + 256.0f * float(torso);
}

inline uint8_t SkinShareOf(float shares)
{
    return uint8_t(shares - 256.0f * std::floor(shares / 256.0f));
}

} // namespace storm::render

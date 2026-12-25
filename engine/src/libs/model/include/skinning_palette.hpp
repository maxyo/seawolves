#pragma once
// Vertex and palette layout of GPU skinning (gpu_skinning.hpp), shared with the renderer test.
//
// Palette: 3 RGBA32F texels per bone, one row per bone; texel k = (m[k], m[4+k], m[8+k], m[12+k])
// of the bone matrix in memory order, texel 0 negated (the CPU kernel, skinning.hpp, negates
// elements 0, 4, 8 and 12 of the blended matrix; the blend is linear, so each bone is negated).
#include "storm_render_types.h"
#include "storm/render/skinned_vertex.hpp"

#include <cstdint>
#include <cstring>

namespace storm::model
{

inline constexpr uint32_t kSkinnedSourceFvf =
    D3DFVF_XYZB5 | D3DFVF_LASTBETA_UBYTE4 | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1;
using render::kSkinnedBonesOffset;
using render::kSkinnedSkinOffset;
using render::kSkinnedSourceStride; // sizeof(GEOS::AVERTEX0); the layout: storm/render/skinned_vertex.hpp
using render::kSkinnedWeightOffset;
inline constexpr uint32_t kPaletteTexelsPerBone = 3;

// Writes one bone (16 floats) into a palette row (3 RGBA32F texels).
inline void writePaletteRow(const float *bone, float *row)
{
    // Read whole before it is written: the compiler need not reload the bone after every store.
    float m[16], texels[12];
    std::memcpy(m, bone, sizeof(m));
    for (int c = 0; c < 4; ++c)
    {
        texels[c] = -m[c * 4];
        texels[4 + c] = m[c * 4 + 1];
        texels[8 + c] = m[c * 4 + 2];
    }
    std::memcpy(row, texels, sizeof(texels));
}

} // namespace storm::model

#pragma once
// GPU skinning of GEOS::AVERTEX0 sources (up to four bones: three blend weights, four bone indices).
//
// Each source becomes a static vertex buffer in the AVERTEX0 layout
// (D3DFVF_XYZB5 | D3DFVF_LASTBETA_UBYTE4 | normal | diffuse | uv: the fourth float is the vertex's skin and torso
// shares, storm/render/skinned_vertex.hpp), uploaded once per source
// lifetime; the pose is a float bone palette bound to D3DVERTEXTEXTURESAMPLER0. The renderer's
// skinned fixed-function vertex shader (renderer_bgfx/shaders/include/ff_vertex.sh, FF_SKIN)
// blends the bones exactly like the CPU kernel in src/libs/model/src/skinning.hpp, which stays for
// the caustic pass only (its vs_1_1 port has no skinned variant).
// Vertex and palette layout: skinning_palette.hpp.
#include "renderer.h"
#include "skinning_palette.hpp"
#include "vertex_source_lifetime.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <unordered_map>
#include <vector>

namespace storm::model
{

// The renderer's texture with an animated model's bone palette. The pose is written once: a model drawn again in the
// same pose (the sea's mirror of the scene, a distant character posed every second frame) keeps the rows it has.
class PosePalette
{
    int32_t texture_ = -1; // renderer texture id
    uint32_t bones_ = 0;
    uint32_t pose_ = 0;
    bool written_ = false;

  public:
    // Renderer: VRenderer's textures. `pose`: the count of the animation's matrix builds (Animation::BuiltMatrices),
    // another for every pose.
    template <class Renderer> void bind(Renderer &rs, const glm::mat4 *bones, uint32_t count, uint32_t pose)
    {
        if (!count)
            throw std::invalid_argument("Skinned draw without bones");
        if (texture_ < 0 || bones_ != count)
        {
            release(rs);
            texture_ = rs.TextureCreate(kPaletteTexelsPerBone, count, 1, D3DUSAGE_DYNAMIC, D3DFMT_A32B32G32R32F,
                                        D3DPOOL_DEFAULT);
            if (texture_ < 0)
                throw std::runtime_error("Bone palette allocation failed");
            bones_ = count;
        }
        if (!written_ || pose_ != pose)
        {
            D3DLOCKED_RECT locked{};
            if (!rs.TextureLock(texture_, 0, locked, D3DLOCK_DISCARD))
                throw std::runtime_error("Bone palette upload failed");
            for (uint32_t i = 0; i < count; ++i)
                writePaletteRow(
                    reinterpret_cast<const float *>(&bones[i]),
                    reinterpret_cast<float *>(static_cast<uint8_t *>(locked.pBits) + size_t(i) * locked.Pitch));
            rs.TextureUnlock(texture_, 0);
            pose_ = pose;
            written_ = true;
        }
        rs.TextureSet(D3DVERTEXTEXTURESAMPLER0, texture_);
    }

    template <class Renderer> void release(Renderer &rs)
    {
        if (texture_ >= 0)
            rs.TextureRelease(texture_);
        *this = {};
    }
};

class GpuSkinning
{
    struct Source final : render::VertexSourceLifetime::Dependent
    {
        VRenderer *rs = nullptr;
        int32_t vb = -1;
        void invalidateSource() noexcept override
        {
            if (vb >= 0)
                rs->ReleaseVertexBuffer(vb);
            vb = -1;
        }
        ~Source() override
        {
            invalidateSource();
        }
    };

    VRenderer *rs_ = nullptr;
    PosePalette palette_;
    std::unordered_map<const void *, std::shared_ptr<Source>> sources_;

  public:
    // AVERTEX0 copies in the layout above: the skin weight and the torso weight of each vertex, 0..255, from its four
    // bones and their blend weights (as the shader blends the bones). Missing/invalid bone classifications suppress
    // character relief through full skin weight; an unsupported skeleton must never make bare skin fail open.
    static void writeSkinWeights(uint8_t *vertices, uint32_t count, const std::vector<uint8_t> &skin)
    {
        for (uint32_t i = 0; i < count; ++i)
        {
            uint8_t *vertex = vertices + size_t(i) * kSkinnedSourceStride;
            float weight[4];
            std::memcpy(weight, vertex + kSkinnedWeightOffset, 3 * sizeof(float));
            weight[3] = 1.0f - weight[0] - weight[1] - weight[2];
            const uint8_t *bones = vertex + kSkinnedBonesOffset;
            const auto flag = [&skin](uint8_t bone, uint8_t kind) {
                if (bone >= skin.size())
                    return kind == 1 ? 1.0f : 0.0f; // unknown anatomy: conservative skin, never unmasked clothing
                return skin[bone] == kind ? 1.0f : 0.0f;
            };
            float value = 0.0f, torso = 0.0f;
            for (int b = 0; b < 4; ++b)
            {
                const float w = std::clamp(weight[b], 0.0f, 1.0f);
                value += flag(bones[b], 1) * w;
                torso += flag(bones[b], 2) * w;
            }
            const float shares = render::SkinShares(static_cast<uint8_t>(std::min(value, 1.0f) * 255.0f + 0.5f),
                                                    static_cast<uint8_t>(std::min(torso, 1.0f) * 255.0f + 0.5f));
            std::memcpy(vertex + kSkinnedSkinOffset, &shares, sizeof(shares));
        }
    }

    explicit GpuSkinning(VRenderer *rs = nullptr) : rs_(rs)
    {
    }
    GpuSkinning(const GpuSkinning &) = delete;
    GpuSkinning &operator=(const GpuSkinning &) = delete;
    ~GpuSkinning()
    {
        clear();
    }

    void setRenderer(VRenderer *rs)
    {
        rs_ = rs;
    }

    // Releases the vertex buffers and the palette (device lost, new animation, destruction).
    void clear()
    {
        sources_.clear();
        if (rs_)
            palette_.release(*rs_);
    }

    // The static vertex buffer of a source, created and filled on first use. `skin`: per bone 1 where its skin shows
    // (Animation::GetSkinBones, empty: none); each vertex's blend of it and its torso weight go into its skin shares
    // (kSkinnedSkinOffset), which the CPU kernel never reads: the characters' relief fades out by them (ff_fragment.sh;
    // on the torso where the colour is the character's skin).
    int32_t vertexBuffer(const void *source, const std::shared_ptr<render::VertexSourceLifetime> &lifetime,
                         uint32_t count, const std::vector<uint8_t> &skin)
    {
        if (!source || !lifetime || !lifetime->valid() || !count)
            throw std::invalid_argument("Invalid skinning source");
        if (const auto it = sources_.find(source); it != sources_.end() && it->second->vb >= 0)
            return it->second->vb;
        std::erase_if(sources_, [](const auto &item) { return item.second->vb < 0; }); // released with their source
        auto &slot = sources_[source];
        slot = std::make_shared<Source>();
        slot->rs = rs_;
        lifetime->observe(slot);
        const size_t bytes = size_t(count) * kSkinnedSourceStride;
        slot->vb = rs_->CreateVertexBuffer(kSkinnedSourceFvf, bytes, D3DUSAGE_WRITEONLY);
        auto *data = slot->vb >= 0 ? rs_->LockVertexBuffer(slot->vb) : nullptr;
        if (!data)
            throw std::runtime_error("Skinned source vertex buffer allocation failed");
        std::memcpy(data, source, bytes);
        writeSkinWeights(static_cast<uint8_t *>(data), count, skin);
        rs_->UnLockVertexBuffer(slot->vb);
        return slot->vb;
    }

    // Binds the palette of `pose` for the skinned draws that follow (PosePalette::bind).
    void bind(const glm::mat4 *bones, uint32_t count, uint32_t pose)
    {
        palette_.bind(*rs_, bones, count, pose);
    }

    void unbind()
    {
        rs_->TextureSet(D3DVERTEXTEXTURESAMPLER0, -1);
    }
};

} // namespace storm::model

// The skin and torso weights the model writes into the GPU copy of a skinned vertex (model gpu_skinning.hpp
// writeSkinWeights): bones of unknown anatomy count as skin, so the relief never reaches unverified bare skin. And its
// bone palette (PosePalette): written once for a pose, again for the next one, for another skeleton and after a
// release.
#include "gpu_skinning.hpp"
#include "storm/render/skinned_vertex.hpp"

#include <cstdio>
#include <cstring>
#include <vector>

using namespace storm::render;

namespace
{
bool expect(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    return ok;
}

struct Textures
{
    std::vector<float> texels;
    int created = 0, released = 0, locked = 0;
    int32_t bound = -1;
    int32_t TextureCreate(uint32_t width, uint32_t height, uint32_t, uint32_t, D3DFORMAT, D3DPOOL)
    {
        texels.assign(size_t(width) * height * 4, 0.0f);
        return created++;
    }
    bool TextureRelease(int32_t)
    {
        return ++released != 0;
    }
    bool TextureLock(int32_t, uint32_t, D3DLOCKED_RECT &rect, uint32_t)
    {
        ++locked;
        rect.Pitch = storm::model::kPaletteTexelsPerBone * 4 * sizeof(float);
        rect.pBits = texels.data();
        return true;
    }
    bool TextureUnlock(int32_t, uint32_t)
    {
        return true;
    }
    bool TextureSet(uint32_t, int32_t id)
    {
        bound = id;
        return true;
    }
};

bool pose_palette()
{
    Textures rs;
    storm::model::PosePalette palette;
    std::vector<glm::mat4> bones(3, glm::mat4(1.0f));
    palette.bind(rs, bones.data(), 2, 7);
    bool ok = expect(rs.locked == 1 && rs.bound == 0 && rs.texels[0] == -1.0f && rs.texels[5] == 1.0f &&
                         rs.texels[12] == -1.0f,
                     "a palette's first pose is written");
    rs.bound = -1;
    palette.bind(rs, bones.data(), 2, 7);
    ok &= expect(rs.locked == 1 && rs.bound == 0, "the same pose is bound, not written again");
    bones[1][3][0] = 5.0f;
    palette.bind(rs, bones.data(), 2, 8);
    ok &= expect(rs.locked == 2 && rs.texels[12 + 3] == -5.0f, "the next pose is written");
    palette.bind(rs, bones.data(), 3, 8);
    ok &= expect(rs.created == 2 && rs.released == 1 && rs.locked == 3 && rs.texels[24] == -1.0f,
                 "another skeleton of the same count of poses takes a texture of its own");
    palette.release(rs);
    palette.bind(rs, bones.data(), 3, 8);
    ok &= expect(rs.created == 3 && rs.released == 2 && rs.locked == 4, "a released palette is written again");
    return ok;
}
} // namespace

int main()
{
    uint8_t v[kSkinnedSourceStride]{};
    const auto weigh = [&v](float w0, float w1, float w2) {
        const float weight[3] = {w0, w1, w2};
        std::memcpy(v + kSkinnedWeightOffset, weight, sizeof(weight));
    };
    weigh(0.5f, 0.5f, 0.0f);
    v[kSkinnedBonesOffset] = 0;
    v[kSkinnedBonesOffset + 1] = 1;
    const auto shares = [&] {
        float value;
        std::memcpy(&value, v + kSkinnedSkinOffset, sizeof(value));
        return value;
    };
    const auto skin = [&] { return SkinShareOf(shares()); };
    const auto torso = [&] { return uint8_t(shares() / 256.0f); };
    storm::model::GpuSkinning::writeSkinWeights(v, 1, {});
    bool ok = expect(skin() == 255 && torso() == 0, "a skeleton without classes: all skin");
    storm::model::GpuSkinning::writeSkinWeights(v, 1, {1, 2, 0});
    ok &= expect(skin() == 128 && torso() == 128, "half a head bone, half a torso bone");
    v[kSkinnedBonesOffset] = v[kSkinnedBonesOffset + 1] = 2;
    storm::model::GpuSkinning::writeSkinWeights(v, 1, {1, 2, 0});
    ok &= expect(skin() == 0 && torso() == 0, "clothing bones: neither");
    v[kSkinnedBonesOffset] = v[kSkinnedBonesOffset + 1] = 255;
    storm::model::GpuSkinning::writeSkinWeights(v, 1, {1, 2, 0});
    ok &= expect(skin() == 255, "a bone past the classes: skin");
    weigh(0.25f, 0.25f, 0.25f);
    for (uint8_t b = 0; b < 4; ++b)
        v[kSkinnedBonesOffset + b] = b;
    storm::model::GpuSkinning::writeSkinWeights(v, 1, {1, 2, 0, 1});
    ok &= expect(skin() == 128 && torso() == 64, "four bones: the third and the fourth count");
    ok &= pose_palette();
    return ok ? 0 : 1;
}

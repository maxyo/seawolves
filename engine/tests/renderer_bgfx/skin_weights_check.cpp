// The skin and torso weights the model writes into the GPU copy of a skinned vertex (model gpu_skinning.hpp
// writeSkinWeights): bones of unknown anatomy count as skin, so the relief never reaches unverified bare skin.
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
    return ok ? 0 : 1;
}

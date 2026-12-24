#include "effects/painted_ground.hpp"

#include "effects/layer_arrays.hpp"
#include "storm/render/log.hpp"

#include <algorithm>

namespace storm::effects
{

std::optional<PaintedMaps> MapsOf(const render::EffectsPaintedGround &ground)
{
    PaintedMaps maps;
    for (size_t i = 0; i < maps.arrays.size(); ++i)
    {
        const render::EffectsLayerSet::Array &array = ground.maps->array(
            i == 0 ? render::EffectsLayerKind::PaintedColour : render::EffectsLayerKind::PaintedNormal);
        if (bgfx::isValid(array.handle) && std::ranges::find(array.present, false) != array.present.end())
        {
            static bool reported = false;
            if (render::Once(reported))
                render::Log().error("materials: a painted ground lacks a map (named above): drawn with its model's "
                                    "own material");
            return std::nullopt;
        }
        maps.arrays[i] = array.handle;
    }
    std::ranges::copy(ground.scale, maps.uniform.begin());
    maps.uniform[16] = float(ground.first_world);
    maps.uniform[17] = float(ground.first_triplanar);
    maps.uniform[18] = float(ground.first_road);
    // At the full strength a height moves its slot's weight by up to 2^4 either way.
    maps.uniform[19] = 8.0f * ground.height_strength;
    return maps;
}

void PaintedBinding::bind(const PaintedMaps &maps, uint32_t sampler_flags)
{
    if (!bgfx::isValid(uniform_))
    {
        uniform_ = bgfx::createUniform("u_fxPainted", bgfx::UniformType::Vec4, 5);
        samplers_ = {bgfx::createUniform("s_fxPaintedColour", bgfx::UniformType::Sampler),
                     bgfx::createUniform("s_fxPaintedNormal", bgfx::UniformType::Sampler)};
        // Mid grey at the middle height; flat, rough, open.
        const uint8_t texels[2][4] = {{128, 128, 128, 128}, {128, 128, 255, 255}};
        for (size_t i = 0; i < stand_in_.size(); ++i)
        {
            // Two layers: one alone would be a plain 2D texture.
            const bgfx::Memory *memory = bgfx::alloc(2 * 4);
            std::copy_n(texels[i], 4, memory->data);
            std::copy_n(texels[i], 4, memory->data + 4);
            stand_in_[i] = bgfx::createTexture2D(1, 1, false, 2, bgfx::TextureFormat::RGBA8, BGFX_TEXTURE_NONE, memory);
        }
    }
    bgfx::setUniform(uniform_, maps.uniform.data(), 5);
    for (size_t i = 0; i < samplers_.size(); ++i)
        bgfx::setTexture(uint8_t(2 + i), samplers_[i], bgfx::isValid(maps.arrays[i]) ? maps.arrays[i] : stand_in_[i],
                         sampler_flags);
}

void PaintedBinding::shutdown()
{
    if (!bgfx::isValid(uniform_))
        return;
    bgfx::destroy(uniform_);
    uniform_ = BGFX_INVALID_HANDLE;
    for (size_t i = 0; i < samplers_.size(); ++i)
    {
        bgfx::destroy(samplers_[i]);
        bgfx::destroy(stand_in_[i]);
        samplers_[i] = BGFX_INVALID_HANDLE;
        stand_in_[i] = BGFX_INVALID_HANDLE;
    }
}

} // namespace storm::effects

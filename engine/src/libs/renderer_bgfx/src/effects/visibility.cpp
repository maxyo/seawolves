#include "effects/visibility.hpp"

#include <algorithm>

namespace storm::effects
{

bool Visibility::set(const fx::PlaceProbes &probes, float offset)
{
    reset();
    const fx::VisibilityVolume &v = probes.visibility;
    const bool lobes = !probes.ao.Empty();
    const bgfx::Memory *texels = nullptr;
    if (lobes)
    {
        // Two slabs along y: per cell the visibility (and two unused bytes), then the lobes.
        const size_t layer = static_cast<size_t>(v.size[0]) * v.size[1], cells = v.Cells();
        texels = bgfx::alloc(static_cast<uint32_t>(cells * 8));
        for (int z = 0; z < v.size[2]; ++z)
            for (size_t i = 0; i < layer; ++i)
            {
                const size_t c = z * layer + i;
                uint8_t *low = texels->data + (z * 2 * layer + i) * 4, *high = low + layer * 4;
                low[0] = v.sky_open[c * 2];
                low[1] = v.sky_open[c * 2 + 1];
                low[2] = low[3] = 0;
                std::copy_n(probes.ao.visibility.data() + c * fx::kAoLobes, fx::kAoLobes, high);
            }
    }
    else
        texels = bgfx::copy(v.sky_open.data(), static_cast<uint32_t>(v.sky_open.size()));
    const int height = v.size[1] * (lobes ? 2 : 1);
    bound_.texture = bgfx::createTexture3D(static_cast<uint16_t>(v.size[0]), static_cast<uint16_t>(height),
                                           static_cast<uint16_t>(v.size[2]), false,
                                           lobes ? bgfx::TextureFormat::RGBA8 : bgfx::TextureFormat::RG8,
                                           BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP | BGFX_SAMPLER_W_CLAMP, texels);
    if (!bgfx::isValid(bound_.texture))
        return false;
    for (int i = 0; i < 3; ++i)
    {
        const float extent = v.cell * static_cast<float>(v.size[i]);
        bound_.world_to_uvw[i * 5] = 1.0f / extent;
        bound_.world_to_uvw[12 + i] = -v.origin[i] / extent;
    }
    bound_.world_to_uvw[15] = 1.0f;
    bound_.offset = offset;
    bound_.ao_cell = lobes ? v.cell : 0.0f;
    bound_.texel_y = lobes ? 1.0f / static_cast<float>(height) : 0.0f;
    return true;
}

void Visibility::reset()
{
    if (bgfx::isValid(bound_.texture))
        bgfx::destroy(bound_.texture);
    bound_ = {};
}

} // namespace storm::effects

#include "effects/visibility.hpp"

#include <algorithm>

namespace storm::effects
{

bool Visibility::set(const fx::PlaceProbes &probes, float offset)
{
    reset();
    const fx::VisibilityVolume &v = probes.visibility;
    const fx::ContactOcclusion &contact = probes.contact;
    const bool lobes = !probes.ao.Empty();
    const size_t width = static_cast<size_t>(v.size[0]), rows = static_cast<size_t>(v.size[1]),
                 depth = static_cast<size_t>(v.size[2]);
    const size_t edge = static_cast<size_t>(contact.side) + 1;
    const fx::ContactOcclusion::Stack stack =
        contact.Empty() ? fx::ContactOcclusion::Stack{} : contact.StackOf(contact.Bricks(), v);
    const size_t height = rows * (lobes ? 2 : 1) + stack.rows;
    const bgfx::Memory *texels = nullptr;
    if (lobes)
    {
        texels = bgfx::alloc(static_cast<uint32_t>(width * height * depth * 4));
        std::fill_n(texels->data, texels->size, uint8_t{0});
        const auto texel = [&](size_t x, size_t y, size_t z) {
            return texels->data + ((z * height + y) * width + x) * 4;
        };
        for (size_t z = 0, c = 0; z < depth; ++z)
            for (size_t y = 0; y < rows; ++y)
                for (size_t x = 0; x < width; ++x, ++c)
                {
                    const uint16_t brick = contact.Empty() ? uint16_t{0} : contact.brick[c];
                    uint8_t *low = texel(x, y, z);
                    low[0] = v.sky_open[c * 2];
                    low[1] = v.sky_open[c * 2 + 1];
                    low[2] = static_cast<uint8_t>(brick & 0xff);
                    low[3] = static_cast<uint8_t>(brick >> 8);
                    std::copy_n(probes.ao.visibility.data() + c * fx::kAoLobes, fx::kAoLobes, texel(x, rows + y, z));
                }
        const uint8_t *from = contact.lobes.data();
        for (size_t b = 0; b < contact.Bricks(); ++b)
            for (size_t z = 0; z < edge; ++z)
                for (size_t y = 0; y < edge; ++y, from += edge * fx::kAoLobes)
                    std::copy_n(from, edge * fx::kAoLobes,
                                texel(b % stack.across * edge, 2 * rows + b / (stack.across * stack.deep) * edge + y,
                                      b / stack.across % stack.deep * edge + z));
    }
    else
        texels = bgfx::copy(v.sky_open.data(), static_cast<uint32_t>(v.sky_open.size()));
    bound_.texture =
        bgfx::createTexture3D(static_cast<uint16_t>(width), static_cast<uint16_t>(height), static_cast<uint16_t>(depth),
                              false, lobes ? bgfx::TextureFormat::RGBA8 : bgfx::TextureFormat::RG8,
                              BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP | BGFX_SAMPLER_W_CLAMP, texels);
    if (!bgfx::isValid(bound_.texture))
        return false;
    bound_.layout = {static_cast<float>(width), static_cast<float>(height), static_cast<float>(depth),
                     static_cast<float>(rows)};
    for (int i = 0; i < 3; ++i)
    {
        const float extent = v.cell * bound_.layout[i];
        bound_.world_to_uvw[i * 5] = 1.0f / extent;
        bound_.world_to_uvw[12 + i] = -v.origin[i] / extent;
    }
    bound_.world_to_uvw[15] = 1.0f;
    bound_.offset = offset;
    bound_.ao_cell = lobes ? v.cell : 0.0f;
    bound_.slab_top = lobes ? (static_cast<float>(rows) - 0.5f) / static_cast<float>(height) : 1.0f;
    if (!contact.Empty())
        bound_.contact = {static_cast<float>(contact.side), v.cell / static_cast<float>(contact.side),
                          0.5f * contact.own};
    return true;
}

void Visibility::reset()
{
    if (bgfx::isValid(bound_.texture))
        bgfx::destroy(bound_.texture);
    bound_ = {};
}

} // namespace storm::effects

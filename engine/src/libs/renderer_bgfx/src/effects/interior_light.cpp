#include "effects/interior_light.hpp"

#include "storm/fx/settings.hpp"
#include "storm/render/log.hpp"

#include <bx/math.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace storm::effects
{

void InteriorLight::shutdown()
{
    if (bgfx::isValid(map_))
        bgfx::destroy(map_);
    for (bgfx::UniformHandle *u : {&s_room_, &u_interior_})
        if (bgfx::isValid(*u))
            bgfx::destroy(*u);
    map_ = BGFX_INVALID_HANDLE;
    s_room_ = u_interior_ = BGFX_INVALID_HANDLE;
}

void InteriorLight::set(const fx::InteriorLight *light)
{
    if (light)
        light_ = *light;
    else
        light_.reset();
    built_ = {-1.0f, -1.0f, -1.0f, -1.0f};
    dirty_ = true;
}

void InteriorLight::set_periods(const std::array<float, 4> &shares)
{
    shares_ = shares;
    // A step of a 255th of a share between builds: below what the picture shows.
    for (size_t p = 0; p < shares.size(); ++p)
        if (std::abs(shares[p] - built_[p]) > 1.0f / 255.0f)
            dirty_ = true;
}

float InteriorLight::exposure_ev() const
{
    return light_ ? fx::InteriorCoverage(*light_, eye_) * light_->exposure_ev : 0.0f;
}

void InteriorLight::upload()
{
    dirty_ = false;
    built_ = shares_;
    if (bgfx::isValid(map_))
        bgfx::destroy(map_);
    map_ = BGFX_INVALID_HANDLE;
    uniforms_ = {};
    if (!light_)
        return;
    const fx::InteriorLight &v = *light_;
    const bgfx::Caps *caps = bgfx::getCaps();
    if (!(caps->formats[bgfx::TextureFormat::RGBA16F] & BGFX_CAPS_FORMAT_TEXTURE_3D))
    {
        if (render::Once(reported_))
            render::Log().error("effects: the GPU has no 3D RGBA16F textures: interiors draw without their game's "
                                "interior light");
        return;
    }
    std::vector<float> texels = fx::BuildInteriorLight(v, shares_);
    // No baked period in this hour's mix (or no probes): one probe that is not valid, so the volume still recolours
    // the ambient and adds nothing.
    const std::array<int, 3> dims = texels.empty() ? std::array<int, 3>{1, 1, 1} : v.dims;
    if (texels.empty())
        texels.assign(16, 0.0f);
    std::vector<uint16_t> half(texels.size());
    std::transform(texels.begin(), texels.end(), half.begin(), [](float f) { return bx::halfFromFloat(f); });
    map_ = bgfx::createTexture3D(static_cast<uint16_t>(dims[0]), static_cast<uint16_t>(dims[1]),
                                 static_cast<uint16_t>(4 * dims[2]), false, bgfx::TextureFormat::RGBA16F,
                                 BGFX_SAMPLER_UVW_CLAMP,
                                 bgfx::copy(half.data(), static_cast<uint32_t>(half.size() * sizeof(uint16_t))));
    for (int a = 0; a < 3; ++a)
    {
        const glm::vec3 row = v.axes[a] / v.size[a];
        uniforms_[a] = {row.x, row.y, row.z, 0.5f - glm::dot(row, v.center)};
    }
    const glm::vec3 fade = v.blend_distance > 0.0f ? v.size / v.blend_distance : glm::vec3(1e6f);
    uniforms_[3] = {fade.x, fade.y, fade.z, 1.0f};
    const float luma = std::max(glm::dot(v.tint, glm::vec3(0.2126f, 0.7152f, 0.0722f)), 1e-5f);
    const glm::vec3 tint = v.tint / luma * v.tint_mix * v.diffuse;
    uniforms_[4] = {tint.r, tint.g, tint.b, (1.0f - v.tint_mix) * v.diffuse};
    // The game samples the free space on the lit side: 0.45 of the smallest cell off the surface, at most 0.8 m.
    const glm::vec3 spacing = v.size / glm::vec3(dims[0], dims[1], dims[2]);
    const float cell = std::min({spacing.x, spacing.y, spacing.z});
    uniforms_[5] = {float(dims[0]), float(dims[1]), float(dims[2]), std::min(0.45f * cell, 0.8f)};
}

bool InteriorLight::bind()
{
    if (!bgfx::isValid(u_interior_))
    {
        s_room_ = bgfx::createUniform("s_fxRoomLight", bgfx::UniformType::Sampler);
        u_interior_ = bgfx::createUniform("u_fxInterior", bgfx::UniformType::Vec4, kRows);
    }
    if (dirty_)
        upload();
    if (!bgfx::isValid(map_))
    {
        const std::array<std::array<float, 4>, kRows> off{};
        bgfx::setUniform(u_interior_, off.data(), kRows);
        return false;
    }
    const std::vector<std::array<float, 4>> windows =
        fx::PackInteriorWindows(*light_, eye_, daylight_, window_sky_, most_windows_);
    std::copy(windows.begin(), windows.end(), uniforms_.begin() + 6);
    bgfx::setUniform(u_interior_, uniforms_.data(), kRows);
    bgfx::setTexture(fx::kRoomLightStage, s_room_, map_, BGFX_SAMPLER_UVW_CLAMP);
    return true;
}

} // namespace storm::effects

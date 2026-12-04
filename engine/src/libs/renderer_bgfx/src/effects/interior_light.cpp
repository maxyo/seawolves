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
    return light_ ? fx::InteriorExposureEv(*light_, eye_) : 0.0f;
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
    const bool texels_baked = !texels.empty();
    // No baked period in this hour's mix (or no probes): one probe that is not valid at the unit, which no volume
    // samples; the volumes still recolour the ambient.
    const std::array<int, 3> dims = texels.empty() ? std::array<int, 3>{1, 1, 1} : v.dims;
    if (texels.empty())
        texels.assign(fx::kInteriorSlabs * 4, 0.0f);
    std::vector<uint16_t> half(texels.size());
    std::transform(texels.begin(), texels.end(), half.begin(), [](float f) { return bx::halfFromFloat(f); });
    map_ = bgfx::createTexture3D(static_cast<uint16_t>(dims[0]), static_cast<uint16_t>(dims[1]),
                                 static_cast<uint16_t>(fx::kInteriorSlabs * dims[2]), false,
                                 bgfx::TextureFormat::RGBA16F, BGFX_SAMPLER_UVW_CLAMP,
                                 bgfx::copy(half.data(), static_cast<uint32_t>(half.size() * sizeof(uint16_t))));
    // The turn from the world into a box, 0..1 over its size: three rows from `row` on.
    const auto box_rows = [this](size_t row, const fx::InteriorBox &box) {
        for (int a = 0; a < 3; ++a)
        {
            const glm::vec3 axis = box.axes[a] / box.size[a];
            uniforms_[row + a] = {axis.x, axis.y, axis.z, 0.5f - glm::dot(axis, box.center)};
        }
    };
    for (size_t i = 0; i < v.volumes.size(); ++i)
    {
        const fx::InteriorLight::Volume &volume = v.volumes[i];
        box_rows(kVolumes + 5 * i, volume.box);
        const glm::vec3 fade = volume.blend_distance > 0.0f ? volume.box.size / volume.blend_distance : glm::vec3(1e6f);
        uniforms_[kVolumes + 5 * i + 3] = {fade.x, fade.y, fade.z, float(v.volumes.size())};
        const float luma = std::max(glm::dot(volume.tint, glm::vec3(0.2126f, 0.7152f, 0.0722f)), 1e-5f);
        const glm::vec3 tint = volume.tint / luma * volume.tint_mix * volume.diffuse;
        uniforms_[kVolumes + 5 * i + 4] = {tint.r, tint.g, tint.b, (1.0f - volume.tint_mix) * volume.diffuse};
    }
    box_rows(0, v.grid);
    uniforms_[3] = {float(dims[0]), float(dims[1]), float(dims[2]), float(texels_baked ? v.baked : -1)};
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
    // The windows take the rows the volumes leave.
    const size_t first = kVolumes + 5 * light_->volumes.size();
    const int room = static_cast<int>((kRows - first) / 4);
    const std::vector<std::array<float, 4>> windows =
        fx::PackInteriorWindows(*light_, eye_, daylight_, window_sky_, std::min(most_windows_, room));
    uniforms_[4] = windows.front();
    std::copy(windows.begin() + 1, windows.end(), uniforms_.begin() + static_cast<std::ptrdiff_t>(first));
    bgfx::setUniform(u_interior_, uniforms_.data(), kRows);
    bgfx::setTexture(fx::kRoomLightStage, s_room_, map_, BGFX_SAMPLER_UVW_CLAMP);
    return true;
}

} // namespace storm::effects

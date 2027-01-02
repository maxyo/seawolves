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
    return light_ ? fx::InteriorExposureEv(*light_, shares_, eye_) : 0.0f;
}

void InteriorLight::upload()
{
    dirty_ = false;
    built_ = shares_;
    uniforms_ = {};
    fx::InteriorTexels texels;
    if (light_)
    {
        if (!(bgfx::getCaps()->formats[bgfx::TextureFormat::RGBA16F] & BGFX_CAPS_FORMAT_TEXTURE_3D))
        {
            if (render::Once(reported_))
                render::Log().error("effects: the GPU has no 3D RGBA16F textures: interiors draw without their game's "
                                    "interior light");
            light_.reset();
        }
        else
            texels = fx::BuildInteriorTexels(*light_, shares_);
    }
    // No baked period in this hour's mix (or no probes): one probe that is not valid at the unit, which no volume
    // samples; the volumes still recolour the ambient.
    if (light_ && texels.rgba.empty())
    {
        texels.size = {1, 1, 1};
        texels.rgba.assign(4, 0.0f);
    }
    if (bgfx::isValid(map_) && texels.size != map_size_)
    {
        bgfx::destroy(map_);
        map_ = BGFX_INVALID_HANDLE;
    }
    if (!light_)
        return;
    const fx::InteriorLight &v = *light_;
    const auto [width, height, depth] =
        std::array<uint16_t, 3>{uint16_t(texels.size[0]), uint16_t(texels.size[1]), uint16_t(texels.size[2])};
    // The room's texture stays through its hours, which only change its texels.
    if (!bgfx::isValid(map_))
        map_ = bgfx::createTexture3D(width, height, depth, false, bgfx::TextureFormat::RGBA16F, BGFX_SAMPLER_UVW_CLAMP);
    map_size_ = texels.size;
    const bgfx::Memory *half = bgfx::alloc(uint32_t(texels.rgba.size() * sizeof(uint16_t)));
    std::transform(texels.rgba.begin(), texels.rgba.end(), reinterpret_cast<uint16_t *>(half->data),
                   [](float f) { return bx::halfFromFloat(f); });
    bgfx::updateTexture3D(map_, 0, 0, 0, 0, width, height, depth, half);
    // The turn from the world into a box, 0..1 over its size: three rows from `row` on.
    const auto box_rows = [this](size_t row, const fx::InteriorBox &box) {
        for (int a = 0; a < 3; ++a)
        {
            const glm::vec3 axis = box.axes[a] / box.size[a];
            uniforms_[row + a] = {axis.x, axis.y, axis.z, 0.5f - glm::dot(axis, box.center)};
        }
    };
    uniforms_[0] = {float(v.volumes.size()), 0.0f, 0.0f, 0.0f};
    uniforms_[2] = {1.0f / float(width), 1.0f / float(height), 1.0f / float(depth), 0.0f};
    size_t grid_row = kVolumes + 6 * v.volumes.size();
    for (size_t i = 0; i < v.volumes.size(); ++i)
    {
        const fx::InteriorLight::Volume &volume = v.volumes[i];
        const fx::InteriorLight::Settings settings = fx::InteriorSettings(volume, shares_);
        const size_t row = kVolumes + 6 * i;
        const bool lit = texels.first.size() > i && texels.first[i] >= 0;
        box_rows(row, volume.box);
        const glm::vec3 fade = volume.blend_distance > 0.0f ? volume.box.size / volume.blend_distance : glm::vec3(1e6f);
        uniforms_[row + 3] = {fade.x, fade.y, fade.z, lit ? float(grid_row) : 0.0f};
        const float luma = std::max(glm::dot(settings.tint, glm::vec3(0.2126f, 0.7152f, 0.0722f)), 1e-5f);
        const glm::vec3 tint = settings.tint / luma * settings.tint_mix * settings.diffuse;
        uniforms_[row + 4] = {tint.r, tint.g, tint.b, (1.0f - settings.tint_mix) * settings.diffuse};
        uniforms_[row + 5] = {settings.window_tint.r, settings.window_tint.g, settings.window_tint.b,
                              lit ? float(volume.grid.windows) : 0.0f};
        if (!lit)
            continue;
        const std::array<int, 3> &dims = volume.grid.dims;
        box_rows(grid_row, volume.grid.box);
        uniforms_[grid_row + 3] = {float(dims[0]), float(dims[1]), float(dims[2]), float(texels.first[i])};
        grid_row += 4;
    }
    windows_from_ = grid_row;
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
    // The windows take the rows the volumes and their probes leave.
    const int room = static_cast<int>((kRows - windows_from_) / 4);
    const std::vector<std::array<float, 4>> windows =
        fx::PackInteriorWindows(*light_, eye_, daylight_, window_sky_, std::min(most_windows_, room));
    uniforms_[0][1] = float((windows.size() - 1) / 4);
    uniforms_[1] = windows.front();
    std::copy(windows.begin() + 1, windows.end(), uniforms_.begin() + static_cast<std::ptrdiff_t>(windows_from_));
    uniforms_[0][2] = float(windows_from_);
    bgfx::setUniform(u_interior_, uniforms_.data(), kRows);
    bgfx::setTexture(fx::kRoomLightStage, s_room_, map_, BGFX_SAMPLER_UVW_CLAMP);
    return true;
}

std::vector<fx::WindowRay> InteriorLight::window_rays(const glm::vec3 &to_light, float sun) const
{
    std::vector<fx::WindowRay> rays;
    if (!light_)
        return rays;
    std::vector<const fx::InteriorLight::Window *> nearest;
    for (const fx::InteriorLight::Window &window : light_->windows)
        nearest.push_back(&window);
    std::ranges::stable_sort(nearest, {}, [&](const fx::InteriorLight::Window *w) {
        return glm::distance(eye_, 0.5f * (w->corners[0] + w->corners[2]));
    });
    nearest.resize(std::min(nearest.size(), size_t(most_windows_)));
    for (const fx::InteriorLight::Window *window : nearest)
        if (const std::optional<fx::WindowRay> ray = fx::MakeWindowRay(*window, to_light, sun, daylight_))
            rays.push_back(*ray);
    return rays;
}

} // namespace storm::effects

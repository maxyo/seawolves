// A prefab variant's look (scene_data::PresetMaterial) laid on an object's surface.
#pragma once

#include "geos.h"

#include <storm/scene_data/scene_data.hpp>

#include <functional>
#include <string>

namespace storm::geometry
{

// Puts the preset's maps in place of the surface's; `texture(path, map)` makes the renderer's texture of a material
// file path. "ao_texture" replaces the second texture only where the surface draws one (occlusion_uv1), null takes it
// away; false: the preset gives a second texture to a surface without one (not drawn).
inline bool ApplyTexturePreset(const storm::scene_data::PresetMaterial &look, GEOS::SURFACE &surface,
                               const std::function<GEOS::ID(const std::string &, bool)> &texture)
{
    if (look.albedo_texture)
        surface.albedo = texture(*look.albedo_texture, false);
    if (look.albedo_uv)
        surface.albedo_uv = *look.albedo_uv;
    if (look.rma_texture)
    {
        surface.rma = texture(*look.rma_texture, true);
        surface.packed_normal = false;
    }
    if (look.normal_texture)
        surface.normal = texture(*look.normal_texture, true);
    if (!look.ao_texture)
        return true;
    if (!*look.ao_texture)
    {
        surface.occlusion_uv1 = false;
        surface.occlusion = -1;
        return true;
    }
    if (!surface.occlusion_uv1)
        return false;
    surface.occlusion = texture(**look.ao_texture, false);
    return true;
}

} // namespace storm::geometry

// The glow round a light of a lights.ini type (Caribbean Legend's "PointLight": halo and flares), read the way that
// game's engine takes it; such a file's engine draws these glows and no textured corona at all (Lights).
#pragma once

#include <storm_glm.h>

#include <algorithm>

namespace storm::location
{

struct LightGlow
{
    float size = 0.0f; // world units; 0: none
    float intensity = 0.0f;
    float distance = 0.0f; // seen up to
    glm::vec3 color{0.0f};
    glm::vec3 offset{0.0f};
};

// A lights.ini whose types give their glow: some section has a "PointLight" key. `Ini`: INIFILE's section walk and
// ReadString.
template <typename Ini> bool HasGlows(Ini &ini)
{
    char name[256];
    char value[64];
    for (bool more = ini.GetSectionName(name, sizeof(name) - 1); more;
         more = ini.GetSectionNameNext(name, sizeof(name) - 1))
        if (ini.ReadString(name, "PointLight", value, sizeof(value), ""))
            return true;
    return false;
}

// The type's glow: none unless its PointLight is set; the defaults are that engine's for a lamp's glow
// (scene_data::Fonar).
template <typename Ini> LightGlow ReadGlow(Ini &ini, const char *type)
{
    LightGlow g;
    if (ini.GetInt(type, "PointLight", 0) == 0)
        return g;
    g.size = std::max(ini.GetFloat(type, "halo_size", 0.25f), 0.0f);
    g.intensity = std::max(ini.GetFloat(type, "halo_intensity", 0.6f), 0.0f);
    g.distance = std::max(ini.GetFloat(type, "halo_distance", 80.0f), 0.0f);
    g.color = {ini.GetFloat(type, "halo_r", 1.0f), ini.GetFloat(type, "halo_g", 0.35f),
               ini.GetFloat(type, "halo_b", 0.08f)};
    g.offset = {ini.GetFloat(type, "halo_offset_x", 0.0f), ini.GetFloat(type, "halo_offset_y", 0.0f),
                ini.GetFloat(type, "halo_offset_z", 0.0f)};
    return g;
}

} // namespace storm::location

//    Spirenkov Maxim aka Sp-Max Shaman, 2001
//
//    Lights

#include "lights.h"

#include "flame_flicker.hpp"
#include "light_choice.hpp"
#include "light_glow.hpp"

#include <cmath>
#include <string>

#include "core.h"
#include "v_file_service.h"
#include "storm/cosmetic_time.hpp"
#include "storm/environment/point_lights.hpp"
#include "storm/render/effects.hpp"
#include "string_compare.hpp"

namespace
{
// Frames between the tests of the line of sight to a lamp (see Lights::Realize), with the camera still and moving.
constexpr uint32_t kRayPeriodStill = 16;
constexpr uint32_t kRayPeriodMoving = 4;
} // namespace

// A lights.ini in Caribbean Legend's format gives its types a light profile (coreRadius, falloffWidth,
// brightnessScale): then every type takes one, with that engine's defaults for the keys it leaves out.
bool Lights::HasProfiles(INIFILE &ini)
{
    char name[256];
    char value[64];
    for (bool more = ini.GetSectionName(name, sizeof(name) - 1); more;
         more = ini.GetSectionNameNext(name, sizeof(name) - 1))
        for (const char *key : {"coreRadius", "falloffWidth", "brightnessScale"})
            if (ini.ReadString(name, key, value, sizeof(value), ""))
                return true;
    return false;
}

void Lights::ReadType(INIFILE &ini, LightType &type, bool profile, bool halos)
{
    const char *lName = type.name;
    type.color.b = ini.GetFloat(lName, "b", 1.0f);
    type.color.g = ini.GetFloat(lName, "g", 1.0f);
    type.color.r = ini.GetFloat(lName, "r", 1.0f);
    type.color.a = 1.0f;
    type.dxLight.Type = D3DLIGHT_POINT;
    type.dxLight.Range = ini.GetFloat(lName, "range", 10.0f);
    type.dxLight.Attenuation0 = ini.GetFloat(lName, "att0", 0.0f);
    type.dxLight.Attenuation1 = ini.GetFloat(lName, "att1", 0.0f);
    type.dxLight.Attenuation2 = ini.GetFloat(lName, "att2", 1.0f);
    type.profile = {};
    if (profile)
    {
        // Caribbean Legend's defaults: the core 0.07 of the range, the width 2.3 m, the brightness 40 / 7.
        type.profile.core = ini.GetFloat(lName, "coreRadius", 0.07f * type.dxLight.Range);
        type.profile.width = ini.GetFloat(lName, "falloffWidth", 2.3f);
        type.profile.brightness = ini.GetFloat(lName, "brightnessScale", 40.0f / 7.0f);
        if (!(type.profile.width > 0.0f) || !(type.profile.brightness >= 0.0f) || !(type.profile.core >= 0.0f))
        {
            core.Trace("Location lights: %s: falloffWidth must be above 0, coreRadius and brightnessScale not below: "
                       "it lights nothing",
                       lName);
            type.profile = {0.0f, 1.0f, 0.0f};
        }
        // Their colours are linear light; ours are squared into it (fxLightColor).
        type.color.r = std::sqrt(std::max(type.color.r, 0.0f));
        type.color.g = std::sqrt(std::max(type.color.g, 0.0f));
        type.color.b = std::sqrt(std::max(type.color.b, 0.0f));
    }
    // (That engine's default, for a type of a file with profiles.)
    type.flickerSmoothing = profile ? std::max(ini.GetFloat(lName, "flickerSmoothing", 0.15f), 0.0f) : 0.0f;
    type.dxLight.Diffuse = type.color;
    type.flicker = ini.GetFloat(lName, "flicker", 0.0f);
    type.freq = ini.GetFloat(lName, "freq", 0.0f);
    type.flickerSlow = ini.GetFloat(lName, "flickerSlow", 0.0f);
    type.freqSlow = ini.GetFloat(lName, "freqSlow", 0.0f);
    type.corona = -1;
    if (halos)
        type.halo = storm::location::ReadGlow(ini, lName);
    type.coronaRange = ini.GetFloat(lName, "coronaRange", 20.0f);
    type.coronaSize = ini.GetFloat(lName, "coronaSize", 1.0f);
    if (!halos && type.coronaRange > 0.0f && type.coronaSize > 0.0f)
    {
        type.invCoronaRange = 1.0f / type.coronaRange;
        char texture[256];
        if (ini.ReadString(lName, "corona", texture, sizeof(texture), "") && texture[0])
            type.corona = rs->TextureCreate(texture);
    }
    type.coronaRange2 = type.coronaRange * type.coronaRange;
    if (type.flicker <= 0.0f)
        type.freq = 0.0f;
    if (type.flicker > 1.0f)
        type.flicker = 1.0f;
    if (type.freq <= 0.0f)
        type.flicker = 0.0f;
    if (type.freq > 0.0f)
        type.p = 1.0f / type.freq;
    if (type.flickerSlow <= 0.0f)
        type.freqSlow = 0.0f;
    if (type.flickerSlow > 1.0f)
        type.flickerSlow = 1.0f;
    if (type.freqSlow <= 0.0f)
        type.flickerSlow = 0.0f;
    if (type.freqSlow > 0.0f)
        type.pSlow = 1.0f / type.freqSlow;
}

Lights::Lights()
    : lighter_code(0), lampModels{}, buf{}
{
    rs = nullptr;
    collide = nullptr;
    numTypes = 0;
    maxTypes = 0;
    numLights = 0;
    maxLights = 0;
    for (int32_t i = 0; i < 8; i++)
    {
        lt[i].light = -1;
        lt[i].set = false;
    }
    numLampModels = 0;
}

Lights::~Lights()
{
    for (int32_t i = 0; i < numTypes; i++)
    {
        if (types[i].corona >= 0 && rs)
            rs->TextureRelease(types[i].corona);
        delete[] types[i].name;
    }
    if (rs)
        for (int32_t i = 1; i < 8; i++)
            rs->LightEnable(i, false);
}

bool Lights::Init()
{
    // renderer
    rs = static_cast<VRenderer *>(core.GetService("renderer"));
    if (!rs)
        throw std::runtime_error("No service: renderer");
    collide = static_cast<COLLIDE *>(core.GetService("COLL"));
    // read the parameters
    auto ini = fio->OpenIniFile("RESOURCE\\Ini\\lights.ini");
    if (!ini)
    {
        core.Trace("Location lights not inited -> RESOURCES\\Ini\\lights.ini not found");
        return false;
    }
    const bool profiles = HasProfiles(*ini);
    const bool halos = storm::location::HasGlows(*ini);
    char lName[256];
    auto res = ini->GetSectionName(lName, sizeof(lName) - 1);
    while (res)
    {
        lName[sizeof(lName) - 1] = 0;
        int32_t i;
        for (i = 0; i < numTypes; i++)
        {
            if (storm::iEquals(lName, types[i].name))
            {
                core.Trace("Location lights redefinition light: %s", lName);
                break;
            }
        }
        if (i == numTypes)
        {
            types.push_back({});
            // Save the name
            const auto len = strlen(lName) + 1;
            types[numTypes].name = new char[len];
            memcpy(types[numTypes].name, lName, len);
            ReadType(*ini, types[numTypes], profiles, halos);
            numTypes++;
        }
        res = ini->GetSectionNameNext(lName, sizeof(lName) - 1);
    }
    if (numTypes == 0)
    {
        core.Trace("Location lights not inited -> 0 light types");
        return false;
    }
    // start executing
    core.SetLayerType(EXECUTE, layer_type_t::execute);
    core.AddToLayer(EXECUTE, GetId(), 10);
    core.SetLayerType(REALIZE, layer_type_t::realize);
    core.AddToLayer(REALIZE, GetId(), -1000);
    return true;
}

void Lights::Execute(uint32_t delta_time)
{
    componentsDirty = true; // current RGB changed; rebuild at most once before receiver/shadow consumers
    if (core.Controls->GetDebugAsyncKeyState(VK_SHIFT) < 0 && core.Controls->GetDebugAsyncKeyState(VK_F11) < 0)
    {
        for (int32_t i = 0; i < numTypes; i++)
            UpdateLightTypes(i);
    }
    // The flames' flicker is only for the eye: real time, so the time scale changes neither its speed nor its strength.
    const float seconds = storm::CosmeticDeltaSeconds(delta_time, core.GetRDeltaTime());
    // A type the place's lighting preset leaves unlit at this hour gives no light (no schedule: every type is lit).
    std::vector<int8_t> typeLit(numTypes, -1);
    for (int32_t i = 0; i < numLights; i++)
    {
        auto &light = lights[i];
        auto &l = types[light.type];
        if (typeLit[light.type] < 0)
            typeLit[light.type] = storm::environment::PointLightGroupLit(l.name) ? 1 : 0;
        light.lit = typeLit[light.type] != 0;
        if (l.flicker == 0.0f && l.flickerSlow == 0.0f)
            continue;
        float k = storm::location::StepFlameFlicker(
            light.flicker, {l.flicker, l.p, l.flickerSlow, l.freqSlow, l.pSlow, l.flickerSmoothing}, seconds);
        // A profile's colours are stored as the root of their linear light (ReadType): the flame scales the light.
        if (l.profile.width > 0.0f)
            k = std::sqrt(k);
        light.color.b = k * l.color.b;
        light.color.g = k * l.color.g;
        light.color.r = k * l.color.r;
    }
}

void Lights::Realize(uint32_t delta_time)
{
    // Camera position
    glm::vec3 pos, ang;
    rs->GetCamera(pos, ang, ang.x);

    RebuildComponents();
    // Carried sources remain independent; static components share immutable original-member metadata.
    std::vector<storm::render::EffectsPointLight> dynamic;
    for (const auto &g : components)
        if (g.moving)
            dynamic.push_back({g.position, g.color, g.range,
                               g.attenuation[0], g.attenuation[1], g.attenuation[2], g.profile});
    storm::render::SetEffectsDynamicLights(dynamic);
    storm::render::SetEffectsAggregateLamps(aggregateSnapshot);

    DrawHalos(pos);
    // The types the schedule leaves unlit: the lamp objects of those types show no glow either.
    std::vector<std::string> unlit;
    for (int32_t i = 0; i < numTypes; i++)
        if (!storm::environment::PointLightGroupLit(types[i].name))
            unlit.emplace_back(types[i].name);
    storm::render::SetEffectsUnlitLightTypes(unlit);

    // Draw coronas
    glm::mat4 camMtx;
    rs->GetTransform(D3DTS_VIEW, storm::math::d3dMatrix(camMtx));
    rs->SetTransform(D3DTS_VIEW, storm::math::d3dMatrix(glm::mat4()));
    rs->SetTransform(D3DTS_WORLD, storm::math::d3dMatrix(glm::mat4()));
    const auto camPDist = -(pos.x * storm::math::vx(camMtx).z + pos.y * storm::math::vy(camMtx).z + pos.z * storm::math::vz(camMtx).z);
    const uint32_t period = pos == lastCamera ? kRayPeriodStill : kRayPeriodMoving;
    lastCamera = pos;
    for (int32_t i = 0, n = 0; i < numLights; i++)
    {
        // Source
        auto &ls = lights[i];
        auto &l = types[ls.type];
        if (l.corona < 0)
            continue;
        // in the foreground
        auto dist = ls.pos.x * storm::math::vx(camMtx).z + ls.pos.y * storm::math::vy(camMtx).z + ls.pos.z * storm::math::vz(camMtx).z + camPDist;
        if (dist < -2.0f * l.coronaSize)
            continue;
        const auto dx = ls.pos.x - pos.x;
        const auto dy = ls.pos.y - pos.y;
        const auto dz = ls.pos.z - pos.z;
        auto d = dx * dx + dy * dy + dz * dz;
        auto isVisible = d < l.coronaRange2;
        if (!isVisible)
            continue;

        // Visibility: the ray from the camera to the lamp is cast when the lamp moved, and then every few frames (the
        // corona fades over 125 ms, and the ray also meets characters walking through it); lamps are spread over the
        // frames by their index.
        if (collide)
        {
            auto &ray = ls.ray;
            const bool lampMoved = !ray.known || ray.lamp.x != ls.pos.x || ray.lamp.y != ls.pos.y || ray.lamp.z != ls.pos.z;
            if (lampMoved || ++ray.age >= period)
            {
                ray.seen = collide->Trace(core.GetEntityIds(SUN_TRACE), pos, glm::vec3(ls.pos.x, ls.pos.y, ls.pos.z),
                                          lampModels, numLampModels) > 1.0f;
                ray.lamp = ls.pos;
                ray.age = lampMoved ? static_cast<uint32_t>(i) % period : 0;
                ray.known = true;
            }
            isVisible = ray.seen;
        }
        ls.corona += isVisible ? 0.008f * delta_time : -0.008f * delta_time;
        if (ls.corona <= 0.0f)
        {
            ls.corona = 0.0f;
            continue;
        }
        if (ls.corona > 1.0f)
            ls.corona = 1.0f;
        dist = sqrtf(d);
        d = dist * l.invCoronaRange;
        if (d > 1.0f)
            d = 1.0f;
        auto alpha = 1.0f;
        if (d < 0.3f)
            alpha *= 0.2f + 0.8f * d / 0.3f;
        if (d > 0.4f)
        {
            alpha *= 1.0f - (d - 0.4f) / 0.6f;
            alpha *= alpha;
        }
        alpha *= ls.corona * 255.0f;
        // Deviation coefficient
        d = ls.flicker.i * 0.4f;
        if (d < -0.1f)
            d = -0.1f;
        if (d > 0.1f)
            d = 0.1f;
        d += 1.0f;
        // Current size
        const auto size = d * l.coronaSize;
        // Transparency
        alpha *= d;
        if (alpha < 0.0f)
            alpha = 0.0f;
        if (alpha > 255.0f)
            alpha = 255.0f;
        auto pos = storm::math::transformPoint(camMtx, glm::vec3(ls.pos.x, ls.pos.y, ls.pos.z));
        // Colour
        auto c = static_cast<uint32_t>(alpha);
        c |= (c << 24) | (c << 16) | (c << 8);
        // Angle of rotation
        float cs, sn;
        if (dist > 0.0f)
        {
            auto _cs = (dx * storm::math::vx(camMtx).z + dz * storm::math::vz(camMtx).z);
            auto _sn = (dx * storm::math::vz(camMtx).z - dz * storm::math::vx(camMtx).z);
            auto kn = _cs * _cs + _sn * _sn;
            if (kn > 0.0f)
            {
                kn = 1.0f / sqrtf(kn);
                _cs *= kn;
                _sn *= kn;
                cs = (_cs * _cs - _sn * _sn);
                sn = 2.0f * _cs * _sn;
            }
            else
            {
                cs = 1.0f;
                sn = 0.0f;
            }
        }
        else
        {
            cs = 1.0f;
            sn = 0.0f;
        }
        // fill in
        buf[n * 6 + 0].pos = pos + glm::vec3(size * (-cs + sn), size * (sn + cs), 0.0f);
        buf[n * 6 + 0].color = c;
        buf[n * 6 + 0].u = 0.0f;
        buf[n * 6 + 0].v = 0.0f;
        buf[n * 6 + 1].pos = pos + glm::vec3(size * (-cs - sn), size * (sn - cs), 0.0f);
        buf[n * 6 + 1].color = c;
        buf[n * 6 + 1].u = 0.0f;
        buf[n * 6 + 1].v = 1.0f;
        buf[n * 6 + 2].pos = pos + glm::vec3(size * (cs + sn), size * (-sn + cs), 0.0f);
        buf[n * 6 + 2].color = c;
        buf[n * 6 + 2].u = 1.0f;
        buf[n * 6 + 2].v = 0.0f;
        buf[n * 6 + 3].pos = buf[n * 6 + 2].pos;
        buf[n * 6 + 3].color = c;
        buf[n * 6 + 3].u = 1.0f;
        buf[n * 6 + 3].v = 0.0f;
        buf[n * 6 + 4].pos = buf[n * 6 + 1].pos;
        buf[n * 6 + 4].color = c;
        buf[n * 6 + 4].u = 0.0f;
        buf[n * 6 + 4].v = 1.0f;
        buf[n * 6 + 5].pos = pos + glm::vec3(size * (cs - sn), size * (-sn - cs), 0.0f);
        buf[n * 6 + 5].color = c;
        buf[n * 6 + 5].u = 1.0f;
        buf[n * 6 + 5].v = 1.0f;
        n++;
        rs->TextureSet(0, l.corona);
        rs->DrawPrimitiveUP(D3DPT_TRIANGLELIST, D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1, n * 2, buf, sizeof(Vertex),
                            "Coronas");
        n = 0;
    }
    rs->SetTransform(D3DTS_VIEW, storm::math::d3dMatrix(camMtx));

    // Debug
    if (core.Controls->GetDebugAsyncKeyState(VK_SHIFT) < 0 && core.Controls->GetDebugAsyncKeyState(VK_SPACE) < 0)
    {
        PrintDebugInfo();
    }
}

void Lights::DrawHalos(const glm::vec3 &camera)
{
    std::vector<storm::render::EffectsHalo> halos;
    for (uint32_t i = 0; i < numLights; i++)
    {
        const Light &ls = lights[i];
        const auto &h = types[ls.type].halo;
        if (!ls.lit || !(h.size > 0.0f) || !(h.intensity > 0.0f))
            continue;
        const glm::vec3 centre = glm::vec3(ls.pos.x, ls.pos.y, ls.pos.z) + h.offset * ls.scale;
        const float size = h.size * ls.scale;
        if (glm::distance(centre, camera) >= h.distance)
            continue;
        // The glow follows the flame: the light's own intensity, 1 + its flicker (that engine's per-light factor).
        const float shown = h.intensity * std::max(1.0f + ls.flicker.i, 0.0f);
        halos.push_back({.points = {centre},
                         .size = size,
                         .body = std::clamp(0.1f * size, 0.01f, 0.15f), // the flame, by that engine's rule
                         .color = {h.color.r * shown, h.color.g * shown, h.color.b * shown},
                         .max_distance = h.distance,
                         .group = {}}); // its light is lit: the schedule was asked above
    }
    storm::render::DrawEffectsHalos(halos);
}

// Find source index
int32_t Lights::FindLight(const char *name)
{
    if (!name || !name[0])
        return -1;
    for (int32_t i = 0; i < numTypes; i++)
        if (storm::iEquals(name, types[i].name))
            return i;
    return -1;
}

// Add source to location
void Lights::AddLight(int32_t index, const glm::vec3 &pos, uint64_t owner)
{
    if (index == -1)
        return;
    Assert(index >= 0 && index < numTypes);
    if (numLights >= maxLights)
    {
        maxLights += 32;
        lights.resize(maxLights);
    }
    componentsDirty = true;
    lights[numLights].identity = nextLightIdentity++;
    lights[numLights].color = types[index].color;
    lights[numLights].pos.x = pos.x;
    lights[numLights].pos.y = pos.y;
    lights[numLights].pos.z = pos.z;
    lights[numLights].flicker = {};
    lights[numLights].type = index;
    lights[numLights].ray = {};
    lights[numLights].owner = owner;
    lights[numLights].key.clear();
    lights[numLights].scale = 1.0f;
    lights[numLights].lit = true;

    // Send a message to the lighter
    if (const auto eid = core.GetEntityId("Lighter"))
    {
        core.Send_Message(eid, "sffffffffffs", "AddLight", pos.x, pos.y, pos.z, types[index].color.r,
                          types[index].color.g, types[index].color.b, types[index].dxLight.Attenuation0,
                          types[index].dxLight.Attenuation1, types[index].dxLight.Attenuation2,
                          types[index].dxLight.Range, types[index].name);
    }

    numLights++;
}

// Add lantern model
bool Lights::AddLampModel(const entid_t lampModel)
{
    if (numLampModels >= sizeof(lampModels) / sizeof(entid_t))
        return false;
    lampModels[numLampModels++] = lampModel;
    return true;
}

template <typename Pick> void Lights::EraseLights(Pick &&remove)
{
    for (int32_t i = static_cast<int32_t>(numLights) - 1; i >= 0; --i)
        if (remove(lights[i]))
        {
            numLights--;
            for (auto k = i; k < static_cast<int32_t>(numLights); k++)
                lights[k] = lights[k + 1];
            storm::location::RebaseMovingLights(aMovingLight, i);
        }
    componentsDirty = true;
}

void Lights::DelAllLights()
{
    aMovingLight.clear();
    EraseLights([](const Light &l) { return l.owner == 0; });
}

void Lights::DelLightsOf(uint64_t owner)
{
    EraseLights([owner](const Light &l) { return l.owner == owner; });
}

void Lights::SetLightsOf(uint64_t owner, const std::vector<storm::location::PlacedLight> &placed)
{
    EraseLights([&](const Light &l) {
        return l.owner == owner && !storm::location::StillPlaced(placed, l.key, types[l.type].name);
    });
    for (const storm::location::PlacedLight &p : placed)
    {
        const auto had = std::find_if(lights.begin(), lights.begin() + numLights,
                                      [&](const Light &l) { return l.owner == owner && l.key == p.key; });
        size_t at = had - lights.begin();
        if (at == numLights)
        {
            const int32_t type = FindLight(p.type.c_str());
            if (type < 0)
            {
                core.Trace("Location lights: %s: no light type %s in lights.ini", p.key.c_str(), p.type.c_str());
                continue;
            }
            AddLight(type, p.position, owner);
            lights[at].key = p.key;
        }
        lights[at].pos = {p.position.x, p.position.y, p.position.z};
        lights[at].scale = p.scale;
    }
}

D3DLIGHT9 Lights::DxLight(const Light &light) const
{
    D3DLIGHT9 scaled = types[light.type].dxLight;
    scaled.Range *= light.scale;
    scaled.Attenuation1 /= light.scale;
    scaled.Attenuation2 /= light.scale * light.scale;
    return scaled;
}

// Add portable source
int32_t Lights::AddMovingLight(const char *type, const glm::vec3 &pos)
{
    int32_t idx;
    for (idx = 0; idx < 1000; idx++)
    {
        int32_t n;
        for (n = 0; n < aMovingLight.size(); n++)
            if (aMovingLight[n].id == idx)
                break;
        if (n == aMovingLight.size())
            break;
    }
    if (idx == 1000)
        return -1;

    const auto nType = FindLight(type);
    if (nType < 0)
        return -1;

    aMovingLight.emplace_back(MovingLight{idx, static_cast<int32_t>(numLights)});
    AddLight(nType, pos);
    return idx;
}

// Put portable source in new position
void Lights::UpdateMovingLight(int32_t id, const glm::vec3 &pos)
{
    for (int32_t n = 0; n < aMovingLight.size(); n++)
    {
        if (aMovingLight[n].id == id)
        {
            const auto i = aMovingLight[n].light;
            if (i >= 0 && i < numLights)
            {
                lights[i].pos = *(D3DVECTOR *)&pos;
                componentsDirty = true;
            }
            return;
        }
    }
}

// Remove portable source
void Lights::DelMovingLight(int32_t id)
{
    for (int32_t n = 0; n < aMovingLight.size(); n++)
        if (aMovingLight[n].id == id)
        {
            const auto erased = aMovingLight[n].light;
            numLights--;
            for (auto i = erased; i < numLights; i++)
                lights[i] = lights[i + 1];
            storm::location::RebaseMovingLights(aMovingLight, erased);
            componentsDirty = true;
            return;
        }
}

// Shared by legacy model lights and effects/shadows; no per-model all-pairs graph construction.
void Lights::RebuildComponents()
{
    if (!componentsDirty)
        return;
    std::vector<bool> moving(numLights, false);
    for (const MovingLight &m : aMovingLight)
        if (m.light >= 0 && m.light < numLights)
            moving[m.light] = true;
    std::vector<storm::location::ComponentSource> sources;
    sources.reserve(numLights);
    for (uint32_t i = 0; i < numLights; ++i)
    {
        const Light &l = lights[i];
        const auto &t = types[l.type];
        // An unlit light (the schedule) has no steady colour: it joins no fixture and lights nothing.
        const float on = l.lit ? 1.0f : 0.0f;
        const D3DLIGHT9 dx = DxLight(l);
        const storm::fx::LightProfile profile{t.profile.core * l.scale, t.profile.width * l.scale,
                                              t.profile.brightness};
        sources.push_back({l.identity, {l.pos.x, l.pos.y, l.pos.z}, glm::vec3(t.color.r, t.color.g, t.color.b) * on,
                           glm::vec3(l.color.r, l.color.g, l.color.b) * on, dx.Range,
                           {dx.Attenuation0, dx.Attenuation1, dx.Attenuation2}, profile,
                           moving[i]});
    }
    components = storm::location::BuildLightComponents(sources);
    storm::fx::AggregateSnapshot snapshot;
    for (const auto &g : components)
    {
        storm::fx::AggregateGroup group;
        group.id = g.id;
        group.center = g.position;
        group.first = static_cast<uint32_t>(snapshot.members.size());
        group.count = static_cast<uint32_t>(g.members.size());
        group.moving = g.moving;
        group.authored_range = sources[g.members.front()].range;
        group.attenuation = g.attenuation;
        group.profile = g.profile;
        for (const size_t i : g.members)
        {
            const auto &m = sources[i];
            snapshot.members.push_back({m.id, m.position, m.color, m.steady, m.range, m.attenuation});
        }
        snapshot.groups.push_back(group);
    }
    aggregateSnapshot = storm::render::ShapeEffectsAggregates(std::move(snapshot));
    componentsDirty = false;
}

// Set the light sources for a model at `pos` (a character, a lit model of the location)
void Lights::SetLightsAt(const glm::vec3 &pos)
{
    UnsetLights();
    uint32_t d3d_light_index = max_d3d_lights - max_d3d_custom_lights;
    RebuildComponents();
    const bool compound = aggregateSnapshot && aggregateSnapshot->valid() &&
                          storm::render::EffectsAggregateLightsAvailable();
    // Raw baseline is explicit for capacity/device/Original failures. No summed centroid reaches that path.
    const auto strength = [&](size_t i) {
        if (compound)
            return storm::fx::AggregateScore({aggregateSnapshot, static_cast<uint32_t>(i)}, {pos.x, pos.y, pos.z}, 0);
        const auto &l = lights[i];
        const auto &t = types[l.type];
        if (!l.lit)
            return 0.0f;
        const D3DLIGHT9 dx = DxLight(l);
        return storm::location::LightStrength(float(storm::location::LightLuminance({t.color.r,t.color.g,t.color.b})),
            dx.Attenuation0, dx.Attenuation1, dx.Attenuation2, dx.Range,
            glm::length(pos - glm::vec3(l.pos.x,l.pos.y,l.pos.z)));
    };
    for (const uint32_t index : storm::location::ChooseLights(compound ? components.size() : numLights, strength, max_d3d_custom_lights))
    {
        const size_t original = compound ? components[index].members.front() : index;
        const auto &source = lights[original];
        D3DLIGHT9 light = DxLight(source);
        light.Diffuse = source.color;
        light.Position = source.pos;
        if (compound)
        {
            const auto &g = aggregateSnapshot->groups[index];
            light.Position = {g.center[0], g.center[1], g.center[2]};
            light.Range = g.authored_range;
        }
        rs->SetLight(d3d_light_index, &light);
        if (compound)
            storm::render::SetEffectsLightAggregate(d3d_light_index, {aggregateSnapshot, index});
        rs->LightEnable(d3d_light_index, true);
        lt[d3d_light_index].light = index;
        lt[d3d_light_index].set = true;
        ++d3d_light_index;
    }
}

void Lights::UnsetLights()
{
    for (auto i = max_d3d_lights - max_d3d_custom_lights; i < max_d3d_lights; i++)
    {
        if (lt[i].set)
        {
            lt[i].set = false;
            rs->LightEnable(i, false);
        }
    }
}

// Update source types
void Lights::UpdateLightTypes(int32_t i)
{
    componentsDirty = true;
    auto ini = fio->OpenIniFile("RESOURCE\\Ini\\lights.ini");
    if (!ini)
        return;
    ReadType(*ini, types[i], HasProfiles(*ini), storm::location::HasGlows(*ini));
    for (int32_t c = 0; c < numLights; c++)
    {
        if (lights[c].type != i)
            continue;
        lights[c].color = types[i].color;
    }
}

void Lights::PrintDebugInfo()
{
    for (uint32_t i = 0; i < numLights; ++i)
    {
        auto lightPos = *(glm::vec3*)&lights[i].pos;
        auto scale = 1.0f;

        static glm::mat4 mtx, view, prj;
        static D3DVIEWPORT9 vp;
        storm::math::ProjectedPoint vrt;
        rs->GetTransform(D3DTS_VIEW, storm::math::d3dMatrix(view));
        rs->GetTransform(D3DTS_PROJECTION, storm::math::d3dMatrix(prj));
        mtx = prj * view;
        storm::math::invertRigid(view);
        rs->GetViewport(&vp);
        storm::math::projectPoints(mtx, &lightPos, &vrt, 1, vp.Width * 0.5f, vp.Height * 0.5f, sizeof(glm::vec3), sizeof(storm::math::ProjectedPoint));
        vrt.y -= rs->CharHeight(FONT_DEFAULT) / 2;

        glm::vec3 pos, ang;
        rs->GetCamera(pos, ang, ang.x);
        // visibility
        const auto camPDist = -(pos.x * storm::math::vx(view).z + pos.y * storm::math::vy(view).z + pos.z * storm::math::vz(view).z);

        auto &ls = lights[i];
        auto &l = types[ls.type];
        if (l.corona < 0)
            continue;
        // in the foreground
        auto dist = ls.pos.x * storm::math::vx(view).z + ls.pos.y * storm::math::vy(view).z + ls.pos.z * storm::math::vz(view).z + camPDist;
        if (dist < -2.0f * l.coronaSize)
            continue;
        const auto dx = ls.pos.x - pos.x;
        const auto dy = ls.pos.y - pos.y;
        const auto dz = ls.pos.z - pos.z;
        auto d = dx * dx + dy * dy + dz * dz;
        auto isVisible = d < l.coronaRange2;
        if (!isVisible)
            continue;

        rs->SetTransform(D3DTS_VIEW, storm::math::d3dMatrix(glm::mat4()));
        rs->SetTransform(D3DTS_WORLD, storm::math::d3dMatrix(glm::mat4()));

        rs->ExtPrint(FONT_DEFAULT, D3DCOLOR_ARGB(255, 255, 255, 255), 0x00000000, PR_ALIGN_CENTER, 
            false, scale, 0, 0,
                     static_cast<int32_t>(vrt.x), static_cast<int32_t>(vrt.y), fmt::format("{}", d).c_str());

        // print idx
        auto color = D3DCOLOR_ARGB(255, 233, 30, 30);
        vrt.y -= 1.5 * rs->CharHeight(FONT_DEFAULT) / 2;
        for (const auto [_, light] : lt)
        {
            if (i == light)
            {
                color = D3DCOLOR_ARGB(255, 30, 233, 30);
            }
        }
        rs->ExtPrint(FONT_DEFAULT, color, 0x00000000, PR_ALIGN_CENTER, false, scale, 0, 0, static_cast<int32_t>(vrt.x),
                     static_cast<int32_t>(vrt.y),
                     fmt::format("{}", i).c_str());

        
        rs->SetTransform(D3DTS_VIEW, storm::math::d3dMatrix(view));
    }
}

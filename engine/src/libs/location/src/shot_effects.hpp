// What a game gives its engine for a shot, read as Caribbean Legend's engine reads it: Resource/INI/shooting_effects.json
// (per profile: the muzzle flash, the gun pan's puff and the tracer, Effekseer effects, and the camera's recoil and
// shake) and Resource/INI/shooting_ignition.json (the pan's sound). One-handed guns use "one_handed", the musket
// "two_handed". A game without the files has none of it.
#pragma once

#include "camera_recoil.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>

namespace storm::location
{

struct ShotEffect
{
    bool enabled = false;
    std::string effect; // game path of the .efkefc
    float scale = 1, speed = 1, opacity = 1;
    std::string locator; // the gun pan's: the firearm's locator it plays at
};

struct ShotTracer
{
    bool enabled = false;
    std::string effect;
    float widthScale = 1, speed = 1, opacity = 1;
    int32_t maxPerShot = 0; // of a grapeshot's pellets
};

struct ShotProfile
{
    ShotCameraProfile camera;
    ShotEffect muzzle, gunPan;
    ShotTracer tracer;
    std::string ignitionSound;
};

struct ShotEffects
{
    bool present = false; // the game gives shooting_effects.json: its shots are the file's, on or off
    bool enabled = false;
    ShotProfile oneHanded, twoHanded;

    const ShotProfile &Of(bool musket) const
    {
        return musket ? twoHanded : oneHanded;
    }
};

namespace detail
{
// CL's reader keeps a scale at least 0.01, a speed at least 0.05 and an opacity at least 0 (0x1404cb870).
inline void ReadEffect(const nlohmann::json &j, ShotEffect &e)
{
    e.enabled = j.value("enabled", false);
    e.effect = j.value("effect", std::string());
    e.scale = std::max(j.value("scale", 1.0f), 0.01f);
    e.speed = std::max(j.value("speed", 1.0f), 0.05f);
    e.opacity = std::max(j.value("opacity", 1.0f), 0.0f);
    e.locator = j.value("locator", std::string());
}
} // namespace detail

// shooting_effects.json; an error names what is wrong (the file is the game's data, read once per location).
inline ShotEffects ParseShotEffects(std::string_view json, std::string &error)
{
    ShotEffects effects;
    const auto root = nlohmann::json::parse(json, nullptr, false);
    if (!root.is_object() || root.value("schema_version", 0) != 1 || !root.contains("profiles"))
    {
        error = "not a schema_version 1 object with \"profiles\"";
        return effects;
    }
    effects.present = true;
    effects.enabled = root.value("enabled", false);
    const auto profile = [&](const char *name, ShotProfile &p) {
        const auto &profiles = root["profiles"];
        if (!profiles.contains(name))
        {
            error = std::string("no profile ") + name;
            return;
        }
        const auto &pr = profiles[name];
        const auto &r = pr.value("recoil", nlohmann::json::object());
        auto &c = p.camera;
        c.recoil = r.value("enabled", false);
        c.pitchDeg = r.value("pitch_degrees", 0.0f);
        c.yawDeg = r.value("yaw_degrees", 0.0f);
        c.rollDeg = r.value("roll_degrees", 0.0f);
        c.backM = r.value("back_m", 0.0f);
        c.frequencyHz = r.value("frequency_hz", 0.0f);
        c.damping = r.value("damping_ratio", 1.0f);
        c.maxPitchDeg = r.value("max_pitch_degrees", 0.0f);
        c.maxYawDeg = r.value("max_yaw_degrees", 0.0f);
        const auto &s = pr.value("shake", nlohmann::json::object());
        c.shake = s.value("enabled", false);
        c.durationS = s.value("duration_s", 0.0f);
        c.offsetM = s.value("offset_m", 0.0f);
        c.angleDeg = s.value("angle_degrees", 0.0f);
        c.shakeHz = s.value("frequency_hz", 0.0f);
        detail::ReadEffect(pr.value("muzzle", nlohmann::json::object()), p.muzzle);
        detail::ReadEffect(pr.value("gun_pan", nlohmann::json::object()), p.gunPan);
        const auto &t = pr.value("tracer", nlohmann::json::object());
        p.tracer.enabled = t.value("enabled", false);
        p.tracer.effect = t.value("effect", std::string());
        p.tracer.widthScale = std::max(t.value("width_scale", 1.0f), 0.01f);
        p.tracer.speed = std::max(t.value("speed", 1.0f), 0.05f);
        p.tracer.opacity = std::max(t.value("opacity", 1.0f), 0.0f);
        p.tracer.maxPerShot = std::max(t.value("max_per_shot", 0), 0);
    };
    profile("one_handed", effects.oneHanded);
    profile("two_handed", effects.twoHanded);
    return effects;
}

// shooting_ignition.json: the sound the pan makes when a shot starts.
inline void ParseShotIgnition(std::string_view json, ShotEffects &effects, std::string &error)
{
    const auto root = nlohmann::json::parse(json, nullptr, false);
    if (!root.is_object() || !root.contains("profiles"))
    {
        error = "not an object with \"profiles\"";
        return;
    }
    const auto &profiles = root["profiles"];
    effects.oneHanded.ignitionSound = profiles.value("one_handed", nlohmann::json::object()).value("sound", "");
    effects.twoHanded.ignitionSound = profiles.value("two_handed", nlohmann::json::object()).value("sound", "");
}

// Which of a grapeshot's `pellets` (0-based) draws a tracer: all when they are no more than `maxPerShot`, else that
// many spread evenly (CL 0x1406111e0).
constexpr bool PelletHasTracer(int32_t index, int32_t pellets, int32_t maxPerShot)
{
    if (index < 0 || index >= pellets || maxPerShot <= 0)
        return false;
    return pellets <= maxPerShot || (static_cast<int64_t>(index) * maxPerShot) % pellets < maxPerShot;
}

} // namespace storm::location

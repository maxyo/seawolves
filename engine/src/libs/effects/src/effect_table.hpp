// The effect ids a game names in Resource/Effects/effects.json (README.md): parsed once, read by the natives and the
// Effects entity. Pure code, checked by tests/effects.
#pragma once

#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace storm::effects
{

inline constexpr std::string_view kEffectsDirectory = "resource/effects/";
inline constexpr std::string_view kEffectTableFile = "resource/effects/effects.json";

struct EffectEntry
{
    enum class Kind
    {
        Effekseer,      // .efkefc, played by the Effects entity
        ParticleSystem, // .xps, created by the "particles" entity
    };
    Kind kind = Kind::Effekseer;
    std::string file; // as the table names it: "CLTorchFire.efkefc", "Fire.xps"
    float speed = 1.0f;

    // The game path of an Effekseer effect.
    std::string EffectPath() const
    {
        return std::string(kEffectsDirectory) + file;
    }
};

// The table's "_smoke_lighting" settings: the fill light of the listed Effekseer files is multiplied by
// night_ambient_scale at night (the game's engine clips it to 0..1; 1: no change).
struct SmokeLighting
{
    float night_ambient_scale = 1.0f;
    std::vector<std::string> files; // game paths, as EffectEntry::EffectPath
};

struct EffectTable
{
    std::map<std::string, EffectEntry> entries; // by the id folded to lower case
    SmokeLighting smoke_lighting;
    std::vector<std::string> errors; // entries left out, and why

    // The entry of an id (case-insensitive), or nullptr.
    const EffectEntry *Find(std::string_view id) const;
    // The Effekseer effects whose ids begin with one of the prefixes (lower case); a file several ids name is given
    // once.
    std::vector<const EffectEntry *> EffekseerWithPrefixes(std::span<const std::string_view> prefixes) const;
};

// The table of a whole effects.json. Keys with an empty string value are section titles; "_smoke_lighting" is the
// settings block {"night_ambient_scale": number, "files": [names]}; an entry is {"file": <.efkefc or .xps>, "speed":
// number (1 when absent), "subframe_update": bool (Effekseer only; README.md)}. Anything else, a key included, is left
// out with an error.
EffectTable ParseEffectTable(std::string_view json);

} // namespace storm::effects

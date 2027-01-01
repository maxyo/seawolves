#pragma once

// The game the engine runs, for the few things the game's own files cannot tell: values that two games give
// different meanings, built-ins whose signature differs, the script version the engine accepts. Everything a
// profile changes is a row of kGameProfiles below; code reads gameProfileFacts() and never compares profiles.

#include "preload.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>

namespace storm
{
enum class GameProfile : uint8_t
{
    Legacy,          // To Each His Own and every game that is not detected as another profile
    CaribbeanLegend, // Caribbean Legend 2.0
};

enum class ScriptType : uint8_t
{
    Void,
    Int,
    Float,
    String,
};

// A built-in whose return type in this game is not the one of the engine's table.
struct BuiltinReturnType
{
    std::string_view name;
    ScriptType type;
};

// Where a colliding value is read.
enum class CollidingIdDomain : uint8_t
{
    Message,       // the first long of an entity message
    SoundPlayType, // the type argument of MSG_SOUND_PLAY
};

enum class CollidingIdMeaning : uint8_t
{
    None, // the value means the same in every game
    WhrLightningAdd,
    WhrUpdateState,
    SoundResume, // "lll": id, fade time
    SoundPause,  // "lll": id, paused
    SoundTypeMp3_3D,
    SoundTypeFmodEvent,
};

struct CollidingId
{
    CollidingIdDomain domain;
    int32_t value;
    CollidingIdMeaning meaning;
};

// How the script VM computes ints and floats (core README "Script numbers").
enum class NumberModel : uint8_t
{
    Narrow, // 32-bit ints, float32
    Wide,   // 64-bit ints, doubles
};

// What the script state holds beyond values and text attributes (core README "Attribute values and saved events").
enum class StateModel : uint8_t
{
    Storm,    // attributes hold text only; handlers and posted events are not part of a save
    HighSeas, // Caribbean Legend: `:=` makes an attribute hold a script value; a save keeps the handlers
              // and the posted events
};

struct GameProfileFacts
{
    std::string_view name;
    // The profile's identity as the application's files name it (the touch interface's adapter set: scripts.json).
    std::string_view key;
    int32_t script_version; // the scripts' iScriptVersion the engine accepts, also GetEngineVersion()
    std::span<const BuiltinReturnType> builtin_returns;
    std::span<const CollidingId> colliding_ids; // every value whose meaning differs between the games
    // GetDLCenabled answers "owned" for every add-on: they were published as part of the game. Otherwise only for
    // the add-ons the player says he owns (platform/desktop_settings.hpp PlayerSettings).
    bool dlc_published_with_game;
    // The renderer makes normal, gloss and height maps and the neural x2 textures from the game's textures. A game that
    // ships its own maps gets none of them, not even for its models without maps, and no «Обработка текстур» settings.
    bool generates_texture_maps;
    // The game camera keeps the vertical angle of a 16:9 picture on every window shape (Caribbean Legend);
    // otherwise the horizontal angle (renderer/src/projection.hpp).
    bool camera_keeps_vertical_angle;
    NumberModel number_model;
    // strlen, strcut, findSubStr, text[a .. b] and text[i] count UTF-8 characters (Caribbean Legend; its
    // findSubStr also ignores the case of Latin and Cyrillic letters); otherwise bytes. GetSymbol and @ count
    // characters for every game.
    bool text_positions_in_characters;
    StateModel state_model;
    // The language whose pictures the game shows where it ships none in the player's (Caribbean Legend ships its maps
    // in Russian, English and Chinese only); empty: a game that ships them in every language it has.
    std::string_view pictures_language;
    // How the ids of what starts in the middle of play begin, and where it does: read while such a place loads, not in
    // the frame of the first shot (core README "Preloading"). What the rules miss the engine learns by itself.
    std::span<const preload::Rule> preload_rules;
};

namespace profile_rows
{
inline constexpr CollidingId kLegacyIds[] = {
    {CollidingIdDomain::Message, 54000, CollidingIdMeaning::WhrLightningAdd},
    {CollidingIdDomain::Message, 77012, CollidingIdMeaning::SoundResume},
    {CollidingIdDomain::SoundPlayType, 3, CollidingIdMeaning::SoundTypeMp3_3D},
};
inline constexpr CollidingId kCaribbeanLegendIds[] = {
    {CollidingIdDomain::Message, 54000, CollidingIdMeaning::WhrUpdateState},
    {CollidingIdDomain::Message, 77012, CollidingIdMeaning::SoundPause},
    {CollidingIdDomain::SoundPlayType, 3, CollidingIdMeaning::SoundTypeFmodEvent},
};
// Caribbean Legend declares these built-ins with its own engine's types (Program/internal.c).
inline constexpr BuiltinReturnType kCaribbeanLegendReturns[] = {
    {"SaveEngineState", ScriptType::Int}, // whether the state was saved
    {"GetDeltaTime", ScriptType::Float},
    {"findSubStr", ScriptType::Int}, // the position, -1 when not found
};
// Both games name their sounds (sound_alias.ini) alike. At sea: guns, what their balls hit, the crew's answers to an
// order. On land: blades, firearms, blows, steps.
inline constexpr std::array kFightSounds = {
    preload::Rule{"sea", preload::Kind::Sound, "cannon_"},      preload::Rule{"sea", preload::Kind::Sound, "ball"},
    preload::Rule{"sea", preload::Kind::Sound, "bomb2"},        preload::Rule{"sea", preload::Kind::Sound, "grapes2"},
    preload::Rule{"sea", preload::Kind::Sound, "knippel2"},     preload::Rule{"sea", preload::Kind::Sound, "fly_ball"},
    preload::Rule{"sea", preload::Kind::Sound, "svist_"},       preload::Rule{"sea", preload::Kind::Sound, "fort"},
    preload::Rule{"sea", preload::Kind::Sound, "mast_fall"},    preload::Rule{"sea", preload::Kind::Sound, "ship_"},
    preload::Rule{"sea", preload::Kind::Sound, "sails_up"},     preload::Rule{"sea", preload::Kind::Sound, "coll_ship"},
    preload::Rule{"sea", preload::Kind::Sound, "bortreloaded"}, preload::Rule{"land", preload::Kind::Sound, "attack_"},
    preload::Rule{"land", preload::Kind::Sound, "N_"},          preload::Rule{"land", preload::Kind::Sound, "W_"},
    preload::Rule{"land", preload::Kind::Sound, "S_"},          preload::Rule{"land", preload::Kind::Sound, "w_"},
    preload::Rule{"land", preload::Kind::Sound, "Block"},       preload::Rule{"land", preload::Kind::Sound, "fight_"},
    preload::Rule{"land", preload::Kind::Sound, "pistol_"},     preload::Rule{"land", preload::Kind::Sound, "musket_"},
    preload::Rule{"land", preload::Kind::Sound, "rifle_"},      preload::Rule{"land", preload::Kind::Sound, "sword_"},
    preload::Rule{"land", preload::Kind::Sound, "pellet"},      preload::Rule{"land", preload::Kind::Sound, "recoil"},
    preload::Rule{"land", preload::Kind::Sound, "bullethit"},   preload::Rule{"land", preload::Kind::Sound, "step_"},
    preload::Rule{"land", preload::Kind::Sound, "run_"},
};
// The ids of effects.json: shots of ships, forts and firearms, what a ball hits, a ship blown up.
inline constexpr std::array kCaribbeanLegendEffects = {
    preload::Rule{"sea", preload::Kind::Effect, "nsa_cannon_"},
    preload::Rule{"sea", preload::Kind::Effect, "nsa_fort_"},
    preload::Rule{"sea", preload::Kind::Effect, "ball_"},
    preload::Rule{"sea", preload::Kind::Effect, "fort_cannon"},
    preload::Rule{"sea", preload::Kind::Effect, "ship_"},
    preload::Rule{"land", preload::Kind::Effect, "gun_"},
};
template <size_t A, size_t B>
constexpr std::array<preload::Rule, A + B> Join(const std::array<preload::Rule, A> &a,
                                                const std::array<preload::Rule, B> &b)
{
    std::array<preload::Rule, A + B> all;
    std::ranges::copy(b, std::ranges::copy(a, all.begin()).out);
    return all;
}
inline constexpr auto kCaribbeanLegendPreload = Join(kFightSounds, kCaribbeanLegendEffects);
} // namespace profile_rows

inline constexpr std::array<GameProfileFacts, 2> kGameProfiles = {{
    {"legacy (To Each His Own)",
     "legacy",
     54128,
     {},
     profile_rows::kLegacyIds,
     true,
     true,
     false,
     NumberModel::Narrow,
     false,
     StateModel::Storm,
     {},
     profile_rows::kFightSounds},
    {"Caribbean Legend", "caribbean_legend", 2230981, profile_rows::kCaribbeanLegendReturns,
     profile_rows::kCaribbeanLegendIds, false, false, true, NumberModel::Wide, true, StateModel::HighSeas, "english",
     profile_rows::kCaribbeanLegendPreload},
}};

constexpr const GameProfileFacts &gameProfileFacts(GameProfile profile)
{
    return kGameProfiles[static_cast<size_t>(profile)];
}

constexpr CollidingIdMeaning collidingIdMeaning(GameProfile profile, CollidingIdDomain domain, int32_t value)
{
    for (const auto &id : gameProfileFacts(profile).colliding_ids)
        if (id.domain == domain && id.value == value)
            return id.meaning;
    return CollidingIdMeaning::None;
}

// Caribbean Legend when the game has both of its markers (resource/texture_library.json, resource/shaders), which no
// earlier game has; every other game is the legacy profile. `exists` answers for a game-relative path, any case.
// `log` receives the reason of a marker found alone.
inline GameProfile detectGameProfile(const std::function<bool(const std::string &)> &exists,
                                     const std::function<void(const std::string &)> &log)
{
    constexpr const char *library = "resource/texture_library.json";
    constexpr const char *shaders = "resource/shaders";
    const bool hasLibrary = exists(library), hasShaders = exists(shaders);
    if (hasLibrary && hasShaders)
        return GameProfile::CaribbeanLegend;
    if (hasLibrary || hasShaders)
        log(std::string("only ") + (hasLibrary ? library : shaders) + " of the Caribbean Legend markers is present");
    return GameProfile::Legacy;
}

// The running game's profile: detected from the game directory on first use and logged.
GameProfile gameProfile();
inline const GameProfileFacts &gameProfileFacts()
{
    return gameProfileFacts(gameProfile());
}

// For tools that compile scripts without a game directory (script_check test); logged.
void setGameProfile(GameProfile profile);
} // namespace storm

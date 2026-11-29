// The health / energy / poison / heal bars over fighting characters for scripts that answer the per-character
// Character_Get* events (Caribbean Legend): a smooth damage trail, the heal's projection, hp serifs, the "%d/%d"
// hit points of the player's target and the archetype mark. Scripts that answer only NpcEvtHP / NpcEvtEny keep the
// older two-line bars drawn by Location.
#pragma once

#include "entity.h"
#include "storm_glm.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

class ATTRIBUTES;
class Character;
class Location;
class VRenderer;

namespace storm::location
{

class OverheadHud
{
  public:
    OverheadHud() = default;
    OverheadHud(const OverheadHud &) = delete;
    OverheadHud &operator=(const OverheadHud &) = delete;
    ~OverheadHud();

    void SetRenderer(VRenderer *rs);

    // A frame's bars of one character, `alpha` its visibility; false when the scripts do not answer
    // Character_GetCurHP, so the caller draws the older bars.
    bool Submit(const Character &chr, float alpha, float dt);
    // True once the scripts answered Character_GetCurHP: this location draws these bars.
    bool Active() const;
    void Draw(Location &location, bool drawBars, const Character *attackTarget);

    // MSG_CHARACTER_SMOOTHDMG: the hit points before a hit start the trail
    void SmoothDamage(entid_t chr, float hpBefore, bool critical);
    // MSG_CHARACTER_ACTIVEHEAL: a heal was used
    void ActiveHeal(entid_t chr);
    void SetBarTexture(entid_t chr, std::string_view path);
    void SetArchetypeTexture(entid_t chr, std::string_view path);
    // SetArchetypeMarkMode: 0 none, 1 over the player's target, 2 over everyone with bars
    void SetArchetypeMarkMode(int32_t mode);

  private:
    struct Params
    {
        float targetScale = 1.5f;
        float scaleTime = 0.3f;
        float textAlphaTime = 0.35f;
        float damageTime = 0.3f;
        float damageTimeMin = 0.3f;
        float activeHealTime = 0.5f;
        float hpSerifWidth = 50.0f;
        float barScale = 0.7f;
        float archetypeScale = 2.2f;
        std::string archetypeAlign = "center";
        float archetypeOffset = 0.25f;
        float textScale = 1.5f;
        float textOffset = 0.06f;
        float barExtension = 1.15f;
    };

    struct State
    {
        float trail = -1.0f; // hit points before the last hit, drawn while above the current ones
        float damageTimer = -1.0f;
        float healTimer = -1.0f;
        bool critical = false;
        float scale = 1.0f;
        float textAlpha = 0.0f;
        std::optional<int32_t> barTexture; // the default background unless the scripts set one
        int32_t archetypeTexture = -1;
    };

    struct Entry
    {
        glm::vec3 pos;
        float alpha;
        float hp, energy, heal, trail;
        int32_t segments;
        bool healActive, trailMoving, critical, poisoned, attack;
        float scale, textAlpha;
        int32_t curHp, maxHp;
        int32_t barTexture, archetypeTexture;
    };

    void ReadParams(ATTRIBUTES *location);
    int32_t Texture(std::string_view path);
    State &StateOf(entid_t chr);

    VRenderer *rs_ = nullptr;
    std::optional<bool> scriptsAnswer_;
    Params params_;
    int32_t archetypeMode_ = 0;
    entid_t attackTarget_ = invalid_entity;
    int32_t barsTexture_ = -1;
    int32_t backTexture_ = -1;
    std::unordered_map<std::string, int32_t> textures_;
    std::unordered_map<entid_t, State> states_;
    std::array<Entry, 32> entries_{};
    size_t numEntries_ = 0;
    uint32_t drawsSincePrune_ = 0;
};

} // namespace storm::location

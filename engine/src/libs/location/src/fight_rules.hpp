// The land fight's questions to the scripts and its decisions from their answers, one model for every game: a game
// whose scripts do not handle an event gets the documented default. Only the layout of the events it reports
// depends on the game (land_protocol.hpp). The asks are callbacks so the decisions run with fixed answers in the
// host checks.
#pragma once

#include "fight_input.hpp"
#include "land_protocol.hpp"
#include "message.h"
#include "npc_tactics.hpp"

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace storm::location
{

// An event the engine raises for an answer: nullopt when no handler answered.
using AskFloat = std::function<std::optional<float>(const char *event)>;
using AskInt = std::function<std::optional<int32_t>(const char *event)>;

struct NpcCancelParams
{
    bool enabled = false;
    float distProb = 0.0f, parryProb = 0.0f;
    float distReactionMin = 0.0f, distReactionMax = 0.0f;
    float parryReactionMin = 0.0f, parryReactionMax = 0.0f;
    float parryRefresh = 0.0f;
};

// What an NPC's fight AI is given by the scripts (NPC init and MSG_NPCHARACTER_FIGHTPROBABILITIES_UPDATE).
struct NpcFightParams
{
    float attackActive = 0.0f; // the probabilities and weights start from NpcTuning::defaults
    float weightFast = 0.0f, weightForce = 0.0f, weightRound = 0.0f, weightBreak = 0.0f,
          weightFeint = 0.0f; // no feints unless asked
    float defenceActive = 0.0f;
    float weightBlock = 0.0f, weightParry = 0.0f;
    bool recoilEnabled = true;
    float fireActive = 0.0f;
    bool fireEnabled = true;
    std::optional<int32_t> stunChance; // the chance a hit stuns, when the scripts give one
    float sprintEnergyCost = -1.0f;    // per second of an NPC sprint; negative: the scripts give none
    NpcCancelParams cancel;
};

struct MeleeReach
{
    float distance; // m
    float angle;    // degrees, as the animation's "Ang"
};

// A victim of a melee strike as the hit resolution sees it.
struct BlockInput
{
    bool victimBlocking; // block or block hit
    bool breakAttack;    // a break attack
    float defenceAngle;  // radians in [0, pi] between the victim's facing and the attacker
    bool bypassAttack;   // the strike's "Block bypass" event (not its "Attack")
};

struct BlockOutcome
{
    bool blocked;
    bool blockBreaks;     // the victim reacts with a broken block instead of the attack's reaction
    BlockBreak breakKind; // which of the broken block's variants, when it breaks
};

// One victim hit, for the Location_CharacterAttack event.
struct AttackReport
{
    entid_t attacker, victim;
    const char *type; // "fast", "force", "round", "break", "feint"
    bool blocked;
    bool gunBlade;                                                // the legacy sabergun strike
    std::optional<std::chrono::steady_clock::duration> blockHeld; // since the victim raised its block
    float defenceAngle;                                           // radians
};

// A shot, for the Location_CharacterFire event.
struct FireReport
{
    entid_t attacker, enemy;
    float kDist;
    bool hit;
    float aimTime = -1.0f; // s the gun was aimed; -1: a shot from the hip
    bool headShot = false;
};

// A strike played from a group of its own (the character's actions attack_block_bypass, attack_power_break,
// attack_power_round) instead of the attack's.
enum class SpecialAttack
{
    None,
    BlockBypass,
    PowerBreak,
    PowerRound,
};

class FightRules
{
  public:
    // `activityMax`: the game's bound of the attack and defence activity (land_protocol.hpp)
    NpcFightParams ReadNpcParams(const AskFloat &askFloat, const AskInt &askInt, const NpcTuning &tuning,
                                 float activityMax) const;
    // The energy an NPC needs for an action, for its choice between parry and block.
    float ActionEnergy(const AskFloat &ask) const;
    // Distance and angle a strike reaches from the animation's own; `ask` raises an event with the attack type.
    MeleeReach Reach(MeleeReach animation, const AskFloat &ask) const;
    // An attack the scripts allowed: `askTarget` raises an event with the attacker, the target and the type,
    // `askSelf` with the attacker alone.
    SpecialAttack Special(std::string_view type, bool targetBlocks, const AskInt &askTarget,
                          const AskInt &askSelf) const;
    // The speed a hit by a shot pushes the victim away with at `distance` metres; `ask` raises an event with the
    // shooter and the victim.
    float FireRepulse(float distance, const AskFloat &ask) const;
    // `backAngle`: asked only for a victim whose block may hold.
    BlockOutcome Block(const BlockInput &input, const AskFloat &backAngle) const;
    void ResetAttackEvent(MESSAGE &message, LandEventLayout layout, const AttackReport &report) const;
    void ResetFireEvent(MESSAGE &message, LandEventLayout layout, const FireReport &report) const;
};

inline const FightRules &fightRules()
{
    static const FightRules rules;
    return rules;
}

// The NPC fight's decisions from what it sees; `fightLevel` is the NPC's skill in [0, 1].
// How long a raised block is held, s: a random time in [min, max]; a better fencer lowers it sooner.
struct BlockTime
{
    float min, max;
};
BlockTime BlockTimeRange(float fightLevel, const DefenceTuning &tuning);
// An enemy's worth as the target of an attack: the weaker and the more in front of the NPC, the higher. `hp` and
// `energy` in [0, 1]; `ahead`: the cosine between the NPC's facing and the enemy. The fight model of a game that
// ships the tuning file does not weigh the energy.
float TargetScore(float hp, float energy, float ahead, const NpcTuning &tuning);
// The cosine within which an enemy that looks at the NPC counts as a danger.
float DangerCos(const FightTuning &tuning);
// A round attack is chosen only against enough enemies that look at the NPC (one fewer when it also wants to
// defend).
bool RoundAttackAllowed(int32_t dangers, bool wishDefence, const FightTuning &tuning);
// The chance to see a break attack coming.
float BreakRecognitionChance(float fightLevel, const DefenceTuning &tuning);
// Against a seen break attack with room behind: the chance to step back rather than parry.
float BreakRecoilChance(size_t enemies, float fightLevel, const DefenceTuning &tuning);
// With room behind: the chance to step back from `attackers` striking at once rather than block.
float RecoilChance(int32_t attackers, float fightLevel, const DefenceTuning &tuning);
// Room behind: the patch lets the NPC move `clearance` m back toward the probe point.
bool RecoilClear(float clearance, const DefenceTuning &tuning);

// The NPC attack cancel, run each frame of an NPC's fight; off unless the scripts enable it.
struct CancelInput
{
    bool attacking; // the NPC's current action is an attack
    bool hitDone;   // its strike has already landed in this swing
    bool hasTarget; // a live target
    float targetDistance;
    bool targetParries;
    bool targetStaggered; // hit, hit by a feint, parry, round or shot, or a broken block
};

enum class CancelAction
{
    None,
    Cancel,     // NPC_Event_DoCancelAttack(""), stop the attack, block for cancelBlockDuration
    CancelFast, // NPC_Event_DoCancelAttack("fast"), stop the attack, strike fast at once
};

class AttackCancel
{
  public:
    // `uniform01`: a random number in [0, 1); `askFast(count)`: NPC_Event_GetCancelFast, -1 no energy, 0 no,
    // 1 cancel into a fast strike.
    CancelAction Update(float dt, const CancelInput &input, const NpcCancelParams &params, const NpcTuning &tuning,
                        const std::function<float()> &uniform01, const std::function<int32_t(int32_t)> &askFast);

  private:
    bool decided_ = false;
    float scheduled_ = -1.0f; // seconds until a cancel; negative: none
    float parryRefresh_ = 0.0f;
    float fastCooldown_ = 0.0f;
    int32_t fastCount_ = 0;
};

} // namespace storm::location

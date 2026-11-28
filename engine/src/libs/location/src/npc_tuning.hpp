// The tunable values of the land NPC AI, named as Caribbean Legend's resource/ini/npc_ai_tuning.json names them
// ({"version": 1, "values": {NAME: number}}). The defaults are the engine's own values, the ones a game without the
// file gets (equal to the legacy engine's compiled constants where it has one).
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace storm::location
{

struct MovementTuning
{
    float stopGotoDist = 0.3f;         // NPC_STOP_GOTODIST
    float stopDistNpc = 1.5f;          // NPC_STOP_DIST_NPC
    float startDistNpc = 2.5f;         // NPC_START_DIST_NPC
    float runDistNpc = 10.0f;          // NPC_RUN_DIST_NPC
    float walkDistNpc = 4.0f;          // NPC_WALK_DIST_NPC
    float stopEscape = 20.0f;          // NPC_STOP_ESCAPE
    float runStopDistanceScale = 2.0f; // NPC_RUN_STOP_DISTANCE_SCALE
};

struct CancelTuning
{
    float targetDistance = 2.5f;       // NPC_ATTACK_CANCEL_TARGET_DISTANCE
    float fastCounterResetTime = 4.0f; // NPC_CANCEL_FAST_COUNTER_RESET_TIME
    float blockDuration = 0.2f;        // NPC_CANCEL_BLOCK_DURATION
    float distReactionMin = 0.1f;      // NPC_DEFAULT_CANCEL_DIST_REACTION_MIN
    float distReactionMax = 0.4f;      // NPC_DEFAULT_CANCEL_DIST_REACTION_MAX
    float parryReactionMin = 0.1f;     // NPC_DEFAULT_CANCEL_PARRY_REACTION_MIN
    float parryReactionMax = 0.4f;     // NPC_DEFAULT_CANCEL_PARRY_REACTION_MAX
    float parryRefresh = 2.0f;         // NPC_DEFAULT_CANCEL_PARRY_REFRESH
};

struct DefaultsTuning
{
    float attackProbability = 0.5f;   // NPC_DEFAULT_ATTACK_PROBABILITY
    float attackFastWeight = 0.2f;    // NPC_DEFAULT_ATTACK_FAST_WEIGHT
    float attackForceWeight = 0.5f;   // NPC_DEFAULT_ATTACK_FORCE_WEIGHT
    float attackRoundWeight = 0.1f;   // NPC_DEFAULT_ATTACK_ROUND_WEIGHT
    float attackBreakWeight = 0.1f;   // NPC_DEFAULT_ATTACK_BREAK_WEIGHT
    float defenceProbability = 0.05f; // NPC_DEFAULT_DEFENCE_PROBABILITY
    float blockWeight = 0.9f;         // NPC_DEFAULT_BLOCK_WEIGHT
    float parryWeight = 0.1f;         // NPC_DEFAULT_PARRY_WEIGHT
};

struct FightTuning
{
    float targetHpWeight = 0.1f;        // NPC_TARGET_HP_WEIGHT
    float targetHpBias = 0.05f;         // NPC_TARGET_HP_BIAS
    float targetFacingWeight = 0.5f;    // NPC_TARGET_FACING_WEIGHT
    float dangerAngleScale = 0.7f;      // NPC_DANGER_ANGLE_SCALE
    float decisionInterval = 0.2f;      // NPC_FIGHT_DECISION_INTERVAL
    float stopDist = 2.0f;              // NPC_FIGHT_STOP_DIST
    float goDist = 2.4f;                // NPC_FIGHT_GO_DIST
    float runDist = 4.0f;               // NPC_FIGHT_RUN_DIST
    int32_t roundAttackThreshold = 3;   // NPC_ROUND_ATTACK_THRESHOLD
    float fireDist = 25.0f;             // NPC_FIGHT_FIRE_DIST
    float fireForwardAlignment = 0.65f; // NPC_FIRE_FORWARD_ALIGNMENT
    float closeFireSkill = 0.6f;        // NPC_CLOSE_FIRE_SKILL
    float fireCooldown = 1.5f;          // NPC_FIGHT_FIRE_COOLDOWN
};

struct DefenceTuning
{
    float recoilRearHalfAngle = 45.0f; // NPC_RECOIL_REAR_HALF_ANGLE
    float recoilProbeDistance = 2.0f;  // NPC_RECOIL_PROBE_DISTANCE
    // sqrt(1.8): the legacy engine compares the squared clearance with 1.8
    float recoilMinClearDistance = 1.3416408f; // NPC_RECOIL_MIN_CLEAR_DISTANCE
    float breakRecognitionFactor = 0.9f;       // NPC_BREAK_RECOGNITION_FACTOR
    float breakDodgeBase = 0.4f;               // NPC_BREAK_DODGE_BASE
    float breakDodgePerEnemy = 0.1f;           // NPC_BREAK_DODGE_PER_ENEMY
    float breakDodgeSkillWeight = 0.1f;        // NPC_BREAK_DODGE_SKILL_WEIGHT
    float recoilAttackerWeight = 0.1f;         // NPC_RECOIL_ATTACKER_WEIGHT
    float recoilSkillBias = 0.3f;              // NPC_RECOIL_SKILL_BIAS
    float recoilMaxProbability = 0.9f;         // NPC_RECOIL_MAX_PROBABILITY
    float blockMinBase = 0.8f;                 // NPC_BLOCK_MIN_BASE
    float blockMinSkillWeight = 0.8f;          // NPC_BLOCK_MIN_SKILL_WEIGHT
    float blockMaxBase = 0.25f;                // NPC_BLOCK_MAX_BASE
    float blockMaxSkillWeight = 2.5f;          // NPC_BLOCK_MAX_SKILL_WEIGHT
};

struct SprintTuning
{
    float startDist = 10.0f;  // NPC_SPRINT_START_DIST
    float stopDist = 6.0f;    // NPC_SPRINT_STOP_DIST
    float startEnergy = 6.0f; // NPC_SPRINT_START_ENERGY
    float stopEnergy = 3.0f;  // NPC_SPRINT_STOP_ENERGY
};

struct OfficerTuning
{
    float blockThreatDistance = 3.0f;   // NPC_OFFICER_BLOCK_THREAT_DISTANCE
    float blockFacingInterval = 0.2f;   // NPC_OFFICER_BLOCK_FACING_INTERVAL
    float blockFacingTolerance = 10.0f; // NPC_OFFICER_BLOCK_FACING_TOLERANCE
};

struct TacticalTuning
{
    float repathDistanceSquared = 1.0f;      // NPC_TACTICAL_REPATH_DISTANCE_SQUARED
    float zoneInnerMargin = 0.5f;            // NPC_TACTICAL_ZONE_INNER_MARGIN
    float targetCheckInterval = 0.2f;        // NPC_TACTICAL_TARGET_CHECK_INTERVAL
    float defaultZoneRadius = 7.0f;          // NPC_TACTICAL_DEFAULT_ZONE_RADIUS
    float defaultZoneHeight = 1.5f;          // NPC_TACTICAL_DEFAULT_ZONE_HEIGHT
    float moveRetryTime = 1.0f;              // NPC_TACTICAL_MOVE_RETRY_TIME
    float exitEnemyDistance = 4.8f;          // NPC_TACTICAL_EXIT_ENEMY_DISTANCE
    float exitCheckInterval = 0.5f;          // NPC_TACTICAL_EXIT_CHECK_INTERVAL
    int32_t exitClearChecks = 2;             // NPC_TACTICAL_EXIT_CLEAR_CHECKS
    int32_t exitDirections = 12;             // NPC_TACTICAL_EXIT_DIRECTIONS
    float exitDistance = 1.8f;               // NPC_TACTICAL_EXIT_DISTANCE
    float exitPatchWidth = 0.7f;             // NPC_TACTICAL_EXIT_PATCH_WIDTH
    float neighborQueryMargin = 1.0f;        // NPC_TACTICAL_NEIGHBOR_QUERY_MARGIN
    float escapeStartDistanceSquared = 1.0f; // NPC_TACTICAL_ESCAPE_START_DISTANCE_SQUARED
    float returnStopDistance = 0.6f;         // NPC_TACTICAL_RETURN_STOP_DISTANCE
    float zoneOuterMargin = 0.35f;           // NPC_TACTICAL_ZONE_OUTER_MARGIN
    float centerStopDistance = 0.8f;         // NPC_TACTICAL_CENTER_STOP_DISTANCE
    int32_t routeSearchNodes = 2048;         // NPC_TACTICAL_ROUTE_SEARCH_NODES
};

struct EscapeTuning
{
    float dodgeCooldown = 1.5f;         // NPC_ESCAPE_DODGE_COOLDOWN
    float dodgeClearance = 0.6f;        // NPC_ESCAPE_DODGE_CLEARANCE
    float dodgeProbeDistance = 2.5f;    // NPC_ESCAPE_DODGE_PROBE_DISTANCE
    float dodgePatchWidth = 0.5f;       // NPC_ESCAPE_DODGE_PATCH_WIDTH
    float threatClearance = 0.7f;       // NPC_ESCAPE_THREAT_CLEARANCE
    float breakUrgency = 6.0f;          // NPC_ESCAPE_BREAK_URGENCY
    float attackUrgency = 4.0f;         // NPC_ESCAPE_ATTACK_URGENCY
    float distanceScoreBias = 0.2f;     // NPC_ESCAPE_DISTANCE_SCORE_BIAS
    float progressDistance = 0.25f;     // NPC_ESCAPE_PROGRESS_DISTANCE
    float engageDistance = 3.0f;        // NPC_ESCAPE_ENGAGE_DISTANCE
    float strikeDistance = 2.8f;        // NPC_ESCAPE_STRIKE_DISTANCE
    float levelTolerance = 0.6f;        // NPC_ESCAPE_LEVEL_TOLERANCE
    float stepDistance = 1.8f;          // NPC_ESCAPE_STEP_DISTANCE
    float routeStopDistance = 0.8f;     // NPC_ESCAPE_ROUTE_STOP_DISTANCE
    float blockHoldTime = 0.3f;         // NPC_ESCAPE_BLOCK_HOLD_TIME
    int32_t routeMaxSteps = 128;        // NPC_ESCAPE_ROUTE_MAX_STEPS
    float separationScoreWeight = 2.0f; // NPC_ESCAPE_SEPARATION_SCORE_WEIGHT
    float threatCrossingPenalty = 6.0f; // NPC_ESCAPE_THREAT_CROSSING_PENALTY
    float threatScanInterval = 0.15f;   // NPC_ESCAPE_THREAT_SCAN_INTERVAL
    float planInterval = 0.6f;          // NPC_ESCAPE_PLAN_INTERVAL
    float stallTimeout = 1.2f;          // NPC_ESCAPE_STALL_TIMEOUT
    float threatDistance = 4.5f;        // NPC_ESCAPE_THREAT_DISTANCE
    float releaseDistance = 3.3f;       // NPC_ESCAPE_RELEASE_DISTANCE
    int32_t planDirections = 8;         // NPC_ESCAPE_PLAN_DIRECTIONS
    float stepStopDistance = 0.25f;     // NPC_ESCAPE_STEP_STOP_DISTANCE
    float goalScoreWeight = 0.5f;       // NPC_ESCAPE_GOAL_SCORE_WEIGHT
    float minExitDistance = 0.3f;       // NPC_ESCAPE_MIN_EXIT_DISTANCE
    float runReleaseDistance = 2.2f;    // NPC_ESCAPE_RUN_RELEASE_DISTANCE
    float forwardAlignment = 0.7f;      // NPC_ESCAPE_FORWARD_ALIGNMENT
};

struct MusketeerTuning
{
    float defaultDistance = 10.0f;        // NPC_MUSKETEER_DEFAULT_DISTANCE
    float retreatDestinationRatio = 0.8f; // NPC_MUSKETEER_RETREAT_DESTINATION_RATIO
    int32_t retreatSamples = 32;          // NPC_MUSKETEER_RETREAT_SAMPLES
    int32_t approachSamples = 9;          // NPC_MUSKETEER_APPROACH_SAMPLES
    float approachStopRatio = 0.7f;       // NPC_MUSKETEER_APPROACH_STOP_RATIO
    float moveRetryInterval = 1.0f;       // NPC_MUSKETEER_MOVE_RETRY_INTERVAL
    float retreatStartRatio = 0.6f;       // NPC_MUSKETEER_RETREAT_START_RATIO
    float positionCheckInterval = 6.0f;   // NPC_MUSKETEER_POSITION_CHECK_INTERVAL
    float approachStartRatio = 0.9f;      // NPC_MUSKETEER_APPROACH_START_RATIO
    float defenceBeforeDodgeTime = 2.0f;  // NPC_MUSKETEER_DEFENCE_BEFORE_DODGE_TIME
    float escapeStallTime = 0.8f;         // NPC_MUSKETEER_ESCAPE_STALL_TIME
    float threatPassDistance = 0.7f;      // NPC_MUSKETEER_THREAT_PASS_DISTANCE
    float routeCheckInterval = 0.5f;      // NPC_MUSKETEER_ROUTE_CHECK_INTERVAL
    int32_t positionSamples = 12;         // NPC_MUSKETEER_POSITION_SAMPLES
    float positionRadiusRatio = 0.65f;    // NPC_MUSKETEER_POSITION_RADIUS_RATIO
    float positionVisibilityBonus = 2.0f; // NPC_MUSKETEER_POSITION_VISIBILITY_BONUS
    float positionTravelPenalty = 0.25f;  // NPC_MUSKETEER_POSITION_TRAVEL_PENALTY
    float positionImprovement = 1.0f;     // NPC_MUSKETEER_POSITION_IMPROVEMENT
    float positionResumeDistance = 1.5f;  // NPC_MUSKETEER_POSITION_RESUME_DISTANCE
    float facingCheckInterval = 0.2f;     // NPC_MUSKETEER_FACING_CHECK_INTERVAL
    float meleeHpRatio = 0.2f;            // NPC_MUSKETEER_MELEE_HP_RATIO
    float meleeBreakEnergyRatio = 0.05f;  // NPC_MUSKETEER_MELEE_BREAK_ENERGY_RATIO
};

struct NpcTuning
{
    MovementTuning movement;
    CancelTuning cancel;
    DefaultsTuning defaults; // the fight probabilities when the scripts do not answer
    FightTuning fight;
    DefenceTuning defence;
    SprintTuning sprint;
    OfficerTuning officer;
    TacticalTuning tactical;
    EscapeTuning escape;
    MusketeerTuning musketeer;
    // The game ships the file: its fight model, which has no feint among the attacks an NPC chooses.
    bool fromGame = false;
};

struct NpcTuningLoad
{
    std::string error;                     // the file is refused: the values stay as they were
    std::vector<std::string_view> missing; // names the file leaves out: the defaults stay
    std::vector<std::string> unknown;      // names the engine does not read
};

// Applies the values of the file to `tuning`; a value out of its range or out of order with another refuses the file.
NpcTuningLoad ApplyNpcTuning(std::string_view json, NpcTuning &tuning);

} // namespace storm::location

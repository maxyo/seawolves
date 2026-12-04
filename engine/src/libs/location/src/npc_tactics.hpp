// The officer orders a game's scripts give through `chr_ai.tmpl.tacticalOrder` (guard a character, attack, hold a
// place): pure decisions over what the officer sees, applied by NPCharacter through its tasks. A game whose scripts
// never set the attribute never reaches this code.
#pragma once

#include "locomotion.hpp"
#include "npc_tuning.hpp"

#include <glm/vec3.hpp>

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace storm::location
{

// The order's string: "hold" and "guard" by name, anything else attacks.
enum class OfficerOrder
{
    hold,
    guard,
    attack
};

OfficerOrder ParseOfficerOrder(std::string_view order);

// Where a guard or hold order keeps the officer while there is a fight (in peace the zone is not asked). An attack
// order has none.
struct OrderZone
{
    glm::vec3 centre{};
    float radius = 0.0f;
    float height = 0.0f;
    bool active = false;
};

// Inside the zone on the plane (radius + margin) and on its level; an inactive zone holds everything.
bool InOrderZone(const OrderZone &zone, const glm::vec3 &position, float margin);

// An enemy the officer may choose: a living character of a hostile group in fight mode or allowed to fight unarmed.
struct TargetCandidate
{
    int64_t id = 0;
    glm::vec3 position{};
    bool attacksSelf = false;   // its fight is aimed at the officer
    bool attacksAnchor = false; // its fight is aimed at the guarded character
    bool anchorAttacks = false; // the guarded character's fight is aimed at it
};

// The officer's target between scans: kept while it is still a candidate inside the zone, a new scan when the
// interval runs out or the target is lost.
struct TargetMemory
{
    std::optional<int64_t> id;
    float untilScan = 0.0f;
};

// The index of the chosen candidate. A guard order prefers who attacks the officer, then who attacks the guarded
// character, then whom the guarded character fights; then the nearest, the previous target on a tie.
std::optional<size_t> ChooseOrderTarget(std::span<const TargetCandidate> candidates, const glm::vec3 &self,
                                        const OrderZone &zone, bool guard, TargetMemory &memory, float dltTime,
                                        const TacticalTuning &tuning);

// A musketeer's target is not bound to the zone: a scan chooses among the enemies its musket reaches (`reachable`: in
// fire range, first on the line of fire), in the same order; the target is kept between scans while it lives.
std::optional<size_t> ChooseMusketTarget(std::span<const TargetCandidate> candidates, const glm::vec3 &self,
                                         const std::function<bool(size_t)> &reachable, bool guard, TargetMemory &memory,
                                         float dltTime, const TacticalTuning &tuning);

// What the officer knows this frame.
struct OrderSituation
{
    OfficerOrder order = OfficerOrder::guard;
    bool combat = false; // the scripts' answer: a fight the officer takes part in
    glm::vec3 self{};
    std::optional<glm::vec3> anchor; // the guarded character, else the player
    glm::vec3 holdPoint{};           // the place of a hold order
    float radius = 0.0f;
    float height = 0.0f;
    bool hasTarget = false; // ChooseOrderTarget found one
};

// The officer's memory between frames.
struct OrderState
{
    bool combat = false;
    bool returning = false; // left the zone: goes back before fighting again
};

enum class OrderAction
{
    follow,       // follow the anchor
    fight,        // fight the chosen target
    moveToCentre, // run to the zone's centre
    stay
};

struct OrderDecision
{
    OrderAction action = OrderAction::stay;
    bool fightMode = false;
    std::string_view label; // for the debug view
};

OrderZone ZoneOf(const OrderSituation &situation);

OrderDecision DecideOrder(const OrderSituation &situation, OrderState &state, const TacticalTuning &tuning);

// Whether the move to the centre is issued again: not while a failed start waits out its retry time, and not while
// the running move already heads to within the repath distance of the centre.
bool NeedOrderMove(bool movingToPoint, const glm::vec3 &goal, const glm::vec3 &centre, float retryTimer,
                   const TacticalTuning &tuning);

// A run turns into a sprint for a character whose scripts allow it (chr_ai.type.can_sprint): beyond the start
// distance from its goal and, in fight mode, with the energy for it; back to a run near the goal or short of energy.
struct SprintSituation
{
    bool sprinting = false;
    bool able = false;            // may run at all: not swimming, running not forbidden
    bool free = false;            // no fight action and no interaction session: a sprint may start
    float distanceSquared = 0.0f; // to the goal of the run
    bool fightMode = false;
    float energyCost = -1.0f; // the scripts' answer; negative: none, no sprint in fight mode
    float energy = 0.0f;      // chr_ai.energy
};
bool DecideSprint(const SprintSituation &situation, const SprintTuning &tuning);

// The squared distance on the plane from `point` to the segment from `from` to `to`.
float SegmentDistanceSquared(const glm::vec3 &point, const glm::vec3 &from, const glm::vec3 &to);

// An ordered officer out of its zone, or far from its centre with no target, breaks away from the enemies aimed at it
// before it walks back: the escape of Caribbean Legend.
bool EscapeEligible(const OrderSituation &situation, const OrderState &state, const TacticalTuning &tuning);
// The exit probes run in the same frames, and while a missing exit is held.
bool ExitCheckEligible(const OrderSituation &situation, const OrderState &state, bool noExitHeld,
                       const TacticalTuning &tuning);

// An enemy whose fight or attack is aimed at the officer.
struct Threat
{
    enum class Strike : uint8_t
    {
        none,
        attack,     // an attack action at the officer
        breakAttack // a break attack at it
    };
    glm::vec3 position{};
    Strike strike = Strike::none;
};

struct ThreatScan
{
    std::optional<size_t> chosen; // the most pressing
    std::vector<size_t> near;     // within the threat distance and on the officer's level
    float nearestSquared = 0.0f;  // on the plane; the threat distance squared when none is near
};

// Nearer is more pressing, an attack within the strike distance more still (a break attack most).
ThreatScan ScanThreats(std::span<const Threat> threats, const glm::vec3 &self, float level, const EscapeTuning &tuning);

// A step of the escape away from the threats: one per planned direction round the officer's facing, scored by the way
// towards the goal, the distance it puts between the officer and each threat and a penalty for passing by one;
// best first.
struct EscapeStep
{
    glm::vec3 position{};
    float score = 0.0f;
};
std::vector<EscapeStep> EscapeSteps(const glm::vec3 &self, float facing, const glm::vec3 &goal,
                                    std::span<const glm::vec3> threats, const EscapeTuning &tuning);

// Whether a way through `points` from `from` keeps `clearance` from every threat on its level (a threat close behind
// the walker does not count); only its first `maxSteps` legs are looked at.
bool PathAvoidsThreats(const glm::vec3 &from, std::span<const glm::vec3> points, std::span<const glm::vec3> threats,
                       float clearance, float level, int32_t maxSteps);

// The escape's state between frames.
enum class EscapeMode : uint8_t
{
    none,
    run,        // runs along its waypoint
    turn,       // walks while it turns to the waypoint, a run follows
    holdGround, // fights the threat where it stands until the next plan
    dodge       // a dodge it asked for plays
};

struct EscapeState
{
    EscapeMode mode = EscapeMode::none;
    bool following = false; // the last plan went the way back to the centre (not a local step)
    float untilScan = 0.0f;
    float untilPlan = 0.0f;
    float dodgeCooldown = 0.0f;
    float untilIntent = 0.0f; // the next roll of the defence intent
    bool defenceIntent = false;
    float stall = 0.0f; // s moving less than the progress distance
    glm::vec3 progressFrom{};
    std::vector<glm::vec3> route; // the way round the threats back to the centre, when the direct one is cut
    size_t routeNext = 0;
    glm::vec3 routeGoal{};
    float untilRoute = 0.0f;
};

// The officer cannot step away from the enemies close round it: Caribbean Legend's exit probes, a ring of short steps
// of which none is open on the walking patch or each passes by an enemy. Held until enough probes in a row find one.
struct ExitCheck
{
    bool noExit = false;
    int32_t clearChecks = 0;
    float untilCheck = 0.0f;
};

// Whether one of the ring's steps from `self` is open; `reach` answers whether the walk from `self` ends there on the
// patch. No enemy: open.
bool HasLocalExit(const glm::vec3 &self, std::span<const glm::vec3> enemies, const TacticalTuning &tactical,
                  float threatClearance, const std::function<bool(const glm::vec3 &)> &reach);

// Advances the check; `probe` runs it when its interval is out. Answers whether the officer fights in place.
bool UpdateExitCheck(ExitCheck &check, float dltTime, const std::function<bool()> &probe, const TacticalTuning &tuning);

// The dodge Caribbean Legend picks when a threat is about to strike: of the backstep and the two sidesteps
// the character may play, the one whose landing passes `passes` and lies nearest to `towards`. The backstep is probed
// straight back, a sidestep at 90, 80, 100, 70 and 110 degrees from ahead to its side, `probeDistance` away.
struct DodgeChoice
{
    Dodge dodge = Dodge::none;
    glm::vec3 landing{};
};
DodgeChoice ChooseDodge(const glm::vec3 &self, float facing, const std::array<bool, 3> &available,
                        const glm::vec3 &towards, float probeDistance,
                        const std::function<bool(const glm::vec3 &landing)> &passes);

// Caribbean Legend's musketeer officer (its scripts' SetMusketer): fires from its place, keeps the enemies off, takes a
// firing position in its zone. `stand` answers the floor point where it may stand and walk to safely, or none.
using StandAt = std::function<std::optional<glm::vec3>(const glm::vec3 &)>;

// Where it backs off to when an enemy comes within the engage distance: of the samples on two rings (the retreat
// destination share of its musketeer distance, then one escape step), the one farthest from the nearest enemy and
// farther than it stands now; a tie goes to the shorter walk.
std::optional<glm::vec3> RetreatPosition(const glm::vec3 &self, std::span<const glm::vec3> enemies, float distance,
                                         const EscapeTuning &escape, const MusketeerTuning &tuning,
                                         const StandAt &stand);

// A firing position round the zone's centre: a target in sight scores the visibility bonus, the walk costs its
// penalty a metre; taken when it beats standing still by the improvement.
std::optional<glm::vec3> FiringPosition(const glm::vec3 &self, const OrderZone &zone, const MusketeerTuning &tuning,
                                        const StandAt &stand, const std::function<bool(const glm::vec3 &)> &seesTarget);

// The place an attacking musketeer closes in to, on the line from the enemy to it.
glm::vec3 ApproachPoint(const glm::vec3 &self, const glm::vec3 &enemy, float distance, const EscapeTuning &escape,
                        const MusketeerTuning &tuning);

// A lone enemy close in front, not attacking: a weak one gets an ordinary strike, an exhausted one a break attack.
enum class MusketMelee : uint8_t
{
    none,
    attack,
    breakAttack
};
MusketMelee ChooseMusketMelee(float enemyHpRatio, float enemyEnergyRatio, const MusketeerTuning &tuning);

} // namespace storm::location

#include "npc_tactics.hpp"

#include "string_compare.hpp"

#include <algorithm>
#include <cmath>

namespace storm::location
{
namespace
{
float PlaneDistanceSquared(const glm::vec3 &a, const glm::vec3 &b)
{
    const float dx = a.x - b.x;
    const float dz = a.z - b.z;
    return dx * dx + dz * dz;
}

float DistanceSquared(const glm::vec3 &a, const glm::vec3 &b)
{
    const float dy = a.y - b.y;
    return PlaneDistanceSquared(a, b) + dy * dy;
}

// Lower is chosen first.
int TargetPriority(const TargetCandidate &candidate, bool guard)
{
    if (!guard)
        return 3;
    if (candidate.attacksSelf)
        return 0;
    if (candidate.attacksAnchor)
        return 1;
    if (candidate.anchorAttacks)
        return 2;
    return 3;
}
} // namespace

OfficerOrder ParseOfficerOrder(std::string_view order)
{
    if (storm::iEquals(order, "hold"))
        return OfficerOrder::hold;
    if (storm::iEquals(order, "guard"))
        return OfficerOrder::guard;
    return OfficerOrder::attack;
}

bool InOrderZone(const OrderZone &zone, const glm::vec3 &position, float margin)
{
    if (!zone.active)
        return true;
    const float reach = zone.radius + margin;
    return std::fabs(position.y - zone.centre.y) <= zone.height &&
           PlaneDistanceSquared(position, zone.centre) <= reach * reach;
}

namespace
{
// `keep`: a remembered target is still taken between scans; `eligible`: a scan may choose it.
std::optional<size_t> ChooseTarget(std::span<const TargetCandidate> candidates, const glm::vec3 &self,
                                   const std::function<bool(size_t)> &keep, const std::function<bool(size_t)> &eligible,
                                   bool guard, TargetMemory &memory, float dltTime, const TacticalTuning &tuning)
{
    memory.untilScan -= dltTime;
    if (memory.untilScan > 0.0f)
    {
        if (!memory.id)
            return std::nullopt; // the last scan found no one: wait for the next
        for (size_t i = 0; i < candidates.size(); i++)
            if (candidates[i].id == *memory.id && keep(i))
                return i;
        // the target is gone or no longer kept: scan now
    }
    memory.untilScan = tuning.targetCheckInterval;
    std::optional<size_t> best;
    int bestPriority = 0;
    float bestDistance = 0.0f;
    for (size_t i = 0; i < candidates.size(); i++)
    {
        const TargetCandidate &candidate = candidates[i];
        if (!eligible(i))
            continue;
        const int priority = TargetPriority(candidate, guard);
        const float distance = DistanceSquared(candidate.position, self);
        if (!best || priority < bestPriority ||
            (priority == bestPriority &&
             (distance < bestDistance || (distance == bestDistance && memory.id == candidate.id))))
        {
            best = i;
            bestPriority = priority;
            bestDistance = distance;
        }
    }
    memory.id = best ? std::optional(candidates[*best].id) : std::nullopt;
    return best;
}
} // namespace

std::optional<size_t> ChooseOrderTarget(std::span<const TargetCandidate> candidates, const glm::vec3 &self,
                                        const OrderZone &zone, bool guard, TargetMemory &memory, float dltTime,
                                        const TacticalTuning &tuning)
{
    const auto inZone = [&](size_t i) { return InOrderZone(zone, candidates[i].position, 0.0f); };
    return ChooseTarget(candidates, self, inZone, inZone, guard, memory, dltTime, tuning);
}

std::optional<size_t> ChooseMusketTarget(std::span<const TargetCandidate> candidates, const glm::vec3 &self,
                                         const std::function<bool(size_t)> &reachable, bool guard, TargetMemory &memory,
                                         float dltTime, const TacticalTuning &tuning)
{
    return ChooseTarget(candidates, self, [](size_t) { return true; }, reachable, guard, memory, dltTime, tuning);
}

OrderZone ZoneOf(const OrderSituation &situation)
{
    OrderZone zone;
    if (situation.order == OfficerOrder::hold)
        zone.centre = situation.holdPoint;
    else
        zone.centre = situation.anchor.value_or(situation.self);
    zone.radius = situation.radius;
    zone.height = situation.height;
    zone.active = situation.order != OfficerOrder::attack;
    return zone;
}

OrderDecision DecideOrder(const OrderSituation &situation, OrderState &state, const TacticalTuning &tuning)
{
    if (situation.combat != state.combat)
    {
        state.combat = situation.combat;
        state.returning = false;
    }
    const bool hold = situation.order == OfficerOrder::hold;
    if (!situation.combat)
    {
        if (!hold && situation.anchor)
            return {OrderAction::follow, false, "peace: follow"};
        return {OrderAction::stay, false, hold ? "peace: hold" : "peace: follow"};
    }

    const OrderZone zone = ZoneOf(situation);
    // Hysteresis: the officer leaves beyond the outer margin and is back only within the inner one.
    if (zone.active && !InOrderZone(zone, situation.self, tuning.zoneOuterMargin))
        state.returning = true;
    if (state.returning && (!zone.active || InOrderZone(zone, situation.self, -tuning.zoneInnerMargin)))
        state.returning = false;

    if (situation.hasTarget && !state.returning)
        return {OrderAction::fight, true, zone.active ? "target in zone: fight" : "unrestricted attack"};
    const std::string_view label = state.returning ? "outside zone: return"
                                   : zone.active   ? "no target in zone: approach centre/follow"
                                                   : "unrestricted attack";
    if (!hold && !state.returning && situation.anchor)
        return {OrderAction::follow, true, label};
    const float stop = tuning.centerStopDistance;
    if (PlaneDistanceSquared(situation.self, zone.centre) > stop * stop ||
        std::fabs(situation.self.y - zone.centre.y) > zone.height)
        return {OrderAction::moveToCentre, true, label};
    return {OrderAction::stay, true, label};
}

bool NeedOrderMove(bool movingToPoint, const glm::vec3 &goal, const glm::vec3 &centre, float retryTimer,
                   const TacticalTuning &tuning)
{
    if (retryTimer > 0.0f)
        return false;
    return !movingToPoint || DistanceSquared(goal, centre) > tuning.repathDistanceSquared;
}

bool DecideSprint(const SprintSituation &s, const SprintTuning &t)
{
    if (!s.able)
        return false;
    if (!s.sprinting)
        return s.free && s.distanceSquared > t.startDist * t.startDist &&
               (!s.fightMode || (s.energyCost >= 0.0f && s.energyCost * t.startEnergy <= s.energy));
    if (s.distanceSquared < t.stopDist * t.stopDist)
        return false;
    return !s.fightMode || (s.energyCost >= 0.0f && s.energy > s.energyCost * t.stopEnergy);
}

float SegmentDistanceSquared(const glm::vec3 &point, const glm::vec3 &from, const glm::vec3 &to)
{
    const float sx = to.x - from.x;
    const float sz = to.z - from.z;
    const float px = point.x - from.x;
    const float pz = point.z - from.z;
    const float length = sx * sx + sz * sz;
    const float t = length <= 0.0001f ? 0.0f : std::clamp((px * sx + pz * sz) / length, 0.0f, 1.0f);
    const float dx = px - t * sx;
    const float dz = pz - t * sz;
    return dx * dx + dz * dz;
}

bool EscapeEligible(const OrderSituation &situation, const OrderState &state, const TacticalTuning &tuning)
{
    const OrderZone zone = ZoneOf(situation);
    if (!situation.combat || !zone.active || (situation.hasTarget && !state.returning))
        return false;
    return state.returning || DistanceSquared(situation.self, zone.centre) > tuning.escapeStartDistanceSquared;
}

bool ExitCheckEligible(const OrderSituation &situation, const OrderState &state, bool noExitHeld,
                       const TacticalTuning &tuning)
{
    const OrderZone zone = ZoneOf(situation);
    if (!situation.combat || !zone.active)
        return false;
    return state.returning || noExitHeld ||
           (!situation.hasTarget && DistanceSquared(situation.self, zone.centre) > tuning.escapeStartDistanceSquared);
}

ThreatScan ScanThreats(std::span<const Threat> threats, const glm::vec3 &self, float level, const EscapeTuning &t)
{
    ThreatScan scan;
    scan.nearestSquared = t.threatDistance * t.threatDistance;
    float best = -1.0f;
    for (size_t i = 0; i < threats.size(); i++)
    {
        const Threat &threat = threats[i];
        const float distance = PlaneDistanceSquared(threat.position, self);
        if (std::fabs(threat.position.y - self.y) > level || distance > t.threatDistance * t.threatDistance)
            continue;
        scan.near.push_back(i);
        scan.nearestSquared = std::min(scan.nearestSquared, distance);
        float urgency = 0.0f;
        if (threat.strike != Threat::Strike::none && distance < t.strikeDistance * t.strikeDistance)
            urgency = threat.strike == Threat::Strike::breakAttack ? t.breakUrgency : t.attackUrgency;
        const float score = 1.0f / (distance + t.distanceScoreBias) + urgency;
        if (score > best)
        {
            best = score;
            scan.chosen = i;
        }
    }
    return scan;
}

std::vector<EscapeStep> EscapeSteps(const glm::vec3 &self, float facing, const glm::vec3 &goal,
                                    std::span<const glm::vec3> threats, const EscapeTuning &t)
{
    std::vector<EscapeStep> steps;
    const float gx = goal.x - self.x;
    const float gz = goal.z - self.z;
    const float toGoal = std::sqrt(gx * gx + gz * gz);
    for (int32_t i = 0; i < t.planDirections; i++)
    {
        const float angle = facing + 6.2831855f / static_cast<float>(t.planDirections) * static_cast<float>(i);
        const glm::vec3 step(std::sin(angle) * t.stepDistance, 0.0f, std::cos(angle) * t.stepDistance);
        float score = toGoal > 0.01f ? (gx * step.x + gz * step.z) * t.goalScoreWeight / toGoal : 0.0f;
        for (const glm::vec3 &threat : threats)
        {
            const glm::vec3 rel(threat.x - self.x, 0.0f, threat.z - self.z);
            float term =
                (std::hypot(rel.x - step.x, rel.z - step.z) - std::hypot(rel.x, rel.z)) * t.separationScoreWeight;
            if (SegmentDistanceSquared(rel, {}, step) < t.threatClearance * t.threatClearance)
                term -= t.threatCrossingPenalty;
            score += term;
        }
        steps.push_back({self + step, score});
    }
    std::stable_sort(steps.begin(), steps.end(),
                     [](const EscapeStep &a, const EscapeStep &b) { return a.score > b.score; });
    return steps;
}

bool PathAvoidsThreats(const glm::vec3 &from, std::span<const glm::vec3> points, std::span<const glm::vec3> threats,
                       float clearance, float level, int32_t maxSteps)
{
    glm::vec3 a = from;
    for (size_t leg = 0; leg < points.size() && leg < static_cast<size_t>(maxSteps); leg++)
    {
        const glm::vec3 &b = points[leg];
        for (const glm::vec3 &threat : threats)
        {
            if (threat.y < std::min(a.y, b.y) - level || threat.y > std::max(a.y, b.y) + level)
                continue;
            const float rx = threat.x - a.x;
            const float rz = threat.z - a.z;
            const bool ahead = (b.x - a.x) * rx + (b.z - a.z) * rz > 0.0f;
            if ((rx * rx + rz * rz >= clearance * clearance || ahead) &&
                SegmentDistanceSquared(threat, a, b) < clearance * clearance)
                return false;
        }
        a = b;
    }
    return true;
}

bool HasLocalExit(const glm::vec3 &self, std::span<const glm::vec3> enemies, const TacticalTuning &tactical,
                  float threatClearance, const std::function<bool(const glm::vec3 &)> &reach)
{
    if (enemies.empty())
        return true;
    for (int32_t i = 0; i < tactical.exitDirections; i++)
    {
        const float angle = 6.2831855f * static_cast<float>(i) / static_cast<float>(tactical.exitDirections);
        const float sn = std::sin(angle);
        const float cs = std::cos(angle);
        const glm::vec3 end = self + glm::vec3(sn, 0.0f, cs) * tactical.exitDistance;
        bool blocked = false;
        for (const glm::vec3 &enemy : enemies)
            blocked = blocked || ((enemy.x - self.x) * sn + (enemy.z - self.z) * cs > 0.0f &&
                                  SegmentDistanceSquared(enemy, self, end) < threatClearance * threatClearance);
        if (blocked)
            continue;
        const glm::vec3 side = glm::vec3(-cs, 0.0f, sn) * (tactical.exitPatchWidth * 0.5f);
        if (reach(end) && (reach(end + side) || reach(end - side)))
            return true;
    }
    return false;
}

bool UpdateExitCheck(ExitCheck &check, float dltTime, const std::function<bool()> &probe, const TacticalTuning &tuning)
{
    check.untilCheck -= dltTime;
    if (check.untilCheck > 0.0f)
        return check.noExit;
    check.untilCheck = tuning.exitCheckInterval;
    if (!probe())
    {
        check.noExit = true;
        check.clearChecks = 0;
    }
    else if (!check.noExit || ++check.clearChecks >= tuning.exitClearChecks)
    {
        check.noExit = false;
        check.clearChecks = 0;
    }
    return check.noExit;
}

DodgeChoice ChooseDodge(const glm::vec3 &self, float facing, const std::array<bool, 3> &available,
                        const glm::vec3 &towards, float probeDistance,
                        const std::function<bool(const glm::vec3 &landing)> &passes)
{
    constexpr std::array<Dodge, 3> kinds = {Dodge::back, Dodge::left, Dodge::right};
    constexpr std::array<float, 5> sideAngles = {90.0f, 80.0f, 100.0f, 70.0f, 110.0f};
    const float sn = std::sin(facing);
    const float cs = std::cos(facing);
    DodgeChoice best;
    float bestDistance = 0.0f;
    for (size_t k = 0; k < kinds.size(); k++)
    {
        if (!available[k])
            continue;
        const float side = kinds[k] == Dodge::left ? -1.0f : 1.0f;
        const size_t tries = kinds[k] == Dodge::back ? 1 : sideAngles.size();
        for (size_t a = 0; a < tries; a++)
        {
            const float radians = sideAngles[a] * 0.017453292f;
            const float lx = kinds[k] == Dodge::back ? 0.0f : std::sin(radians) * side;
            const float lz = kinds[k] == Dodge::back ? -1.0f : std::cos(radians);
            const glm::vec3 landing = self + glm::vec3(cs * lx + sn * lz, 0.0f, cs * lz - sn * lx) * probeDistance;
            if (!passes(landing))
                continue;
            const float distance = DistanceSquared(landing, towards);
            if (best.dodge == Dodge::none || distance < bestDistance)
            {
                best = {kinds[k], landing};
                bestDistance = distance;
            }
            break;
        }
    }
    return best;
}

std::optional<glm::vec3> RetreatPosition(const glm::vec3 &self, std::span<const glm::vec3> enemies, float distance,
                                         const EscapeTuning &escape, const MusketeerTuning &t, const StandAt &stand)
{
    const auto nearest = [&](const glm::vec3 &p) {
        float best = -1.0f;
        for (const glm::vec3 &e : enemies)
        {
            const float d = PlaneDistanceSquared(p, e);
            if (best < 0.0f || d < best)
                best = d;
        }
        return best;
    };
    float bestRoom = nearest(self);
    float bestWalk = 0.0f;
    std::optional<glm::vec3> best;
    for (int ring = 0; ring < 2; ring++)
    {
        const float radius =
            ring == 0 ? std::max(t.retreatDestinationRatio * distance, escape.stepDistance) : escape.stepDistance;
        for (int32_t i = 0; i < t.retreatSamples; i++)
        {
            const float angle = 6.2831855f * static_cast<float>(i) / static_cast<float>(t.retreatSamples);
            const auto at = stand(self + glm::vec3(std::sin(angle), 0.0f, std::cos(angle)) * radius);
            if (!at)
                continue;
            const float room = nearest(*at);
            const float walk = DistanceSquared(*at, self);
            if (room > bestRoom || (best && room == bestRoom && walk < bestWalk))
            {
                best = at;
                bestRoom = room;
                bestWalk = walk;
            }
        }
    }
    return best;
}

std::optional<glm::vec3> FiringPosition(const glm::vec3 &self, const OrderZone &zone, const MusketeerTuning &t,
                                        const StandAt &stand, const std::function<bool(const glm::vec3 &)> &seesTarget)
{
    const float still = seesTarget(self) ? t.positionVisibilityBonus : 0.0f;
    std::optional<glm::vec3> best;
    float bestScore = 0.0f;
    const float radius = t.positionRadiusRatio * zone.radius;
    for (int32_t i = 0; i < t.positionSamples; i++)
    {
        const float angle = 6.2831855f * static_cast<float>(i) / static_cast<float>(t.positionSamples);
        const auto at = stand(zone.centre + glm::vec3(std::sin(angle), 0.0f, std::cos(angle)) * radius);
        if (!at)
            continue;
        const float score = (seesTarget(*at) ? t.positionVisibilityBonus : 0.0f) -
                            std::sqrt(DistanceSquared(*at, self)) * t.positionTravelPenalty;
        if (!best || score > bestScore)
        {
            best = at;
            bestScore = score;
        }
    }
    if (best && bestScore >= still + t.positionImprovement)
        return best;
    return std::nullopt;
}

glm::vec3 ApproachPoint(const glm::vec3 &self, const glm::vec3 &enemy, float distance, const EscapeTuning &escape,
                        const MusketeerTuning &t)
{
    glm::vec3 away = self - enemy;
    const float length = std::sqrt(away.x * away.x + away.y * away.y + away.z * away.z);
    away = length > 0.0f ? away / length : glm::vec3(0.0f, 0.0f, 1.0f);
    return enemy + away * (std::max(distance, escape.engageDistance) * t.approachStopRatio);
}

MusketMelee ChooseMusketMelee(float enemyHpRatio, float enemyEnergyRatio, const MusketeerTuning &t)
{
    if (enemyHpRatio > 0.0f && enemyHpRatio < t.meleeHpRatio)
        return MusketMelee::attack;
    if (enemyHpRatio > 0.0f && enemyEnergyRatio >= 0.0f && enemyEnergyRatio < t.meleeBreakEnergyRatio)
        return MusketMelee::breakAttack;
    return MusketMelee::none;
}

} // namespace storm::location

// The tactical layer (location/src/npc_tactics.hpp) over invented situations: officer orders, NPC sprint.
#include "npc_tactics.hpp"

#include <catch2/catch.hpp>

#include <vector>

using namespace storm::location;

namespace
{
const TacticalTuning tuning;

OrderSituation Guard(const glm::vec3 &self, const glm::vec3 &anchor, bool combat)
{
    OrderSituation s;
    s.order = OfficerOrder::guard;
    s.combat = combat;
    s.self = self;
    s.anchor = anchor;
    s.radius = 7.0f;
    s.height = 1.5f;
    return s;
}
} // namespace

TEST_CASE("an order is hold or guard by name, in any case; any other string attacks")
{
    CHECK(ParseOfficerOrder("hold") == OfficerOrder::hold);
    CHECK(ParseOfficerOrder("Hold") == OfficerOrder::hold);
    CHECK(ParseOfficerOrder("GUARD") == OfficerOrder::guard);
    CHECK(ParseOfficerOrder("attack") == OfficerOrder::attack);
    CHECK(ParseOfficerOrder("holdx") == OfficerOrder::attack);
}

TEST_CASE("in peace a guard or attack order follows the guarded character, a hold order stays, weapons away")
{
    OrderState state;
    auto s = Guard({0, 0, 0}, {5, 0, 0}, false);
    auto d = DecideOrder(s, state, tuning);
    CHECK(d.action == OrderAction::follow);
    CHECK_FALSE(d.fightMode);
    s.order = OfficerOrder::attack;
    CHECK(DecideOrder(s, state, tuning).action == OrderAction::follow);
    s.order = OfficerOrder::hold;
    s.holdPoint = {20, 0, 0}; // far from the hold place: it still stays in peace
    d = DecideOrder(s, state, tuning);
    CHECK(d.action == OrderAction::stay);
    CHECK_FALSE(d.fightMode);
    s.order = OfficerOrder::guard;
    s.anchor.reset();
    CHECK(DecideOrder(s, state, tuning).action == OrderAction::stay);
}

TEST_CASE("a guard order in a fight fights a target inside the zone and follows when there is none")
{
    OrderState state;
    auto s = Guard({1, 0, 0}, {0, 0, 0}, true);
    s.hasTarget = true;
    auto d = DecideOrder(s, state, tuning);
    CHECK(d.action == OrderAction::fight);
    CHECK(d.fightMode);
    s.hasTarget = false;
    d = DecideOrder(s, state, tuning);
    CHECK(d.action == OrderAction::follow);
    CHECK(d.fightMode);
}

TEST_CASE("an officer that left the zone returns before fighting, until it is back within the inner margin")
{
    OrderState state;
    auto s = Guard({7.3f, 0, 0}, {0, 0, 0}, true); // within radius + outer margin (7.35): still inside
    s.hasTarget = true;
    CHECK(DecideOrder(s, state, tuning).action == OrderAction::fight);
    s.self = {7.4f, 0, 0}; // beyond it
    auto d = DecideOrder(s, state, tuning);
    CHECK(d.action == OrderAction::moveToCentre);
    CHECK(state.returning);
    s.self = {6.6f, 0, 0}; // inside the radius but not yet within radius - inner margin (6.5)
    CHECK(DecideOrder(s, state, tuning).action == OrderAction::moveToCentre);
    s.self = {6.5f, 0, 0};
    CHECK(DecideOrder(s, state, tuning).action == OrderAction::fight);
    CHECK_FALSE(state.returning);
    s.self = {0, 1.6f, 0}; // a floor above the centre is outside too
    CHECK(DecideOrder(s, state, tuning).action == OrderAction::moveToCentre);
}

TEST_CASE("the end of a fight forgets the return")
{
    OrderState state;
    auto s = Guard({9, 0, 0}, {0, 0, 0}, true);
    DecideOrder(s, state, tuning);
    CHECK(state.returning);
    s.combat = false;
    DecideOrder(s, state, tuning);
    CHECK_FALSE(state.returning);
}

TEST_CASE("an attack order has no zone: it fights wherever the target is")
{
    OrderState state;
    auto s = Guard({30, 0, 0}, {0, 0, 0}, true);
    s.order = OfficerOrder::attack;
    s.hasTarget = true;
    auto d = DecideOrder(s, state, tuning);
    CHECK(d.action == OrderAction::fight);
    CHECK_FALSE(state.returning);
    CHECK_FALSE(ZoneOf(s).active);
}

TEST_CASE("a hold order in a fight without a target goes to its place and stands there")
{
    OrderState state;
    OrderSituation s;
    s.order = OfficerOrder::hold;
    s.combat = true;
    s.anchor = glm::vec3(50, 0, 0); // the guarded character does not move the hold place
    s.holdPoint = {10, 0, 10};
    s.radius = 7.0f;
    s.height = 1.5f;
    s.self = {11, 0, 10}; // 1 m away: farther than the centre stop distance
    CHECK(DecideOrder(s, state, tuning).action == OrderAction::moveToCentre);
    s.self = {10.7f, 0, 10};
    CHECK(DecideOrder(s, state, tuning).action == OrderAction::stay);
    CHECK(ZoneOf(s).centre == glm::vec3(10, 0, 10));
}

TEST_CASE("the move to the centre is issued again only when it is not already heading there and may retry")
{
    const glm::vec3 centre(0, 0, 0);
    CHECK(NeedOrderMove(false, {}, centre, 0.0f, tuning));
    CHECK_FALSE(NeedOrderMove(false, {}, centre, 0.5f, tuning)); // a failed start waits
    CHECK_FALSE(NeedOrderMove(true, {0.9f, 0, 0}, centre, 0.0f, tuning));
    CHECK(NeedOrderMove(true, {1.1f, 0, 0}, centre, 0.0f, tuning)); // the centre moved: a new path
}

TEST_CASE("a guard order chooses who attacks the officer, then the guarded character, then whom it fights")
{
    OrderZone zone{{0, 0, 0}, 7.0f, 1.5f, true};
    std::vector<TargetCandidate> c(4);
    c[0] = {1, {1, 0, 0}};
    c[1] = {2, {3, 0, 0}, false, false, true};
    c[2] = {3, {4, 0, 0}, false, true, false};
    c[3] = {4, {5, 0, 0}, true, false, false};
    TargetMemory memory;
    CHECK(ChooseOrderTarget(c, {}, zone, true, memory, 0.0f, tuning) == 3);
    c[3].attacksSelf = false;
    memory = {};
    CHECK(ChooseOrderTarget(c, {}, zone, true, memory, 0.0f, tuning) == 2);
    c[2].attacksAnchor = false;
    memory = {};
    CHECK(ChooseOrderTarget(c, {}, zone, true, memory, 0.0f, tuning) == 1);
    memory = {};
    CHECK(ChooseOrderTarget(c, {}, zone, false, memory, 0.0f, tuning) == 0); // other orders: the nearest
}

TEST_CASE("only enemies inside an active zone are chosen")
{
    OrderZone zone{{0, 0, 0}, 7.0f, 1.5f, true};
    std::vector<TargetCandidate> c = {{1, {8, 0, 0}, true}, {2, {0, 2, 0}, true}};
    TargetMemory memory;
    CHECK_FALSE(ChooseOrderTarget(c, {}, zone, true, memory, 0.0f, tuning));
    zone.active = false;
    memory = {};
    CHECK(ChooseOrderTarget(c, {}, zone, true, memory, 0.0f, tuning) == 1);
}

TEST_CASE("a musketeer chooses among the enemies its musket reaches, in or out of the zone")
{
    std::vector<TargetCandidate> c = {{1, {3, 0, 0}}, {2, {15, 0, 0}, true}, {3, {9, 0, 0}}};
    std::vector<bool> reach = {false, true, true};
    const auto reachable = [&](size_t i) { return reach[i]; };
    TargetMemory memory;
    // The nearest is not on the line of fire; the one aiming at the musketeer goes first, far out of a 7 m zone
    CHECK(ChooseMusketTarget(c, {}, reachable, true, memory, 0.0f, tuning) == 1);
    // Out of reach between scans it stays the target; the next scan drops it
    reach[1] = false;
    CHECK(ChooseMusketTarget(c, {}, reachable, true, memory, 0.1f, tuning) == 1);
    CHECK(ChooseMusketTarget(c, {}, reachable, true, memory, 0.15f, tuning) == 2);
    reach = {false, false, false};
    memory = {};
    CHECK_FALSE(ChooseMusketTarget(c, {}, reachable, true, memory, 0.0f, tuning));
}

TEST_CASE("the target is kept between scans while it stays in the zone; a lost target is replaced at once")
{
    OrderZone zone{{0, 0, 0}, 7.0f, 1.5f, true};
    std::vector<TargetCandidate> c = {{1, {3, 0, 0}}, {2, {5, 0, 0}}};
    TargetMemory memory;
    CHECK(ChooseOrderTarget(c, {}, zone, true, memory, 0.0f, tuning) == 0);
    c[1].position = {1, 0, 0}; // now nearer, but the scan interval has not run out
    CHECK(ChooseOrderTarget(c, {}, zone, true, memory, 0.1f, tuning) == 0);
    CHECK(ChooseOrderTarget(c, {}, zone, true, memory, 0.15f, tuning) == 1); // the next scan
    c[1].position = {8, 0, 0}; // the target left the zone: replaced before the interval runs out
    CHECK(ChooseOrderTarget(c, {}, zone, true, memory, 0.0f, tuning) == 0);
    c.erase(c.begin() + 1); // the target died
    memory.id = 2;
    CHECK(ChooseOrderTarget(c, {}, zone, true, memory, 0.0f, tuning) == 0);
}

TEST_CASE("between two equally good enemies the previous target stays")
{
    OrderZone zone{{0, 0, 0}, 7.0f, 1.5f, true};
    std::vector<TargetCandidate> c = {{1, {3, 0, 0}}, {2, {-3, 0, 0}}};
    TargetMemory memory{2, 0.0f};
    CHECK(ChooseOrderTarget(c, {}, zone, true, memory, 0.0f, tuning) == 1);
}

TEST_CASE("after a scan that found no one the next scan waits for the interval")
{
    OrderZone zone{{0, 0, 0}, 7.0f, 1.5f, true};
    std::vector<TargetCandidate> none;
    TargetMemory memory;
    CHECK_FALSE(ChooseOrderTarget(none, {}, zone, true, memory, 0.0f, tuning));
    std::vector<TargetCandidate> c = {{1, {3, 0, 0}}};
    CHECK_FALSE(ChooseOrderTarget(c, {}, zone, true, memory, 0.1f, tuning));
    CHECK(ChooseOrderTarget(c, {}, zone, true, memory, 0.11f, tuning) == 0);
}

TEST_CASE("an NPC sprints far from its goal and runs again near it or short of energy in a fight")
{
    SprintTuning t;
    t.startDist = 8.0f;
    t.stopDist = 4.0f;
    t.startEnergy = 5.0f;
    t.stopEnergy = 2.0f;
    SprintSituation s;
    s.able = true;
    s.free = true;
    s.distanceSquared = 8.1f * 8.1f;
    CHECK(DecideSprint(s, t));
    s.distanceSquared = 7.9f * 7.9f;
    CHECK_FALSE(DecideSprint(s, t)); // not yet
    s.sprinting = true;
    CHECK(DecideSprint(s, t)); // keeps sprinting down to the stop distance
    s.distanceSquared = 3.9f * 3.9f;
    CHECK_FALSE(DecideSprint(s, t));
    s.distanceSquared = 9.0f * 9.0f;
    s.able = false;
    CHECK_FALSE(DecideSprint(s, t)); // swimming or running forbidden ends it
    s.able = true;
    s.free = false;
    CHECK(DecideSprint(s, t)); // a fight action only keeps one from starting
    s.sprinting = false;
    CHECK_FALSE(DecideSprint(s, t));

    // In fight mode it needs the energy for it, and none without a cost from the scripts.
    s.free = true;
    s.fightMode = true;
    s.energyCost = 2.0f;
    s.energy = 10.0f;
    CHECK(DecideSprint(s, t));
    s.energy = 9.9f;
    CHECK_FALSE(DecideSprint(s, t));
    s.sprinting = true;
    CHECK(DecideSprint(s, t));
    s.energy = 4.0f;
    CHECK_FALSE(DecideSprint(s, t));
    s.energy = 100.0f;
    s.energyCost = -1.0f;
    CHECK_FALSE(DecideSprint(s, t));
    s.sprinting = false;
    CHECK_FALSE(DecideSprint(s, t));
    s.fightMode = false;
    CHECK(DecideSprint(s, t)); // out of a fight the energy is not asked
}

TEST_CASE("the most pressing threat is the nearest, unless another strikes within reach; a break strike most")
{
    const EscapeTuning t;
    std::vector<Threat> threats = {{{1.0f, 0, 0}, Threat::Strike::none}, {{0, 0, 2.0f}, Threat::Strike::attack}};
    ThreatScan scan = ScanThreats(threats, {0, 0, 0}, 1.5f, t);
    CHECK(scan.chosen == 1u);
    CHECK(scan.nearestSquared == Approx(1.0f));
    threats.push_back({{-1.5f, 0, 0}, Threat::Strike::breakAttack});
    CHECK(ScanThreats(threats, {0, 0, 0}, 1.5f, t).chosen == 2u);
    // beyond the strike distance an attack adds nothing; off the level or beyond the threat distance: no threat
    threats = {{{0, 0, 2.9f}, Threat::Strike::breakAttack},
               {{2.5f, 0, 0}, Threat::Strike::none},
               {{0.5f, 2.0f, 0}, Threat::Strike::attack},
               {{5.0f, 0, 0}, Threat::Strike::attack}};
    scan = ScanThreats(threats, {0, 0, 0}, 1.5f, t);
    CHECK(scan.chosen == 1u);
    CHECK(scan.near.size() == 2u);
}

TEST_CASE("an escape step away from the threats is preferred to one passing by a threat towards the goal")
{
    const EscapeTuning t;
    // facing +z; threat 1 m ahead, the goal straight ahead beyond it
    const std::vector<glm::vec3> threats = {{0, 0, 1.0f}};
    const auto steps = EscapeSteps({0, 0, 0}, 0.0f, {0, 0, 10.0f}, threats, t);
    REQUIRE(steps.size() == static_cast<size_t>(t.planDirections));
    CHECK(steps.front().position.z < 0.0f); // best: away
    CHECK(steps.back().position.z > 1.0f);  // worst: through the threat
    CHECK(steps.front().score >= steps.back().score);
}

TEST_CASE("a missing local exit holds until enough probes in a row find one")
{
    TacticalTuning t;
    t.exitClearChecks = 2;
    ExitCheck check;
    bool open = false;
    const auto probe = [&] { return open; };
    CHECK(UpdateExitCheck(check, 0.0f, probe, t));
    open = true;
    CHECK(UpdateExitCheck(check, 0.1f, probe, t));                // interval not out: no probe
    CHECK(UpdateExitCheck(check, t.exitCheckInterval, probe, t)); // one clear probe of two
    CHECK_FALSE(UpdateExitCheck(check, t.exitCheckInterval, probe, t));
}

TEST_CASE("exit probes: enemies on every side close the ring, an open side lets the officer out")
{
    const TacticalTuning t;
    const auto anywhere = [](const glm::vec3 &) { return true; };
    std::vector<glm::vec3> ring;
    for (int i = 0; i < 8; i++)
        ring.push_back({std::sin(i * 0.785398f) * 1.0f, 0, std::cos(i * 0.785398f) * 1.0f});
    CHECK_FALSE(HasLocalExit({0, 0, 0}, ring, t, 0.7f, anywhere));
    ring.resize(1);
    CHECK(HasLocalExit({0, 0, 0}, ring, t, 0.7f, anywhere));
    CHECK_FALSE(HasLocalExit({0, 0, 0}, ring, t, 0.7f, [](const glm::vec3 &) { return false; }));
}

TEST_CASE("the dodge lands nearest the way back; the right of a character facing +z is +x")
{
    const std::array<bool, 3> all = {true, true, true};
    const auto any = [](const glm::vec3 &) { return true; };
    // facing +z: the game's right is (cos 0, -sin 0) = +x
    CHECK(ChooseDodge({0, 0, 0}, 0.0f, all, {5, 0, 0}, 1.5f, any).dodge == Dodge::right);
    CHECK(ChooseDodge({0, 0, 0}, 0.0f, all, {-5, 0, 0}, 1.5f, any).dodge == Dodge::left);
    CHECK(ChooseDodge({0, 0, 0}, 0.0f, all, {0, 0, -5}, 1.5f, any).dodge == Dodge::back);
    const auto choice = ChooseDodge({0, 0, 0}, 0.0f, {false, true, true}, {0, 0, -5}, 1.5f,
                                    [](const glm::vec3 &p) { return p.x > 0.0f; });
    CHECK(choice.dodge == Dodge::right);
    CHECK(choice.landing.z < 0.0f); // the sidestep tried furthest back that passes
}

TEST_CASE("a pressed musketeer backs off to the sample farthest from the nearest enemy, never nearer than now")
{
    const EscapeTuning escape;
    const MusketeerTuning t;
    const std::vector<glm::vec3> enemies = {{1.0f, 0, 0}};
    const StandAt anywhere = [](const glm::vec3 &p) { return std::optional<glm::vec3>(p); };
    const auto at = RetreatPosition({0, 0, 0}, enemies, 10.0f, escape, t, anywhere);
    REQUIRE(at);
    CHECK(at->x < -7.0f); // the far ring, straight away from the enemy
    // only places nearer the enemy than it stands: it stays
    const StandAt towards = [](const glm::vec3 &p) {
        return p.x > 0.5f ? std::optional<glm::vec3>(glm::vec3(0.9f, 0, 0)) : std::nullopt;
    };
    CHECK_FALSE(RetreatPosition({0, 0, 0}, enemies, 10.0f, escape, t, towards));
}

TEST_CASE("a firing position is taken only when its sight of a target beats standing still by the improvement")
{
    const MusketeerTuning t;
    OrderZone zone{{0, 0, 0}, 7.0f, 1.5f, true};
    const StandAt anywhere = [](const glm::vec3 &p) { return std::optional<glm::vec3>(p); };
    const auto seesFromEast = [](const glm::vec3 &p) { return p.x > 4.0f; };
    const auto at = FiringPosition({3, 0, 0}, zone, t, anywhere, seesFromEast);
    REQUIRE(at);
    CHECK(at->x > 4.0f);
    // the walk from the centre (4.55 m) costs more than the sight is worth over the improvement
    CHECK_FALSE(FiringPosition({0, 0, 0}, zone, t, anywhere, seesFromEast));
    CHECK_FALSE(FiringPosition({3, 0, 0}, zone, t, anywhere, [](const glm::vec3 &) { return true; }));
}

TEST_CASE("a musketeer strikes a weak enemy, breaks an exhausted one, leaves a fresh one")
{
    const MusketeerTuning t;
    CHECK(ChooseMusketMelee(0.1f, 1.0f, t) == MusketMelee::attack);
    CHECK(ChooseMusketMelee(0.9f, 0.01f, t) == MusketMelee::breakAttack);
    CHECK(ChooseMusketMelee(0.9f, 0.9f, t) == MusketMelee::none);
}

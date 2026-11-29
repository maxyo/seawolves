// The land fight (location/src/fight_rules.hpp) with fixed script answers of either game: how it reads the answers,
// the layout of the events it reports in each game, and the NPC attack cancel.
#include "fight_rules.hpp"
#include "hit_stun.hpp"

#include "istring.hpp"

#include <catch2/catch.hpp>

#include <algorithm>
#include <cmath>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

using namespace storm::location;

namespace
{
// Script answers by event name; records every event asked.
struct Scripts
{
    std::map<std::string, float> floats;
    std::map<std::string, int32_t> ints;
    std::vector<std::string> asked;

    AskFloat Float()
    {
        return [this](const char *event) -> std::optional<float> {
            asked.emplace_back(event);
            const auto found = floats.find(event);
            return found == floats.end() ? std::nullopt : std::optional(found->second);
        };
    }
    AskInt Int()
    {
        return [this](const char *event) -> std::optional<int32_t> {
            asked.emplace_back(event);
            const auto found = ints.find(event);
            return found == ints.end() ? std::nullopt : std::optional(found->second);
        };
    }
    bool Asked(const std::string &event) const
    {
        return std::find(asked.begin(), asked.end(), event) != asked.end();
    }
};

const FightRules &rules = fightRules();
} // namespace

TEST_CASE("NPC parameters with To Each His Own's answers: feints, the stun and activities above 1 are kept")
{
    Scripts scripts;
    scripts.floats = {{"NPC_Event_GetAttackWeightFast", 1.0f},  {"NPC_Event_GetAttackWeightForce", 1.0f},
                      {"NPC_Event_GetAttackWeightRound", 1.0f}, {"NPC_Event_GetAttackWeightBreak", 1.0f},
                      {"NPC_Event_GetAttackWeightFeint", 4.0f}, {"NPC_Event_GetAttackActive", 1.1f}};
    scripts.ints = {{"NPC_Event_StunChance", 30}};
    const float teho = landFacts(storm::GameProfile::Legacy).npcActivityMax;
    const auto p = rules.ReadNpcParams(scripts.Float(), scripts.Int(), NpcTuning{}, teho);
    CHECK(p.weightFeint == Approx(0.5f));
    CHECK(p.weightFast == Approx(0.125f));
    CHECK(p.attackActive == Approx(1.1f));
    scripts.floats["NPC_Event_GetAttackActive"] = -0.5f;
    CHECK(rules.ReadNpcParams(scripts.Float(), scripts.Int(), NpcTuning{}, teho).attackActive == 0.0f);
    CHECK(p.stunChance == std::optional<int32_t>(30));
    CHECK_FALSE(p.cancel.enabled); // no handler: no cancels
    const std::vector<std::string> first = {"NPC_Event_GetAttackActive",
                                            "NPC_Event_GetAttackWeightFast",
                                            "NPC_Event_GetAttackWeightForce",
                                            "NPC_Event_GetAttackWeightRound",
                                            "NPC_Event_GetAttackWeightBreak",
                                            "NPC_Event_GetAttackWeightFeint",
                                            "NPC_Event_GetDefenceActive",
                                            "NPC_Event_GetDefenceWeightBlock",
                                            "NPC_Event_GetDefenceWeightParry",
                                            "NPC_Event_EnableRecoil",
                                            "NPC_Event_GetFireActive",
                                            "NPC_Event_EnableFire",
                                            "NPC_Event_StunChance"};
    CHECK(std::vector<std::string>(scripts.asked.begin(), scripts.asked.begin() + first.size()) == first);
}

TEST_CASE("NPC parameters with Caribbean Legend's answers: no feints, cancels with sane reaction ranges")
{
    Scripts scripts;
    scripts.floats = {{"NPC_Event_GetAttackWeightFeint", 10.0f},     {"NPC_Event_GetAttackWeightFast", 3.0f},
                      {"NPC_Event_GetAttackWeightForce", 1.0f},      {"NPC_Event_GetAttackWeightRound", 0.0f},
                      {"NPC_Event_GetAttackWeightBreak", 0.0f},      {"NPC_Event_GetCancelDistProb", 0.3f},
                      {"NPC_Event_GetCancelDistReactionMin", -1.0f}, {"NPC_Event_GetCancelDistReactionMax", -2.0f},
                      {"NPC_Event_GetCancelParryReactionMin", 0.5f}, {"NPC_Event_GetCancelParryReactionMax", 0.2f}};
    scripts.ints = {{"NPC_Event_EnableCancel", 1}};
    scripts.ints["NPC_Event_StunChance"] = 30;
    scripts.floats["NPC_Event_GetSprintEnergyCost"] = 1.5f;
    NpcTuning tuning;
    tuning.fromGame = true; // its fight model: no feints, no stun, though its scripts still answer the asks
    tuning.cancel.parryRefresh = 7.0f;
    scripts.floats["NPC_Event_GetAttackActive"] = 1.1f;
    const auto p = rules.ReadNpcParams(scripts.Float(), scripts.Int(), tuning,
                                       landFacts(storm::GameProfile::CaribbeanLegend).npcActivityMax);
    CHECK(p.attackActive == 1.0f);
    CHECK(p.weightFast == Approx(0.75f));
    CHECK(p.weightFeint == 0.0f);
    CHECK_FALSE(p.stunChance);
    CHECK(p.sprintEnergyCost == 1.5f);
    CHECK(std::ranges::find(scripts.asked, "NPC_Event_GetAttackWeightFeint") == scripts.asked.end());
    CHECK(p.cancel.enabled);
    CHECK(p.cancel.distProb == Approx(0.3f));
    CHECK(p.cancel.distReactionMin == 0.0f);
    CHECK(p.cancel.distReactionMax == 0.0f);
    CHECK(p.cancel.parryReactionMax == Approx(0.5f));
    CHECK(p.cancel.parryRefresh == 7.0f); // unanswered: the tuning file's default
    Scripts energy;
    CHECK(rules.ActionEnergy(energy.Float()) == Approx(0.1f));
    energy.floats = {{"NPC_Event_GetActionEnergy", 0.4f}};
    CHECK(rules.ActionEnergy(energy.Float()) == Approx(0.4f));
}

TEST_CASE("reach, special strikes and the shot's push follow the answers; no answer changes nothing")
{
    Scripts scripts;
    scripts.floats = {
        {"Event_GetAdditionalMeleeDist", 0.5f}, {"Event_GetAdditionalMeleeAng", 10.0f}, {"Event_GetFireRepulse", 7.0f}};
    scripts.ints = {{"Event_CheckBlockBypass", 1}, {"Event_CheckPowerBreak", 1}, {"Event_CheckPowerRound", 0}};
    const auto reach = rules.Reach({2.4f, 60.0f}, scripts.Float());
    CHECK(reach.distance == Approx(2.9f));
    CHECK(reach.angle == Approx(70.0f));
    CHECK(rules.Special("fast", true, scripts.Int(), scripts.Int()) == SpecialAttack::BlockBypass);
    CHECK(rules.Special("fast", false, scripts.Int(), scripts.Int()) == SpecialAttack::None);
    CHECK(rules.Special("round", true, scripts.Int(), scripts.Int()) == SpecialAttack::None);
    CHECK(rules.Special("break", false, scripts.Int(), scripts.Int()) == SpecialAttack::PowerBreak);
    CHECK(rules.FireRepulse(1.0f, scripts.Float()) == Approx(7.0f));
    CHECK(rules.FireRepulse(14.0f, scripts.Float()) == Approx(3.5f));
    CHECK(rules.FireRepulse(40.0f, scripts.Float()) == Approx(0.0f));

    Scripts quiet;
    const auto same = rules.Reach({2.4f, 60.0f}, quiet.Float());
    CHECK((same.distance == 2.4f && same.angle == 60.0f));
    CHECK(rules.Special("fast", true, quiet.Int(), quiet.Int()) == SpecialAttack::None);
    CHECK(rules.FireRepulse(1.0f, quiet.Float()) == 0.0f);
}

TEST_CASE("a block holds in front, breaks from behind, to a break attack or a bypass strike")
{
    Scripts none;
    CHECK_FALSE(rules.Block({false, false, 0.0f, false}, none.Float()).blocked);
    CHECK(none.asked.empty()); // the back angle is asked for a block only
    const auto front = rules.Block({true, false, 2.0f, false}, none.Float());
    CHECK((front.blocked && !front.blockBreaks)); // 150 degrees without an answer
    const auto behind = rules.Block({true, false, 2.7f, false}, none.Float());
    CHECK((!behind.blocked && behind.blockBreaks && behind.breakKind == BlockBreak::back));
    const auto broken = rules.Block({true, true, 0.0f, false}, none.Float());
    CHECK((broken.blockBreaks && broken.breakKind == BlockBreak::front));
    const auto bypassed = rules.Block({true, false, 0.5f, true}, none.Float());
    CHECK((!bypassed.blocked && bypassed.blockBreaks && bypassed.breakKind == BlockBreak::bypass));
    // from behind the back variant wins over the strike's own
    CHECK(rules.Block({true, true, 2.7f, true}, none.Float()).breakKind == BlockBreak::back);
    Scripts narrow;
    narrow.floats = {{"Event_GetBackBlockAngle", 1.0f}};
    CHECK(rules.Block({true, false, 1.5f, false}, narrow.Float()).blockBreaks);
}

TEST_CASE("the attack and fire events in each game's layout")
{
    const AttackReport report{7, 9, "force", true, false, std::chrono::milliseconds(1500), 0.25f};
    MESSAGE old;
    rules.ResetAttackEvent(old, LandEventLayout::Legacy, report);
    CHECK(old.GetFormat() == "iislll");
    old.EntityID();
    CHECK(old.EntityID() == 9);
    CHECK(old.String() == "force");
    CHECK(old.Long() == 1);
    CHECK(old.Long() == 0);
    CHECK(old.Long() == 1500);
    MESSAGE unblocked;
    rules.ResetAttackEvent(unblocked, LandEventLayout::Legacy,
                           {7, 9, "fast", false, true, std::chrono::milliseconds(300), 0.0f});
    unblocked.EntityID();
    unblocked.EntityID();
    unblocked.String();
    unblocked.Long();
    CHECK(unblocked.Long() == 1);
    CHECK(unblocked.Long() == -1);

    MESSAGE cl;
    rules.ResetAttackEvent(cl, LandEventLayout::CaribbeanLegend, report);
    CHECK(cl.GetFormat() == "iislffl");
    cl.EntityID();
    cl.EntityID();
    CHECK(cl.String() == "force");
    CHECK(cl.Long() == 1);
    CHECK(cl.Float() == Approx(1.5f));
    CHECK(cl.Float() == Approx(0.25f));
    CHECK(cl.Long() == 0);

    MESSAGE fire, clFire;
    rules.ResetFireEvent(fire, LandEventLayout::Legacy, {7, 9, 0.5f, true});
    CHECK(fire.GetFormat() == "iifl");
    rules.ResetFireEvent(clFire, LandEventLayout::CaribbeanLegend, {7, 9, 0.5f, true});
    CHECK(clFire.GetFormat() == "iiflfl");
    clFire.EntityID();
    clFire.EntityID();
    CHECK(clFire.Float() == 0.5f);
    CHECK(clFire.Long() == 1);
    CHECK(clFire.Float() < 0.0f); // not aimed
}

TEST_CASE("the tuning file sets the values it names, reports what it lacks, or is refused whole")
{
    NpcTuning tuning;
    auto load = ApplyNpcTuning(R"({"version": 1, "values": {"NPC_CANCEL_BLOCK_DURATION": 0.5, "OTHER": 1,
                                                          "NPC_TACTICAL_ZONE_INNER_MARGIN": 0.75,
                                                          "NPC_ROUND_ATTACK_THRESHOLD": 5}})",
                               tuning);
    CHECK(load.error.empty());
    CHECK(load.unknown == std::vector<std::string>{"OTHER"});
    CHECK(load.missing.size() == 123);
    CHECK(std::ranges::find(load.missing, "NPC_FIGHT_GO_DIST") != load.missing.end());
    CHECK(tuning.fromGame);
    CHECK(tuning.cancel.blockDuration == 0.5f);
    CHECK(tuning.tactical.zoneInnerMargin == 0.75f);
    CHECK(tuning.fight.roundAttackThreshold == 5);
    CHECK(tuning.cancel.targetDistance == 2.5f);

    const auto refused = [](const char *json) {
        NpcTuning t;
        const auto result = ApplyNpcTuning(json, t);
        CHECK(t.fromGame == result.error.empty());
        if (!result.error.empty())
            CHECK(t.cancel.blockDuration == 0.2f); // nothing applied
        return !result.error.empty();
    };
    CHECK(refused(R"({"version": 2, "values": {"NPC_CANCEL_BLOCK_DURATION": 0.9}})"));
    CHECK(refused(R"({"version": 1, "values": {"NPC_CANCEL_BLOCK_DURATION": 0.9, "NPC_FIGHT_GO_DIST": "x"}})"));
    CHECK(refused("{"));
    // out of range: negative, zero where above zero is asked, a fraction for a count, below a count's minimum
    CHECK(refused(R"({"version": 1, "values": {"NPC_CANCEL_BLOCK_DURATION": 0.9, "NPC_FIGHT_FIRE_DIST": -1}})"));
    CHECK(refused(R"({"version": 1, "values": {"NPC_CANCEL_BLOCK_DURATION": 0.9, "NPC_STOP_DIST_NPC": 0}})"));
    CHECK(
        refused(R"({"version": 1, "values": {"NPC_CANCEL_BLOCK_DURATION": 0.9, "NPC_ESCAPE_PLAN_DIRECTIONS": 8.5}})"));
    CHECK(
        refused(R"({"version": 1, "values": {"NPC_CANCEL_BLOCK_DURATION": 0.9, "NPC_MUSKETEER_RETREAT_SAMPLES": 1}})"));
    CHECK(refused(
        R"({"version": 1, "values": {"NPC_CANCEL_BLOCK_DURATION": 0.9, "NPC_MUSKETEER_MELEE_HP_RATIO": 1.5}})"));
    CHECK_FALSE(refused(R"({"version": 1, "values": {"NPC_STOP_GOTODIST": 0, "NPC_MUSKETEER_MELEE_HP_RATIO": 1}})"));
    // out of order: stop beyond go (strict), and equal where strict; equal where not strict is accepted
    CHECK(refused(R"({"version": 1, "values": {"NPC_FIGHT_STOP_DIST": 3, "NPC_FIGHT_GO_DIST": 2.4}})"));
    CHECK(refused(R"({"version": 1, "values": {"NPC_WALK_DIST_NPC": 10}})"));
    CHECK_FALSE(refused(R"({"version": 1, "values": {"NPC_SPRINT_STOP_DIST": 10}})"));
}

TEST_CASE("an NPC whose scripts do not answer takes the tuning's default probabilities")
{
    Scripts scripts;
    NpcTuning tuning;
    tuning.defaults.attackProbability = 0.3f;
    tuning.defaults.defenceProbability = 0.6f;
    tuning.defaults.attackFastWeight = 3.0f;
    tuning.defaults.attackForceWeight = 1.0f;
    tuning.defaults.attackRoundWeight = 0.0f;
    tuning.defaults.attackBreakWeight = 0.0f;
    tuning.defaults.blockWeight = 1.0f;
    tuning.defaults.parryWeight = 1.0f;
    const auto p = rules.ReadNpcParams(scripts.Float(), scripts.Int(), tuning, 1.0f);
    CHECK(p.attackActive == Approx(0.3f));
    CHECK(p.defenceActive == Approx(0.6f));
    CHECK(p.weightFast == Approx(0.75f));
    CHECK(p.weightParry == Approx(0.5f));
}

TEST_CASE("the NPC fight's formulas read the tuning")
{
    DefenceTuning d;
    d.blockMinBase = 1.0f;
    d.blockMinSkillWeight = 2.0f;
    d.blockMaxBase = 0.5f;
    d.blockMaxSkillWeight = 4.0f;
    const auto block = BlockTimeRange(0.75f, d);
    CHECK(block.min == Approx(1.5f));
    CHECK(block.max == Approx(3.0f));

    NpcTuning t;
    t.fight.targetHpWeight = 0.2f;
    t.fight.targetHpBias = 0.3f;
    t.fight.targetFacingWeight = 2.0f;
    CHECK(TargetScore(0.2f, 1.0f, 0.5f, t) == Approx(0.4f + 0.2f / 1.5f + 3.0f));  // with the legacy energy weight
    CHECK(TargetScore(2.0f, -1.0f, 0.5f, t) == Approx(0.2f / 1.3f + 0.4f + 3.0f)); // both clamped to [0, 1]
    t.fromGame = true;
    CHECK(TargetScore(0.2f, 0.0f, -1.0f, t) == Approx(0.4f));

    FightTuning f;
    f.dangerAngleScale = 1.5f; // of 60 degrees
    CHECK(DangerCos(f) == Approx(0.0f).margin(1e-6));
    f.roundAttackThreshold = 4;
    CHECK_FALSE(RoundAttackAllowed(4, false, f));
    CHECK(RoundAttackAllowed(5, false, f));
    CHECK(RoundAttackAllowed(4, true, f));
    CHECK_FALSE(RoundAttackAllowed(3, true, f));

    d.breakRecognitionFactor = 0.5f;
    CHECK(BreakRecognitionChance(0.5f, d) == Approx(0.125f));
    d.breakDodgeBase = 0.2f;
    d.breakDodgePerEnemy = 0.05f;
    d.breakDodgeSkillWeight = 0.2f;
    CHECK(BreakRecoilChance(3, 0.5f, d) == Approx(0.2f + 3 * (0.05f + 0.1f)));
    d.recoilAttackerWeight = 0.05f;
    d.recoilSkillBias = 0.5f;
    d.recoilMaxProbability = 0.7f;
    CHECK(RecoilChance(2, 1.0f, d) == Approx(4 * 0.05f * 1.5f));
    CHECK(RecoilChance(4, 1.0f, d) == Approx(0.7f));
    d.recoilMinClearDistance = 1.0f;
    CHECK(RecoilClear(1.0f, d));
    CHECK_FALSE(RecoilClear(0.99f, d));
    // the legacy engine's bound on the squared clearance
    CHECK_FALSE(RecoilClear(std::sqrt(1.79f), DefenceTuning{}));
    CHECK(RecoilClear(std::sqrt(1.81f), DefenceTuning{}));
}

TEST_CASE("an NPC cancels a swing at a target out of reach after its reaction time, once a swing")
{
    NpcCancelParams params;
    params.enabled = true;
    params.distProb = 1.0f;
    params.distReactionMin = 0.2f;
    params.distReactionMax = 0.4f;
    const NpcTuning tuning;
    const auto half = [] { return 0.5f; };
    const auto never = [](int32_t) { return 0; };
    AttackCancel cancel;
    const CancelInput far{true, false, true, 3.0f, false, false};
    CHECK(cancel.Update(0.1f, far, params, tuning, half, never) == CancelAction::None); // after 0.3 s
    CHECK(cancel.Update(0.1f, far, params, tuning, half, never) == CancelAction::None);
    CHECK(cancel.Update(0.15f, far, params, tuning, half, never) == CancelAction::Cancel);
    CHECK(cancel.Update(0.5f, far, params, tuning, half, never) == CancelAction::None); // decided for this swing
    const CancelInput idle{false, false, true, 3.0f, false, false};
    cancel.Update(0.1f, idle, params, tuning, half, never);
    CHECK(cancel.Update(0.35f, far, params, tuning, half, never) == CancelAction::Cancel); // the next swing

    AttackCancel close;
    const CancelInput near{true, false, true, 2.0f, false, false};
    for (int i = 0; i < 10; ++i)
        CHECK(close.Update(0.1f, near, params, tuning, half, never) == CancelAction::None);
    params.enabled = false;
    CHECK(AttackCancel{}.Update(1.0f, far, params, tuning, half, never) == CancelAction::None);
}

TEST_CASE("an NPC follows a landed strike with a fast one while the scripts allow, the count resets later")
{
    NpcCancelParams params;
    params.enabled = true;
    const NpcTuning tuning;
    std::vector<int32_t> counts;
    int32_t answer = 1;
    const auto askFast = [&](int32_t count) {
        counts.push_back(count);
        return answer;
    };
    const auto zero = [] { return 0.0f; };
    AttackCancel cancel;
    const CancelInput landed{true, true, true, 1.0f, false, true};
    const CancelInput idle{false, false, true, 1.0f, false, false};
    CHECK(cancel.Update(0.1f, landed, params, tuning, zero, askFast) == CancelAction::CancelFast);
    cancel.Update(0.1f, idle, params, tuning, zero, askFast);
    CHECK(cancel.Update(0.1f, landed, params, tuning, zero, askFast) == CancelAction::CancelFast);
    CHECK(counts == std::vector<int32_t>{1, 2});
    cancel.Update(tuning.cancel.fastCounterResetTime + 0.1f, idle, params, tuning, zero, askFast);
    answer = -1; // no energy: the count starts again, asked again next frame
    CHECK(cancel.Update(0.1f, landed, params, tuning, zero, askFast) == CancelAction::None);
    CHECK(cancel.Update(0.1f, landed, params, tuning, zero, askFast) == CancelAction::None);
    CHECK(counts == std::vector<int32_t>{1, 2, 1, 1});
    const CancelInput unharmed{true, true, true, 1.0f, false, false};
    AttackCancel calm;
    CHECK(calm.Update(0.1f, unharmed, params, tuning, zero, askFast) == CancelAction::None);
    CHECK(counts.size() == 4);
}

TEST_CASE("a cancel is rolled against its probability; a parried swing stays decided while the refresh runs")
{
    NpcCancelParams params;
    params.enabled = true;
    params.distProb = 0.4f;
    params.parryProb = 1.0f;
    params.parryReactionMin = params.parryReactionMax = 0.1f;
    params.parryRefresh = 1.0f;
    const NpcTuning tuning;
    const auto never = [](int32_t) { return 0; };
    const auto high = [] { return 0.5f; };
    AttackCancel unlucky;
    const CancelInput far{true, false, true, 3.0f, false, false};
    for (int i = 0; i < 5; ++i)
        CHECK(unlucky.Update(0.2f, far, params, tuning, high, never) == CancelAction::None);

    AttackCancel cancel;
    const CancelInput parried{true, false, true, 1.0f, true, false};
    const CancelInput idle{false, false, true, 1.0f, false, false};
    CHECK(cancel.Update(0.2f, parried, params, tuning, high, never) == CancelAction::Cancel);
    cancel.Update(0.5f, idle, params, tuning, high, never); // 0.5 s of the 1 s refresh
    CHECK(cancel.Update(0.2f, parried, params, tuning, high, never) == CancelAction::None);
    cancel.Update(0.6f, idle, params, tuning, high, never);
    CHECK(cancel.Update(0.2f, parried, params, tuning, high, never) == CancelAction::Cancel);
}

TEST_CASE("no push from a negative answer")
{
    Scripts scripts;
    scripts.floats = {{"Event_GetFireRepulse", -2.0f}};
    CHECK(rules.FireRepulse(1.0f, scripts.Float()) == 0.0f);
}

TEST_CASE("the NPC tuning file of an installed game", "[.corpus]")
{
    namespace fs = std::filesystem;
    const char *root = std::getenv("STORM_GAME_DIR");
    if (!root || !*root)
    {
        std::puts("NOT_RUN: set STORM_GAME_DIR to an installed game");
        std::exit(77);
    }
    fs::path file;
    for (const auto &entry : fs::recursive_directory_iterator(root))
        if (storm::AsciiLower(fs::relative(entry.path(), root).generic_string()) == "resource/ini/npc_ai_tuning.json")
            file = entry.path();
    if (file.empty())
    {
        std::puts("NOT_RUN: this game has no resource/ini/npc_ai_tuning.json");
        std::exit(77);
    }
    std::ifstream in(file, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    NpcTuning tuning;
    const auto load = ApplyNpcTuning(text, tuning);
    CHECK(load.error.empty());
    CHECK(tuning.fromGame);
    std::printf("missing %zu, unknown %zu; cancel beyond %.2f m, round attack from %d enemies\n", load.missing.size(),
                load.unknown.size(), tuning.cancel.targetDistance, tuning.fight.roundAttackThreshold);
}

TEST_CASE("hit stun: a second plain hit within 1.5 s plays no reaction; a broken block or a shot stuns")
{
    const auto attack = static_cast<int32_t>(HitKind::attack);
    HitStun h;
    CHECK(h.Take(attack, false));
    h.Update(1.4f);
    CHECK_FALSE(h.Take(attack, false));
    CHECK(h.Icon() > 0.0f);
    h.Update(0.2f);
    CHECK(h.Icon() == 0.0f);
    CHECK(h.Take(attack, false));
    // A hit into the block is the block's own reaction, never locked.
    CHECK(h.Take(attack, true));

    HitStun b;
    CHECK(b.Take(static_cast<int32_t>(HitKind::blockBreak), true));
    CHECK(b.stun == HitStun::kTime);
    CHECK_FALSE(b.Take(attack, false));
    CHECK_FALSE(b.Take(static_cast<int32_t>(HitKind::fire), false));
    CHECK(b.Take(static_cast<int32_t>(HitKind::feint), false));
    b.Update(1.5f);
    CHECK(b.stun == 0.0f);
    CHECK(b.Take(static_cast<int32_t>(HitKind::fire), false));
    CHECK(b.Icon() == 1.0f);
}

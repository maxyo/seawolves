// Directional locomotion (src/libs/location/src/locomotion.hpp): which direction an input asks for, where a direction
// takes the mover and which direction its clip travels, the action names the scripts set, the clips' speed curves and
// the legs' state; the fight input (fight_input.hpp): the classic scheme's strikes and the broken block's clip order;
// the aim of a firearm (aiming.hpp), where a grapeshot's shards go (shot_pattern.hpp) and the fight clips' names in
// each fight mode (fight_mode.hpp).
#include "aiming.hpp"
#include "fight_input.hpp"
#include "fight_mode.hpp"
#include "locomotion.hpp"
#include "shot_pattern.hpp"

#include <cmath>
#include <string_view>

#include <catch2/catch.hpp>

using namespace storm::location;

TEST_CASE("locomotion.keys")
{
    REQUIRE(directionFromKeys(false, false, false, false) == MoveDir::none);
    REQUIRE(directionFromKeys(true, false, false, false) == MoveDir::forward);
    REQUIRE(directionFromKeys(false, true, false, false) == MoveDir::back);
    REQUIRE(directionFromKeys(false, false, true, false) == MoveDir::right);
    REQUIRE(directionFromKeys(true, false, false, true) == MoveDir::forwardLeft);
    REQUIRE(directionFromKeys(false, true, true, false) == MoveDir::backRight);
    // opposite keys cancel, the other axis stays
    REQUIRE(directionFromKeys(true, true, false, false) == MoveDir::none);
    REQUIRE(directionFromKeys(true, true, true, false) == MoveDir::right);
    REQUIRE(directionFromKeys(true, false, true, true) == MoveDir::forward);
}

TEST_CASE("locomotion.stick")
{
    const auto pushed = [](float x, float y) {
        const DirectionKeys keys = keysFromStick(x, y);
        return directionFromKeys(keys.forward, keys.back, keys.right, keys.left);
    };
    REQUIRE(pushed(0.1f, 0.15f) == MoveDir::none); // inside the dead zone
    REQUIRE(pushed(0.0f, 0.5f) == MoveDir::forward);
    REQUIRE(pushed(0.0f, -0.7f) == MoveDir::back);
    REQUIRE(pushed(0.5f, 0.5f) == MoveDir::forwardRight);
    REQUIRE(pushed(-0.9f, 0.1f) == MoveDir::left);
}

TEST_CASE("locomotion.stairs")
{
    // Only the walk along or straight across the stairs has clips of its own; a run goes on up and down them.
    REQUIRE(hasStairsClip(false, MoveDir::forward));
    REQUIRE(hasStairsClip(false, MoveDir::left));
    REQUIRE_FALSE(hasStairsClip(true, MoveDir::forward));
    REQUIRE_FALSE(hasStairsClip(false, MoveDir::forwardLeft));
    REQUIRE_FALSE(hasStairsClip(false, MoveDir::none));
    // Stairs that rise towards +z (their normal leans to -z): up for a step that goes that way, whatever he faces.
    REQUIRE(stepsUp(MoveDir::forward, 0.0f, 0.0f, -0.6f));
    REQUIRE_FALSE(stepsUp(MoveDir::back, 0.0f, 0.0f, -0.6f));
    REQUIRE(stepsUp(MoveDir::back, 3.14159f, 0.0f, -0.6f));
    REQUIRE(stepsUp(MoveDir::left, 1.5708f, 0.0f, -0.6f)); // facing +x, his left is +z
    REQUIRE_FALSE(stepsUp(MoveDir::right, 1.5708f, 0.0f, -0.6f));
}

TEST_CASE("locomotion.local")
{
    REQUIRE(directionFromLocal(0.0f, 0.0f) == MoveDir::none);
    REQUIRE(directionFromLocal(0.0f, 2.0f) == MoveDir::forward);
    REQUIRE(directionFromLocal(1.0f, 0.3f) == MoveDir::right);        // within 22.5 degrees of the axis
    REQUIRE(directionFromLocal(1.0f, 0.5f) == MoveDir::forwardRight); // beyond it
    REQUIRE(directionFromLocal(-0.3f, -1.0f) == MoveDir::back);
    REQUIRE(directionFromLocal(-1.0f, -1.0f) == MoveDir::backLeft);
    for (int i = 1; i <= 8; i++)
    {
        const auto dir = static_cast<MoveDir>(i);
        const auto v = localVector(dir);
        REQUIRE(std::fabs(v.right * v.right + v.forward * v.forward - 1.0f) < 1e-5f);
        REQUIRE(directionFromLocal(v.right, v.forward) == dir);
    }
}

TEST_CASE("a thumb between two directions keeps the one it walks")
{
    const auto at = [](float degrees, MoveDir held) {
        const float angle = degrees * 0.01745329f;
        return stepFromStick(std::sin(angle), std::cos(angle), held).dir;
    };
    REQUIRE(at(20, MoveDir::none) == MoveDir::forward);
    REQUIRE(at(25, MoveDir::none) == MoveDir::forwardRight);
    REQUIRE(at(25, MoveDir::forward) == MoveDir::forward);
    REQUIRE(at(20, MoveDir::forwardRight) == MoveDir::forwardRight);
    REQUIRE(at(31, MoveDir::forward) == MoveDir::forwardRight);
    REQUIRE(at(-175, MoveDir::back) == MoveDir::back);
    REQUIRE(stepFromStick(0, 0, MoveDir::forward).dir == MoveDir::none);
    // A clip that carries the legs another way keeps its way.
    REQUIRE(turnToStick(stepFromStick(0, 1, MoveDir::none), MoveDir::back) == 0.0f);
    REQUIRE(turnToStick({}, MoveDir::forward) == 0.0f);
}

TEST_CASE("locomotion.world")
{
    const auto near = [](WorldVector v, float x, float z) {
        return std::fabs(v.x - x) < 1e-5f && std::fabs(v.z - z) < 1e-5f;
    };
    // heading 0 faces +z; right is +x (the engine's strafe side)
    REQUIRE(near(worldTravel(MoveDir::forward, 0.0f), 0.0f, 1.0f));
    REQUIRE(near(worldTravel(MoveDir::back, 0.0f), 0.0f, -1.0f));
    REQUIRE(near(worldTravel(MoveDir::right, 0.0f), 1.0f, 0.0f));
    REQUIRE(near(worldTravel(MoveDir::left, 0.0f), -1.0f, 0.0f));
    // heading a quarter turn faces +x; his right is then -z
    const float quarter = 1.5707963f;
    REQUIRE(near(worldTravel(MoveDir::forward, quarter), 1.0f, 0.0f));
    REQUIRE(near(worldTravel(MoveDir::back, quarter), -1.0f, 0.0f));
    REQUIRE(near(worldTravel(MoveDir::right, quarter), 0.0f, -1.0f));
    REQUIRE(near(worldTravel(MoveDir::none, quarter), 0.0f, 0.0f));
}

TEST_CASE("locomotion.travel")
{
    TravelSources s;
    // The legs, or a raised block walking its own way.
    s.stride = MoveDir::left;
    REQUIRE(travelDir(s) == MoveDir::left);
    s.block = MoveDir::back;
    REQUIRE(travelDir(s) == MoveDir::back);
    // A swimmer swims forward without a stride, with no key held or another one.
    s = TravelSources{};
    s.swimming = true;
    REQUIRE(travelDir(s) == MoveDir::forward);
    s.stride = MoveDir::back;
    REQUIRE(travelDir(s) == MoveDir::forward);
    // A priority action stands, in the water too, but a fight-mode switch or an aimed walk keeps the wanted way.
    s.priorityAction = true;
    REQUIRE(travelDir(s) == MoveDir::none);
    s.swimming = false;
    s.stride = MoveDir::forward;
    REQUIRE(travelDir(s) == MoveDir::none);
    s.modeClip = MoveDir::right;
    REQUIRE(travelDir(s) == MoveDir::right);
    s.modeClip.reset();
    s.aimWalk = MoveDir::none;
    REQUIRE(travelDir(s) == MoveDir::none);
    s.aimWalk = MoveDir::backLeft;
    REQUIRE(travelDir(s) == MoveDir::backLeft);
}

TEST_CASE("locomotion.names")
{
    REQUIRE(moveAttribute(false, Gait::walk, MoveDir::forward) == "forward_walk");
    REQUIRE(moveAttribute(true, Gait::run, MoveDir::backLeft) == "fight_back-left_run");
    REQUIRE(startAttribute(false, Gait::sprint, MoveDir::forwardRight) == "start_forward-right_sprint");
    REQUIRE(stopAttribute(Gait::run, MoveDir::left, 0) == "stop_left_run");
    REQUIRE(stopAttribute(Gait::run, MoveDir::left, stopStepAfter(Foot::right)) == "stop_left_run_lstep");
    REQUIRE(stopAttribute(Gait::run, MoveDir::left, stopStepAfter(Foot::left)) == "stop_left_run_rstep");
    REQUIRE(stairsAttribute(true, MoveDir::back, false) == "fight_back_walk_stairs_down");
    REQUIRE(stairsAttribute(false, MoveDir::left, true) == "left_walk_stairs_up");
    REQUIRE(blockAttribute(false, MoveDir::backLeft) == "block_back_left");
    REQUIRE(blockAttribute(true, MoveDir::forward) == "block_axe_forward");
}

TEST_CASE("locomotion.easing")
{
    REQUIRE_FALSE(parseEasing("StartLinear").has_value());
    REQUIRE(parseEasing("StopQuart") == Easing::stopQuart);
    REQUIRE(ease(Easing::none, 0.3f) == 1.0f);
    for (const auto e : {Easing::startCubic, Easing::startQuart, Easing::startQuint, Easing::startExpo})
    {
        REQUIRE(ease(e, 0.0f) == Approx(0.0f).margin(1e-6));
        REQUIRE(ease(e, 1.0f) == Approx(1.0f));
        REQUIRE(ease(e, 0.25f) < ease(e, 0.5f));
        REQUIRE(ease(e, 0.5f) > 0.5f); // fast off the mark
    }
    for (const auto e : {Easing::stopCubic, Easing::stopQuart, Easing::stopQuint, Easing::stopExpo})
    {
        REQUIRE(ease(e, 0.0f) == Approx(1.0f));
        REQUIRE(ease(e, 1.0f) == Approx(0.0f).margin(1e-6));
        REQUIRE(ease(e, 0.25f) > ease(e, 0.5f));
        REQUIRE(ease(e, 0.5f) < 0.5f); // most of the speed gone by half way
    }
    REQUIRE(ease(Easing::startCubic, 0.5f) == Approx(0.875f));
    REQUIRE(ease(Easing::stopQuart, 0.5f) == Approx(0.0625f));
}

TEST_CASE("locomotion.stride")
{
    Stride s;
    s.want(MoveDir::none, true, true);
    REQUIRE(s.phase == StridePhase::still);

    // a run from standing starts with its start clip, then loops
    s.want(MoveDir::forward, true, true);
    REQUIRE(s.phase == StridePhase::starting);
    REQUIRE(s.dir == MoveDir::forward);
    s.want(MoveDir::forward, true, true);
    REQUIRE(s.phase == StridePhase::starting); // holding the key does not cut the start short
    // a turn during the start plays the new direction's start clip
    s.want(MoveDir::forwardRight, true, true);
    REQUIRE(s.phase == StridePhase::starting);
    REQUIRE(s.dir == MoveDir::forwardRight);
    s.clipEnded();
    REQUIRE(s.phase == StridePhase::moving);

    // a turn under way changes the loop at once
    s.want(MoveDir::left, true, true);
    REQUIRE(s.phase == StridePhase::moving);
    REQUIRE(s.dir == MoveDir::left);

    // letting go plays the stop clip of the direction walked, then stands
    s.lastStep = Foot::right;
    s.want(MoveDir::none, true, true);
    REQUIRE(s.phase == StridePhase::stopping);
    REQUIRE(s.dir == MoveDir::left);
    s.want(MoveDir::none, true, true);
    REQUIRE(s.phase == StridePhase::stopping);
    s.clipEnded();
    REQUIRE(s.phase == StridePhase::still);
    REQUIRE(s.dir == MoveDir::none);
    REQUIRE(s.lastStep == Foot::none);

    // without clips (a walk, a fight stop) the legs start and stop at once
    s.want(MoveDir::back, false, false);
    REQUIRE(s.phase == StridePhase::moving);
    s.want(MoveDir::none, false, false);
    REQUIRE(s.phase == StridePhase::still);
    REQUIRE(s.dir == MoveDir::none);

    // walking again during a stop starts anew
    s.want(MoveDir::forward, false, false);
    s.want(MoveDir::none, false, true);
    REQUIRE(s.phase == StridePhase::stopping);
    s.want(MoveDir::right, true, true);
    REQUIRE(s.phase == StridePhase::starting);
    REQUIRE(s.dir == MoveDir::right);
}

TEST_CASE("locomotion.clip_entry")
{
    using P = StridePhase;
    const StrideClip sprintFwd{P::moving, Gait::sprint, MoveDir::forward};
    // a sprint dropping to a forward run keeps the feet in step; to a side run it starts anew
    REQUIRE(clipEntry(sprintFwd, {P::moving, Gait::run, MoveDir::forwardLeft}) == ClipEntry::stepTimer);
    REQUIRE(clipEntry(sprintFwd, {P::moving, Gait::run, MoveDir::left}) == ClipEntry::samePoint);
    REQUIRE(clipEntry(sprintFwd, {P::moving, Gait::sprint, MoveDir::forwardRight}) == ClipEntry::samePoint);
    REQUIRE(clipEntry({P::moving, Gait::walk, MoveDir::forward}, {P::moving, Gait::walk, MoveDir::left}) ==
            ClipEntry::fromStart);
    REQUIRE(clipEntry({P::starting, Gait::run, MoveDir::forward}, {P::starting, Gait::run, MoveDir::right}) ==
            ClipEntry::pace);
    REQUIRE(clipEntry({P::starting, Gait::run, MoveDir::forward}, {P::stopping, Gait::run, MoveDir::forward}) ==
            ClipEntry::restOfPace);
    REQUIRE(std::string_view(stepTimerData(Foot::left)) == "Timer right");
    REQUIRE(std::string_view(stepTimerData(Foot::none)) == "Timer left");
}

TEST_CASE("locomotion.sprint")
{
    REQUIRE(gaitFor(MoveDir::forward, false, true) == Gait::sprint); // a sprint outpaces the walk toggle
    REQUIRE(gaitFor(MoveDir::forwardLeft, true, true) == Gait::sprint);
    REQUIRE(gaitFor(MoveDir::left, true, true) == Gait::run);
    REQUIRE(gaitFor(MoveDir::back, false, true) == Gait::walk);
    REQUIRE(gaitFor(MoveDir::forward, true, false) == Gait::run);

    SprintKey key;
    key.update(true, false, 0.3f, 0.016f);
    REQUIRE(key.held);
    key.update(false, false, 0.3f, 0.2f);
    REQUIRE(key.held); // a short release between strides keeps the sprint
    key.update(true, false, 0.3f, 0.016f);
    key.update(false, false, 0.3f, 0.2f);
    REQUIRE(key.held); // the lag counts from the last release
    key.update(false, false, 0.3f, 0.2f);
    REQUIRE_FALSE(key.held);
    key.update(true, true, 0.3f, 0.016f);
    key.update(false, true, 0.3f, 0.016f);
    REQUIRE_FALSE(key.held); // in a fight a release counts at once
    key.update(true, false, 0.0f, 0.016f);
    key.update(false, false, 0.0f, 0.016f);
    REQUIRE_FALSE(key.held); // no lag

    // A swim sprint goes on after the key is let go, until the swimmer is out of the water; it starts by the key only.
    REQUIRE(sprintGoesOn(true, false, true));
    REQUIRE_FALSE(sprintGoesOn(true, false, false));
    REQUIRE_FALSE(sprintGoesOn(false, false, true));
    REQUIRE(sprintGoesOn(false, true, false));
}

TEST_CASE("locomotion.stride_gait_drop")
{
    // A walk has no start and no stop clip: slowing to it under a run's leaves that clip at once.
    Stride s;
    s.want(MoveDir::forward, true, true);
    s.want(MoveDir::forward, false, false);
    CHECK(s.phase == StridePhase::moving);
    s.want(MoveDir::none, true, true);
    REQUIRE(s.phase == StridePhase::stopping);
    s.want(MoveDir::none, false, false);
    CHECK(s.phase == StridePhase::still);
    CHECK(s.dir == MoveDir::none);
}

TEST_CASE("locomotion.carried_stride")
{
    // A mode change on the move carries the legs at full pace: no start clip after it, none when turning under it.
    Stride s;
    s.carry(MoveDir::forward);
    REQUIRE(s.dir == MoveDir::forward);
    REQUIRE(s.phase == StridePhase::moving);
    s.want(MoveDir::forward, true, true);
    REQUIRE(s.phase == StridePhase::moving);
    s.carry(MoveDir::left);
    s.want(MoveDir::left, true, true);
    REQUIRE(s.phase == StridePhase::moving);
    // Let go under it: the legs stand when the change ends
    s.carry(MoveDir::none);
    REQUIRE(s.phase == StridePhase::still);
    REQUIRE(s.dir == MoveDir::none);
}

TEST_CASE("locomotion.dodge")
{
    REQUIRE(dodgeFor(true, true, {false, true, false, false}) == Dodge::back);
    REQUIRE(dodgeFor(true, true, {false, true, true, true}) == Dodge::back);
    REQUIRE(dodgeFor(true, true, {false, false, true, true}) == Dodge::right);
    REQUIRE(dodgeFor(true, true, {false, false, false, true}) == Dodge::left);
    REQUIRE(dodgeFor(true, true, {true, true, false, false}) == Dodge::none);   // forward sprints, no dodge
    REQUIRE(dodgeFor(false, true, {false, true, false, false}) == Dodge::none); // out of a fight it walks back
    REQUIRE(dodgeFor(true, false, {false, true, false, false}) == Dodge::none); // without the sprint key it walks
    REQUIRE(dodgeFor(true, true, {false, false, false, false}) == Dodge::none);
    // The touch stick's direction dodges as the keys do; pushed forward it sprints.
    REQUIRE(dodgeFor(true, true, keysFromStick(0.0f, -1.0f)) == Dodge::back);
    REQUIRE(dodgeFor(true, true, keysFromStick(0.9f, -0.1f)) == Dodge::right);
    REQUIRE(dodgeFor(true, true, keysFromStick(-0.9f, 0.1f)) == Dodge::left);
    REQUIRE(dodgeFor(true, true, keysFromStick(0.5f, 0.9f)) == Dodge::none);
}

TEST_CASE("fight.classic_scheme")
{
    REQUIRE(classicStrike(false, false, false, false) == Strike::none);
    REQUIRE(classicStrike(false, false, false, true) == Strike::none); // the modifier alone
    REQUIRE(classicStrike(true, false, false, false) == Strike::force);
    REQUIRE(classicStrike(true, false, false, true) == Strike::parry);
    REQUIRE(classicStrike(false, true, false, false) == Strike::fast);
    REQUIRE(classicStrike(false, true, false, true) == Strike::round);
    REQUIRE(classicStrike(false, false, true, false) == Strike::breakAttack);
    REQUIRE(classicStrike(false, false, true, true) == Strike::none);
    REQUIRE(classicStrike(true, true, true, false) == Strike::force); // the attack key first
    REQUIRE(classicStrike(false, true, true, false) == Strike::fast);
}

TEST_CASE("fight.block_break_clips")
{
    ClipBag bag;
    int seen[3] = {};
    for (uint32_t roll : {7u, 7u, 7u})
        seen[bag.take(3, roll)]++;
    REQUIRE((seen[0] == 1 && seen[1] == 1 && seen[2] == 1)); // every clip once before any repeats
    const int next = bag.take(3, 0);                         // refilled
    REQUIRE((next >= 0 && next < 3));
    REQUIRE(ClipBag{}.take(1, 12345u) == 0);
}

// The scripts name a fight clip once, in the mode the character had then (with the tag in musket mode).
TEST_CASE("fight.clip_names_follow_the_mode")
{
    REQUIRE(actionInMode("fight stand_1", true) == "fight stand_1_mus");
    REQUIRE(actionInMode("fight stand_1_mus", true) == "fight stand_1_mus");
    REQUIRE(actionInMode("attack_fast_2_mus", false) == "attack_fast_2");
    REQUIRE(actionInMode("attack_fast_2", false) == "attack_fast_2");
    REQUIRE(actionInMode("", true).empty());
}

TEST_CASE("aiming.raise_shoot_lower")
{
    AimMachine m;
    REQUIRE(m.input(true, false, false) == AimClip::none); // may not raise the gun now
    REQUIRE(m.input(true, false, true) == AimClip::start);
    REQUIRE(m.step() == AimStep::start);
    REQUIRE_FALSE(m.isAiming());
    REQUIRE(m.input(true, true, true) == AimClip::none); // no shot before the gun is up
    REQUIRE(m.clipEnded(true) == AimClip::hold);
    REQUIRE(m.isAiming());
    for (const bool can_aim : {true, true, false})
        REQUIRE(m.clipEnded(can_aim) == AimClip::hold); // the held clip loops: the aim lasts while it is held
    REQUIRE(m.input(true, true, true) == AimClip::shot);
    REQUIRE(m.step() == AimStep::shot);
    REQUIRE(m.clipEnded(true) == AimClip::hold);
    REQUIRE(m.input(true, true, true) == AimClip::shot);
    REQUIRE(m.clipEnded(false) == AimClip::end); // nothing left to fire
    REQUIRE(m.clipEnded(true) == AimClip::none);
    REQUIRE(m.step() == AimStep::none);
}

TEST_CASE("aiming.let_go")
{
    AimMachine m;
    m.input(true, false, true);
    m.clipEnded(true);
    REQUIRE(m.input(false, false, true) == AimClip::end);
    REQUIRE(m.step() == AimStep::end);
    REQUIRE(m.input(true, false, true) == AimClip::none); // lowering is not undone
    m.clipEnded(true);
    REQUIRE(m.step() == AimStep::none);

    // Let go before the gun is up: a shot from the hip, then no aim
    REQUIRE(m.input(true, false, true) == AimClip::start);
    REQUIRE(m.input(false, false, true) == AimClip::none);
    REQUIRE(m.clipEnded(true) == AimClip::quickShot);
    REQUIRE(m.step() == AimStep::none);
    REQUIRE(m.input(true, false, true) == AimClip::start);
    REQUIRE(m.clipEnded(true) == AimClip::hold); // the next raise is a plain aim
}

TEST_CASE("aiming.struck")
{
    AimMachine m;
    REQUIRE(m.struck() == AimClip::none); // not aiming
    m.input(true, false, true);
    REQUIRE(m.struck() == AimClip::none); // the gun is not up yet
    m.clipEnded(true);
    REQUIRE(m.struck() == AimClip::hit);
    REQUIRE(m.step() == AimStep::hit);
    REQUIRE(m.clipEnded(true) == AimClip::hold);
    REQUIRE(m.struck() == AimClip::none); // within the cooldown
    m.update(kAimHitCooldown * 0.5f);
    REQUIRE(m.struck() == AimClip::none);
    m.update(kAimHitCooldown * 0.6f);
    REQUIRE(m.struck() == AimClip::hit);
    REQUIRE(m.input(false, false, true) == AimClip::none);
    REQUIRE(m.clipEnded(true) == AimClip::end); // let go during the flinch
    m.clipEnded(true);
    m.input(true, false, true);
    m.clipEnded(true);
    REQUIRE(m.interrupt() == AimClip::end); // a fall lowers the gun
}

TEST_CASE("shot_pattern.shards")
{
    const auto at = [](int i, float u, float v) { return shardOffset(i, 5, 8.0f, 4.0f, u, v); };
    REQUIRE(at(0, 0.3f, 0.9f).right == 0.0f);
    REQUIRE(at(0, 0.3f, 0.9f).up == 0.0f);
    // Shard i lies in the i-th fifth of the width, inside the ellipse
    for (int i = 1; i <= 5; i++)
        for (float u : {0.0f, 0.5f, 0.999f})
            for (float v : {0.0f, 0.5f, 0.999f})
            {
                const ShardOffset o = at(i, u, v);
                REQUIRE(o.right >= -4.0f + (i - 1) * 1.6f - 1e-4f);
                REQUIRE(o.right <= -4.0f + i * 1.6f + 1e-4f);
                REQUIRE(o.right * o.right / 16.0f + o.up * o.up / 4.0f <= 1.0f + 1e-4f);
            }
    REQUIRE(at(3, 0.5f, 0.999f).up == Approx(2.0f).margin(0.01f)); // the middle slice reaches the top
    REQUIRE(at(3, 0.5f, 0.0f).up == Approx(-2.0f).margin(0.01f));
}

// Character: directional locomotion (locomotion.hpp): the action table the game's scripts set, and the clip the legs'
// state plays.
#include "character.h"

#include "core.h"

#include <cmath>
#include <cstdlib>

using namespace storm::location;

// The legs take the wanted direction unless a priority action holds them; the held aim and a mode change walk on.
bool Character::LegsFollowInput() const
{
    return !priorityAction.name || aimClip == AimClip::hold || modeClip != ModeClip::none;
}

void Character::StartMove(MoveDir dir)
{
    if (!LegsFollowInput())
        return;
    isMove = dir != MoveDir::none;
    isBack = false;
    wantDir = dir;
}

void Character::ReadDirectionalActions(ATTRIBUTES *actions)
{
    auto &t = *directional;
    const auto read = [actions](ActionMove &am, const std::string &attribute) {
        am.SetName(actions->GetAttribute(attribute.c_str()));
    };
    // The fight rows follow the fight mode (actionInMode)
    const auto readFight = [this, actions](ActionMove &am, const std::string &attribute) {
        const char *name = actions->GetAttribute(attribute.c_str());
        am.SetName(name ? actionInMode(name, musketActions).c_str() : nullptr);
    };
    for (size_t g = 0; g < kGaits; g++)
        for (size_t d = 0; d < kMoveDirs; d++)
        {
            const auto gait = static_cast<Gait>(g);
            const auto dir = static_cast<MoveDir>(d + 1);
            read(t.move[0][g][d], moveAttribute(false, gait, dir));
            read(t.start[0][g][d], startAttribute(false, gait, dir));
            readFight(t.move[1][g][d], moveAttribute(true, gait, dir));
            readFight(t.start[1][g][d], startAttribute(true, gait, dir));
            for (size_t s = 0; s < kStopSteps; s++)
                read(t.stop[g][d][s], stopAttribute(gait, dir, s));
        }
    for (size_t d = 0; d < kStairsDirs; d++)
        for (size_t u = 0; u < 2; u++)
        {
            const auto dir = static_cast<MoveDir>(d + 1);
            read(t.stairs[0][d][u], stairsAttribute(false, dir, u == 0));
            readFight(t.stairs[1][d][u], stairsAttribute(true, dir, u == 0));
        }
    // The axe's block has no musket clips
    for (size_t d = 0; d < kMoveDirs; d++)
    {
        readFight(t.block[0][d], blockAttribute(false, static_cast<MoveDir>(d + 1)));
        read(t.block[1][d], blockAttribute(true, static_cast<MoveDir>(d + 1)));
    }
}

void Character::UpdateDirectionalData(Animation *a)
{
    auto &t = *directional;
    for (auto &fight : t.move)
        for (auto &gait : fight)
            for (auto &am : gait)
                UpdateActionMoveData(am, a);
    for (auto &fight : t.start)
        for (auto &gait : fight)
            for (auto &am : gait)
                UpdateActionMoveData(am, a);
    for (auto &gait : t.stop)
        for (auto &dir : gait)
            for (auto &am : dir)
                UpdateActionMoveData(am, a);
    for (auto &fight : t.stairs)
        for (auto &dir : fight)
            for (auto &am : dir)
                UpdateActionMoveData(am, a);
    for (auto &weapon : t.block)
        for (auto &am : weapon)
            UpdateActionMoveData(am, a);
}

MoveDir Character::BlockDir() const
{
    // The direction the legs are asked for while the block is held; standing without walking clips for blocks.
    const MoveDir dir = isMove ? wantDir : MoveDir::none;
    if (!directional || dir == MoveDir::none || !directional->block[0][dirIndex(dir)].inAnimation)
        return MoveDir::none;
    return dir;
}

MoveDir Character::TravelDir() const
{
    TravelSources s;
    if (modeClip != ModeClip::none && priorityAction.name)
        s.modeClip = modeClipDir;
    if (aimClip == AimClip::hold)
        s.aimWalk = aimWalkDir;
    s.swimming = isSwim;
    s.priorityAction = priorityAction.name != nullptr;
    if (fgtCurType == fgt_block && fgtCurIndex > 0)
        s.block = static_cast<MoveDir>(fgtCurIndex);
    s.stride = stride.dir;
    return travelDir(s);
}

void Character::StartMove(const MoveIntent &intent)
{
    SetRunMode(intent.run);
    SetSprint(sprintGoesOn(sprinting, intent.sprint, isSwim));
    if (intent.dir == MoveDir::none)
        StopMove();
    else
        StartMove(intent.dir);
}

bool Character::SetSprint(bool want)
{
    if (!want || overload)
        sprinting = false;
    else if (!sprinting)
    {
        int32_t possible = 1;
        if (VDATA *res = core.Event("ChrCheckEnergy", "is", GetId(), "sprint"))
            res->Get(possible);
        sprinting = possible != 0;
    }
    return sprinting;
}

void Character::Dodge(storm::location::Dodge dodge)
{
    switch (dodge)
    {
    case storm::location::Dodge::back:
        return Recoil();
    case storm::location::Dodge::right:
        return StrafeRight();
    case storm::location::Dodge::left:
        return StrafeLeft();
    case storm::location::Dodge::none:
        break;
    }
}

bool Character::IsSprint() const
{
    return SwimSprinting() ||
           (directional && stride.phase != StridePhase::still && DirectionalGait(stride.dir) == Gait::sprint);
}

// A sprint the legs show: a direction without a sprint clip runs (DirectionalClip).
bool Character::PlaysSprint() const
{
    return SwimSprinting() || (IsSprint() && curStrideClip.gait == Gait::sprint);
}

// In the water a sprint swims with the scripts' swim_sprint clip, as the game's animation expects
bool Character::SwimSprinting() const
{
    return isSwim && sprinting && !overload && swimSprint.name && swimSprint.inAnimation;
}

// Wading deeper than the run line walks: neither a run nor a sprint (the game refuses both there)
Gait Character::DirectionalGait(MoveDir dir) const
{
    return gaitFor(dir, IsRun(), sprinting && !overload && !isRunDisable);
}

Character::ActionMove *Character::DirectionalClip(Gait &gait)
{
    auto &t = *directional;
    const size_t f = IsFight() ? 1 : 0, d = dirIndex(stride.dir);
    size_t g = static_cast<size_t>(DirectionalGait(stride.dir));
    gait = Gait::walk;
    if (WalksStairs())
        return &t.stairs[f][d][stepsUp(stride.dir, ay, floorNormal.x, floorNormal.z) ? 0 : 1];
    // The scripts name a forward-diagonal sprint that the animation sets do not have: that diagonal runs.
    if (g == static_cast<size_t>(Gait::sprint) && !t.move[f][g][d].inAnimation)
        g = static_cast<size_t>(Gait::run);
    gait = static_cast<Gait>(g);
    switch (stride.phase)
    {
    case StridePhase::starting:
        return &t.start[f][g][d];
    case StridePhase::stopping:
        return &t.stop[g][d][stopStepAfter(stride.lastStep)];
    default:
        return &t.move[f][g][d];
    }
}

bool Character::StepStride()
{
    auto &t = *directional;
    const MoveDir wanted = isMove ? wantDir : MoveDir::none;
    const size_t f = IsFight() ? 1 : 0;
    const size_t g = static_cast<size_t>(DirectionalGait(wanted != MoveDir::none ? wanted : stride.dir));
    // Walking starts and stops at once, and a fight has no stop clips: the games' animation sets have none.
    const bool clips = g != static_cast<size_t>(Gait::walk);
    const bool hasStart = clips && wanted != MoveDir::none && t.start[f][g][dirIndex(wanted)].inAnimation;
    const bool hasStop = clips && !IsFight() && stride.dir != MoveDir::none &&
                         t.stop[g][dirIndex(stride.dir)][stopStepAfter(stride.lastStep)].inAnimation;
    stride.want(wanted, hasStart, hasStop);
    return stride.phase != StridePhase::still;
}

void Character::PlayDirectionalClip()
{
    curIdleIndex = -1;
    Gait gait;
    ActionMove *clip = DirectionalClip(gait);
    if (curMove == clip)
        return;
    MODEL *m = Model();
    Animation *a = m ? m->GetAnimation() : nullptr;
    const char *playing = a && a->Player(0).IsPlaying() ? a->Player(0).GetAction() : nullptr;
    const bool replacesStride = curMove && curMove->name && playing && storm::iEquals(playing, curMove->name);
    const StrideClip next{stride.phase, gait, stride.dir};
    const ClipEntry entry = replacesStride ? clipEntry(curStrideClip, next) : ClipEntry::fromStart;
    const float position = replacesStride ? a->Player(0).GetPosition() : 0.0f;
    const float pace = DirectionalPace();
    curMove = clip;
    curStrideClip = next;
    if (!SetAction(clip->name, clip->tblend, std::fabs(clip->speed), clip->turnspd))
    {
        core.Trace("Character animation: not set move action: \"%s\"", clip->name ? clip->name : "");
        return;
    }
    animSpeed *= MoveAnimSpeed();
    switch (entry)
    {
    case ClipEntry::samePoint:
        a->Player(0).SetPosition(position);
        break;
    case ClipEntry::stepTimer:
        // Only the forward run clips carry the data; another run starts from its beginning, as in CL.
        if (const char *timer = a->Player(0).GetData(stepTimerData(stride.lastStep)); timer && timer[0])
            a->Player(0).SetPosition(static_cast<float>(atof(timer)));
        break;
    case ClipEntry::pace:
        if (pace > 0.0f)
            a->Player(0).SetPosition(pace);
        break;
    case ClipEntry::restOfPace:
        if (pace < 1.0f)
            a->Player(0).SetPosition(1.0f - pace);
        break;
    case ClipEntry::fromStart:
        break;
    }
}

bool Character::WalksStairs() const
{
    return movecs <= CHARACTER_COS_STAIR && stride.phase != StridePhase::stopping && hasStairsClip(IsRun(), stride.dir);
}

float Character::DirectionalPace() const
{
    if (aimClip == AimClip::hold)
        return aimWalkPace;
    if (!curMove || curMove->easing == Easing::none)
        return 1.0f;
    MODEL *m = Model();
    Animation *a = m ? m->GetAnimation() : nullptr;
    return a ? ease(curMove->easing, a->Player(0).GetPosition()) : 1.0f;
}

bool Character::PlayBlockWalk(MoveDir dir, bool axe, bool keepPhase)
{
    auto &blocks = directional->block;
    ActionMove &clip =
        axe && blocks[1][dirIndex(dir)].inAnimation ? blocks[1][dirIndex(dir)] : blocks[0][dirIndex(dir)];
    // A change of direction under the block goes on at the same point of the stride.
    MODEL *m = Model();
    Animation *a = m ? m->GetAnimation() : nullptr;
    const float phase = keepPhase && a ? a->Player(0).GetPosition() : 0.0f;
    if (!SetAction(clip.name, clip.tblend, std::fabs(clip.speed), clip.turnspd, true))
    {
        core.Trace("Character animation: not set block walk action: \"%s\"", clip.name ? clip.name : "");
        return false;
    }
    if (keepPhase && a)
        a->Player(0).SetPosition(phase);
    if (blockRaising)
        blockRaiseTime = clip.tblend;
    return true;
}

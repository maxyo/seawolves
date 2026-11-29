// Character: the clip speeds the scripts set in chr.anim_speed (Caribbean Legend's engine, 0x14061f950 and its
// helpers). Each clip starts at 1 and takes the factors of its kind; a character without them plays as before.
#include "character.h"

#include <algorithm>
#include <iterator>

using namespace storm::location;

float Character::AnimSpeed(const char *key) const
{
    ATTRIBUTES *speeds = AttributesPointer ? AttributesPointer->FindAClass(AttributesPointer, "anim_speed") : nullptr;
    return speeds ? speeds->GetAttributeAsFloat(key, 1.0f) : 1.0f;
}

// anim_speed.animation.<clip>: only the scripts' own idle clip is looked up by name.
float Character::UserIdleAnimSpeed() const
{
    ATTRIBUTES *speeds =
        userIdle.name && AttributesPointer ? AttributesPointer->FindAClass(AttributesPointer, "anim_speed") : nullptr;
    ATTRIBUTES *clips = speeds ? speeds->FindAClass(speeds, "animation") : nullptr;
    return clips ? clips->GetAttributeAsFloat(userIdle.name, 1.0f) : 1.0f;
}

bool Character::SetIdleAction(const char *name, float tblend)
{
    if (!SetAction(name, tblend, 0.0f, turnSpeed))
        return false;
    animSpeed *= UserIdleAnimSpeed();
    return true;
}

// The gun's clips go at "fire", the aim's flinches at "hit", a mode change on the move at its gait's speed.
float Character::PriorityAnimSpeed() const
{
    const char *name = priorityAction.name;
    const auto is = [name](const std::string &clip) { return storm::iEquals(name, clip.c_str()); };
    if (IsShotAction(name) || is(AimActionName(AimClip::start, MoveDir::none)) ||
        is(AimActionName(AimClip::end, MoveDir::none)) || is(AimActionName(AimClip::quickShot, MoveDir::none)))
        return AnimSpeed("fire");
    if (is(AimHitName(false)) || is(AimHitName(true)))
        return AnimSpeed("hit");
    if (modeClip != ModeClip::none && modeClipDir != MoveDir::none)
        return AnimSpeed(IsRun() ? "run" : "walk");
    return 1.0f;
}

// The stride's clip: stairs walk; a gait faster than walking runs, a sprint on top; the fight's start clips run only
// with the musket, as in their engine.
float Character::MoveAnimSpeed() const
{
    if (OnStairs())
        return AnimSpeed("walk");
    const Gait gait = DirectionalGait(stride.dir);
    const bool musket = IsFight() && fightMode == FightMode::musket;
    float k = 1.0f;
    switch (stride.phase)
    {
    case StridePhase::starting:
        if (gait != Gait::walk && (!IsFight() || musket))
            k = AnimSpeed("run") * (musket ? AnimSpeed("musket_run") : 1.0f);
        break;
    case StridePhase::stopping:
        if (gait != Gait::walk)
            k = AnimSpeed("run");
        break;
    default:
        if (gait == Gait::walk)
            return AnimSpeed("walk");
        k = AnimSpeed("run") * (musket ? AnimSpeed("musket_run") : 1.0f);
        break;
    }
    return gait == Gait::sprint ? k * AnimSpeed("sprint") : k;
}

// The reactions to blows go at "hit" ("hit_parry" for a parried one); strikes take their speed in blade mode only,
// a block bypass at the faster of "force" and "fast".
float Character::FightAnimSpeed(FightAction action) const
{
    switch (action)
    {
    case fgt_hit_attack:
    case fgt_blockbreak:
    case fgt_hit_feint:
    case fgt_hit_round:
    case fgt_hit_fire:
        return AnimSpeed("hit");
    case fgt_hit_parry:
        return AnimSpeed("hit_parry");
    default:
        break;
    }
    if (fightMode != FightMode::blade)
        return 1.0f;
    const bool bypass = specialAttack >= std::begin(attackBlockBypass) && specialAttack < std::end(attackBlockBypass);
    switch (action)
    {
    case fgt_attack_fast:
        return bypass ? std::max(AnimSpeed("force"), AnimSpeed("fast")) : AnimSpeed("fast");
    case fgt_attack_force:
        return bypass ? std::max(AnimSpeed("force"), AnimSpeed("fast")) : AnimSpeed("force");
    case fgt_attack_round:
        return AnimSpeed("round");
    case fgt_attack_break:
        return AnimSpeed("break");
    case fgt_attack_feintc:
        return AnimSpeed("feint");
    default:
        return 1.0f;
    }
}

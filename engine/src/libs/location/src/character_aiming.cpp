// Character: aiming a firearm (aiming.hpp) as Caribbean Legend does it. The aim clips are priority actions;
// a character whose animation has no "aiming start" never raises the gun.
#include "character.h"

#include "core.h"
#include "location.h"
#include "shared/messages.h"

#include <cmath>
#include <cstdlib>

using namespace storm::location;

bool Character::ScriptsAllowFire() const
{
    VDATA *vd = core.Event("Location_CharacterIsFire", "i", GetId());
    int32_t res = 0;
    if (vd && vd->Get(res))
        return res != 0;
    core.Trace("Event \"Location_CharacterIsFire\" -> return type is not int");
    return true;
}

bool Character::IsShotAction(const char *name) const
{
    return name && ((shot.name && storm::iEquals(name, shot.name)) ||
                    (!quickShotName.empty() && storm::iEquals(name, quickShotName.c_str())));
}

bool Character::MoveGun(const char *eventName)
{
    const bool hand = storm::iEquals(eventName, "To hand");
    if (!hand && !storm::iEquals(eventName, "To belt"))
        return false;
    core.Send_Message(blade, "l", hand ? MSG_BLADE_GUNHAND : MSG_BLADE_GUNBELT);
    return true;
}

bool Character::CanAim() const
{
    return (isGunSet || isMusketSet) && IsFight() && liveValue >= 0 && !deadName && ScriptsAllowFire();
}

std::string Character::AimActionName(AimClip clip, MoveDir dir) const
{
    std::string name;
    switch (clip)
    {
    case AimClip::start:
        name = "aiming start";
        break;
    case AimClip::hold:
        name = dir == MoveDir::none ? "aiming" : "aiming " + std::string(dirName(dir)) + " walk";
        break;
    case AimClip::shot:
        name = "aiming shot";
        break;
    case AimClip::end:
        name = "aiming end";
        break;
    case AimClip::quickShot:
        name = "fast shot";
        break;
    case AimClip::hit:
        return AimHitName(std::rand() % 2 != 0);
    case AimClip::none:
        return {};
    }
    if (musketActions)
        name += kMusketTag;
    return name;
}

std::string Character::AimHitName(bool second) const
{
    const char *attribute = second ? "aim_hit2" : "aim_hit1";
    const ATTRIBUTES *actions =
        AttributesPointer ? AttributesPointer->FindAClass(AttributesPointer, "actions") : nullptr;
    if (const char *scripted = actions ? static_cast<const char *>(actions->GetAttribute(attribute)) : nullptr)
        return scripted;
    std::string name = second ? "hit_aiming_2" : "hit_aiming_1";
    if (musketActions)
        name += kMusketTag;
    return name;
}

bool Character::CanStartAiming()
{
    if (priorityAction.name || isJump || isSwim || !CanAim())
        return false;
    // The player raises the gun only where the location allows swimming, as the player's update in CL does
    if (IsPlayer() && !GetLocation()->IsSwimming())
        return false;
    MODEL *m = Model();
    Animation *a = m ? m->GetAnimation() : nullptr;
    if (!a || !a->Player(2).SetAction(AimActionName(AimClip::start, MoveDir::none).c_str()))
        return false;
    a->Player(2).SetAction(nullptr);
    return true;
}

void Character::PlayAimClip(AimClip clip)
{
    if (clip == AimClip::none)
        return;
    if (clip == AimClip::quickShot)
    {
        // Let go before the gun was up: a shot from the hip, through the ordinary shot's events
        quickShotName = AimActionName(clip, MoveDir::none);
        fgtSetType = fgt_fire;
        fgtSetIndex = 0;
        aimClip = AimClip::none;
        return;
    }
    if (clip == AimClip::start && (fgtCurType == fgt_block || fgtCurType == fgt_blockhit))
        StopFightAnimation();
    const MoveDir dir = clip == AimClip::hold ? AimWalkDir() : MoveDir::none;
    if (!SetPriorityAction(AimActionName(clip, dir).c_str()))
    {
        core.Trace("Character animation: not set aiming action: \"%s\"", AimActionName(clip, dir).c_str());
        DropAim();
        return;
    }
    aimClip = clip;
    aimWalkDir = dir;
    priorityActionMoveSpd = dir == MoveDir::none ? 0.0f : 1.0f;
    priorityActionRotSpd = clip == AimClip::start ? 6.0f : 3.0f;
    if (clip == AimClip::start)
        core.Send_Message(blade, "ll", MSG_BLADE_TRACE_OFF, 0);
    if (clip == AimClip::hold)
    {
        aimWalkPace = AnimSpeed("aiming_walk");
        PlaySound(fightMode == FightMode::musket ? "musket_ready" : "pistol_ready");
    }
}

MoveDir Character::AimWalkDir() const
{
    return directional && isMove ? wantDir : MoveDir::none;
}

// The aim walks in the direction asked for, going on at the same point of the stride.
void Character::UpdateAimWalk()
{
    const MoveDir dir = AimWalkDir();
    if (aimClip != AimClip::hold || dir == aimWalkDir || !isSetPriorityAction)
        return;
    MODEL *m = Model();
    Animation *a = m ? m->GetAnimation() : nullptr;
    if (!a)
        return;
    const float phase = a->Player(0).GetPosition();
    const std::string name = AimActionName(AimClip::hold, dir);
    priorityAction.SetName(name.c_str());
    aimWalkDir = dir;
    priorityActionMoveSpd = dir == MoveDir::none ? 0.0f : 1.0f;
    if (!SetAction(priorityAction.name, priorityAction.tblend, priorityActionMoveSpd, priorityActionRotSpd))
        core.Trace("Character animation: not set aiming action: \"%s\"", priorityAction.name);
    a->Player(0).SetPosition(phase);
}

void Character::UpdateAiming(float dltTime)
{
    aim.update(dltTime);
    if (aim.step() != AimStep::none && aimClip == AimClip::none)
        DropAim(); // another action took over
    if (!IsFight() || isJump)
        PlayAimClip(aim.interrupt());
    const bool shot = aimShotPending;
    aimShotPending = false;
    const AimStep before = aim.step();
    const bool canStart = aim.step() == AimStep::none && aimHeld && CanStartAiming();
    PlayAimClip(aim.input(aimHeld, shot, canStart));
    if (before == AimStep::aiming && aim.step() == AimStep::shot)
        AimedShot();
    if (aim.step() == AimStep::aiming)
        aimTime += dltTime;
    else if (aim.step() != AimStep::start)
        aimTime = 0.0f;
    UpdateAimWalk();
}

// The end of an aim clip.
void Character::AimClipEnded(Animation *animation)
{
    const AimClip next = aim.clipEnded(CanAim());
    if (next == AimClip::hold && aimClip == AimClip::hold)
        return; // the clip loops: stopped here, the gun would go down and up again every round
    aimClip = AimClip::none;
    aimWalkDir = MoveDir::none;
    priorityAction.SetName(nullptr);
    animation->Player(0).Pause();
    animation->Player(0).SetPosition(1.0f);
    PlayAimClip(next);
}

// No clip lowers the gun: it is on the belt at once.
void Character::DropAim()
{
    aim.reset();
    core.Send_Message(blade, "l", MSG_BLADE_GUNBELT);
}

void Character::ResetAim()
{
    if (aimClip != AimClip::none)
        priorityAction.SetName(nullptr);
    DropAim();
    aimClip = AimClip::none;
    aimWalkDir = MoveDir::none;
    aimHeld = aimShotPending = false;
    fgtCurType = fgtSetType = fgt_none;
    fgtSetIndex = -1;
}

bool Character::StartAiming()
{
    aimHeld = true;
    return aim.step() != AimStep::none || CanStartAiming();
}

void Character::StopAiming()
{
    aimHeld = false;
}

bool Character::Shoot()
{
    if (aim.step() != AimStep::aiming)
        return false;
    aimShotPending = true;
    return true;
}

void Character::SetAimPoint(const glm::vec3 &point)
{
    aimPoint = point;
}

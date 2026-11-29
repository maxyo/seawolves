// Character: the fight mode and its change (fight_mode.hpp), as Caribbean Legend's engine does it; a character the
// scripts never give a musket only moves between peace and blade.
#include "character.h"

#include "core.h"
#include "shared/messages.h"

using namespace storm::location;

bool Character::SetFightMode(bool on, bool isPlayAni)
{
    return ChangeFightMode(on ? FightMode::blade : FightMode::peace, !on, isPlayAni);
}

bool Character::RequestFightMode(FightMode mode, bool playAnimation)
{
    return ChangeFightMode(mode, true, playAnimation);
}

bool Character::CanChangeFightMode() const
{
    return canChangeWeapon(isMusketSet, IsFight(), priorityAction.name != nullptr, isJump);
}

int32_t Character::PriorityMode() const
{
    return AttributesPointer ? static_cast<int32_t>(AttributesPointer->GetAttributeAsDword("PriorityMode", 1)) : 1;
}

// `given` false: a fight mode takes the weapon of PriorityMode.
bool Character::ChangeFightMode(FightMode mode, bool given, bool playAni)
{
    UpdateWeapons();
    // The raised gun goes down at once for a mode change; any other clip waits
    if (priorityAction.name && aim.step() == AimStep::aiming)
    {
        ResetAim();
        if (fightMode == FightMode::blade)
            core.Send_Message(blade, "l", MSG_BLADE_GUNBELT);
    }
    if (lockFightMode || isSwim || priorityAction.name)
        return IsFight();
    if (mode == fightMode)
        return IsFight();
    if (mode != FightMode::peace && !IsFightEnable())
        return IsFight();
    if (mode != FightMode::peace && !given)
    {
        mode = static_cast<FightMode>(PriorityMode());
        if (mode == fightMode)
            return IsFight();
    }
    if (mode == FightMode::blade && !IsSetBlade())
        return IsFight();
    if (mode == FightMode::musket && !isMusketSet)
        return IsFight();

    isNFHit = false;
    const bool old = IsFight();
    const bool setPriority = given && IsPlayer() && AttributesPointer;
    switch (mode)
    {
    case FightMode::peace:
        radius = radiusNrm;
        if (fightMode == FightMode::blade)
            DrawOrSheatheBlade(false, playAni);
        else
            DrawOrSheatheMusket(false, playAni);
        fgtCurType = fgtSetType = fgt_none;
        fgtCurIndex = fgtSetIndex = -1;
        break;
    case FightMode::blade:
        radius = radiusFgt;
        if (fightMode == FightMode::musket && playAni)
        {
            // The musket goes away first; its clip's event "Musket to blade" draws the blade
            toBlade = true;
            toMusket = false;
            if (!PlayModeClip(ModeClip::sheatheMusket))
            {
                MusketTo(false);
                RebuildActions(false, true);
                DrawOrSheatheBlade(true, true);
            }
            if (setPriority)
                AttributesPointer->SetAttributeUseDword("PriorityMode", 1);
            break;
        }
        if (fightMode == FightMode::musket)
        {
            MusketTo(false);
            RebuildActions(false, false);
        }
        DrawOrSheatheBlade(true, playAni);
        break;
    case FightMode::musket:
        radius = radiusFgt;
        if (fightMode == FightMode::blade && playAni)
        {
            toMusket = true;
            toBlade = false;
            if (!PlayModeClip(ModeClip::sheatheBlade))
            {
                BladeTo(false);
                DrawOrSheatheMusket(true, true);
            }
            if (setPriority)
                AttributesPointer->SetAttributeUseDword("PriorityMode", 2);
            break;
        }
        if (fightMode == FightMode::blade)
            BladeTo(false);
        DrawOrSheatheMusket(true, playAni);
        break;
    }
    core.Event("Character_ChangeFightMode", "ll", IsFight(), old);
    return IsFight();
}

void Character::DrawOrSheatheBlade(bool draw, bool playAni)
{
    if (!toMusket)
        fightMode = draw ? FightMode::blade : FightMode::peace;
    if (toBlade)
    {
        fightMode = FightMode::blade;
        toBlade = false;
    }
    if (playAni && PlayModeClip(draw ? ModeClip::drawBlade : ModeClip::sheatheBlade))
        return;
    BladeTo(draw);
}

void Character::DrawOrSheatheMusket(bool draw, bool playAni)
{
    if (!toBlade)
        fightMode = draw ? FightMode::musket : FightMode::peace;
    if (toMusket)
    {
        fightMode = FightMode::musket;
        toMusket = false;
    }
    if (playAni && PlayModeClip(draw ? ModeClip::drawMusket : ModeClip::sheatheMusket))
        return;
    MusketTo(draw);
    RebuildActions(draw, playAni);
}

bool Character::PlayModeClip(ModeClip clip)
{
    // On the move the clip of the wanted direction travels on at the engine's fixed speed.
    const MoveDir dir = directional && isMove ? wantDir : MoveDir::none;
    const bool run = dir != MoveDir::none && IsRun();
    // The clip that asked for this one (the first half of a switch) has done its part
    modeClip = ModeClip::none;
    if (!SetPriorityAction(modeClipAction(clip, dir, run).c_str()))
        return false;
    modeClip = clip;
    modeClipDir = dir;
    modeClipRun = run;
    priorityActionMoveSpd = modeClipSpeed(dir, run);
    priorityActionRotSpd = modeClipTurnSpeed(run);
    return true;
}

// While the mode change plays, the legs keep following the keys or the NPC's travel: the clip of the wanted direction
// and gait takes over at the same point of the change (CL's 0x14060f270, every frame of the change), and the stride
// goes on at full pace, so the walk or run after it needs no start clip.
void Character::FollowModeClip()
{
    if (!directional)
        return;
    const MoveDir dir = isMove ? wantDir : MoveDir::none;
    const bool run = dir != MoveDir::none && IsRun();
    stride.carry(dir);
    if (dir == modeClipDir && run == modeClipRun)
        return;
    MODEL *m = Model();
    Animation *a = m ? m->GetAnimation() : nullptr;
    if (!a)
        return;
    const std::string name = modeClipAction(modeClip, dir, run);
    if (!a->Player(1).SetAction(name.c_str()))
    {
        // As in CL, a change without the clip of this direction and gait ends there
        a->Player(1).SetAction(nullptr);
        core.Trace("Character %s: no mode change clip \"%s\"", characterID ? characterID : "?", name.c_str());
        priorityAction.SetName(nullptr);
        FinishModeClip();
        return;
    }
    a->Player(1).SetAction(nullptr);
    const float position = a->Player(0).GetPosition();
    modeClipDir = dir;
    modeClipRun = run;
    priorityActionMoveSpd = modeClipSpeed(dir, run);
    priorityActionRotSpd = modeClipTurnSpeed(run);
    priorityAction.SetName(name.c_str());
    if (!SetAction(priorityAction.name, 0.0f, priorityActionMoveSpd, priorityActionRotSpd, true))
        return;
    a->Player(0).SetPosition(position);
    animSpeed = PriorityAnimSpeed();
}

// Every event of the mode change clip makes sure the weapons are where the mode wants them; its end goes on to the
// second half of a blade / musket switch.
void Character::ModeClipEvent(bool ended, Animation *animation)
{
    switch (modeClip)
    {
    case ModeClip::drawBlade:
        if (fightMode == FightMode::blade)
            BladeTo(true);
        break;
    case ModeClip::sheatheBlade:
        if (fightMode == FightMode::peace || toMusket)
            BladeTo(false);
        break;
    case ModeClip::drawMusket:
        if (fightMode == FightMode::musket && !toBlade)
            MusketTo(true);
        break;
    case ModeClip::sheatheMusket:
        if (fightMode != FightMode::musket || toBlade)
            MusketTo(false);
        break;
    case ModeClip::none:
        return;
    }
    if (!ended)
        return;
    const ModeClip clip = modeClip;
    modeClip = ModeClip::none;
    modeClipDir = MoveDir::none;
    priorityAction.SetName(nullptr);
    animation->Player(0).Pause();
    animation->Player(0).SetPosition(1.0f);
    switch (clip)
    {
    case ModeClip::sheatheBlade:
        if (toMusket)
        {
            RebuildActions(true, true);
            DrawOrSheatheMusket(true, true);
        }
        break;
    case ModeClip::drawMusket:
        RebuildActions(fightMode == FightMode::musket, true);
        break;
    case ModeClip::sheatheMusket:
        if (toBlade)
        {
            RebuildActions(false, true);
            DrawOrSheatheBlade(true, true);
        }
        else
            RebuildActions(fightMode == FightMode::musket, true);
        break;
    default:
        break;
    }
}

// A mode change clip cut short (another priority action, StopFightAnimation, a lost model) finishes its change at once:
// otherwise the mode is a fight mode while the weapon stays on the belt and the stance in peace.
void Character::FinishModeClip()
{
    if (modeClip == ModeClip::none)
        return;
    const ModeClip clip = modeClip;
    modeClip = ModeClip::none;
    modeClipDir = MoveDir::none;
    core.Trace("Character %s: the fight mode clip %d was cut short; its weapon change is finished without it",
               characterID ? characterID : "?", static_cast<int>(clip));
    switch (clip)
    {
    case ModeClip::drawBlade:
        if (fightMode == FightMode::blade)
            BladeTo(true);
        break;
    case ModeClip::sheatheBlade:
        if (fightMode == FightMode::peace || toMusket)
            BladeTo(false);
        if (toMusket)
            DrawOrSheatheMusket(true, false);
        break;
    case ModeClip::drawMusket:
        if (fightMode == FightMode::musket && !toBlade)
            MusketTo(true);
        RebuildActions(fightMode == FightMode::musket, false);
        break;
    case ModeClip::sheatheMusket:
        if (fightMode != FightMode::musket || toBlade)
            MusketTo(false);
        if (toBlade)
        {
            RebuildActions(false, false);
            DrawOrSheatheBlade(true, false);
        }
        else
            RebuildActions(fightMode == FightMode::musket, false);
        break;
    case ModeClip::none:
        break;
    }
}

// The musket's own clip events; true when the event was one of them.
bool Character::ModeAnimationEvent(const char *eventName)
{
    if (storm::iEquals(eventName, "Musket to belt"))
        MusketTo(false);
    else if (storm::iEquals(eventName, "Musket to hand"))
        MusketTo(true);
    else if (storm::iEquals(eventName, "Musket to blade"))
    {
        if (toBlade)
        {
            RebuildActions(false, true);
            DrawOrSheatheBlade(true, true);
        }
    }
    else if (storm::iEquals(eventName, "Blade to musket"))
    {
        if (toMusket)
            DrawOrSheatheMusket(true, true);
    }
    else
        return false;
    return true;
}

void Character::BladeTo(bool hand)
{
    const int32_t msg = hand ? MSG_BLADE_HAND : MSG_BLADE_BELT;
    core.Send_Message(blade, "ll", msg, 0);
    core.Send_Message(blade, "ll", msg, 1);
}

void Character::MusketTo(bool hand)
{
    core.Send_Message(blade, "l", hand ? MSG_MUSKET_HAND : MSG_MUSKET_BELT);
}

// The default actions with or without the musket tag; the scripts set theirs on Event_SetAnimations.
void Character::RebuildActions(bool musket, bool replay)
{
    musketActions = musket;
    core.Event("Event_SetAnimations", "is", GetId(), musket ? kMusketTag.data() : "");
    if (replay)
    {
        curMove = nullptr;
        curIdleIndex = -1;
    }
    if (ATTRIBUTES *actions = AttributesPointer ? AttributesPointer->GetAttributeClass("actions") : nullptr)
        AttributeChanged(actions);
}

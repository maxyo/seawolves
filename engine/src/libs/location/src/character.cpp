//    Spirenkov Maxim aka Sp-Max Shaman, 2001
//

#ifdef STORM_TOUCH_UI
#ifdef STORM_TOUCH_UI
#include <platform/android_dialog_target.hpp>
#endif
#include <platform/android_movement.hpp>
#endif
#include "character.h"
#include "android_motion.hpp"
#include "characters_groups.h"
#include "fight_rules.hpp"
#include "land_messages.hpp"
#include "land_protocol.hpp"
#include "lights.h"

#include "debug-trap.h"
#include "geometry.h"
#include "sea_base.h"
#include "storm/render/effects.hpp"
#include "shared/messages.h"
#include "v_sound_service.h"

#include "core.h"
#include "math_inlines.h"
#include "string_compare.hpp"
#include "v_data.h"

#define CHARACTER_WAIT_AFTER_DEAD 6.0f //


#define CHARACTER_FIGHT_GUNBELT "To belt"
#define CHARACTER_FIGHT_GUNHAND "To hand"
#define CHARACTER_FIGHT_GUNFIRE "Fire"

#define CHARACTER_FIGHT_FIREANG 10.0f  // degrees

#define CHARACTER_DIALOG_ANG 30.0f // Maximum angle of dialogue

#define CHARACTER_SEA_NOTRUN 0.2f // The relative height at which the character cannot run
#define CHARACTER_SEA_MOVE 0.6f   // The relative height at which the character starts to move
#define CHARACTER_SEA_SWIM 0.8f   // The relative height at which the character begins to swim

#define CHARACTER_HIDE_DIST 0.5f // Distance to the camera at which to hide the character

#define CHARACTER_JUMPMAXTIME 5.0f // Maximum allowed fall time when jumping
#define CHARACTER_MAXJUMPPOINTS (sizeof(jumpTrack) / sizeof(glm::vec3))
#define CHARACTER_JUMP_TIMESTEP (CHARACTER_JUMPMAXTIME / CHARACTER_MAXJUMPPOINTS)

// Types of attacks
#define FGT_ATTACK_FAST "fast"
#define FGT_ATTACK_FORCE "force"
#define FGT_ATTACK_ROUND "round"
#define FGT_ATTACK_BREAK "break"
#define FGT_ATTACK_FEINT "feint"
#define FGT_ATTACK_PARRY "parry" // for breakout "hit_parry" boal

// Table of the possibility of changing one action by another
uint8_t Character::fightTbl[fgt_max][fgt_max] = {
    // Set type
    // nn afs afr ard abk aft aftc fr hatk hft hpr hrd hfr bk bkh bbr pry rcl stl str  //Current type
    {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1}, // fgt_none There is no fighting
    {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0}, // fgt_attack_fast Fast strike
    {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0}, // fgt_attack_force Bounce
    {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0}, // fgt_attack_round Circle Kick
    {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0}, // fgt_attack_break Trample
    {0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, // fgt_attack_feint Feint - Special trick
    {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0},
    // fgt_attack_feintc Continue feint in case of counterattack
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, // fgt_fire Pistol Shot
    {0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    // fgt_hit_attack The reaction of hitting a character putting him into stall
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, // fgt_hit_feint Reaction from a feint that puts him into stall
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    // fgt_hit_parry Reaction from a parry putting him into stall
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, // fgt_hit_round Reaction Knock Back with Round Hit
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    // fgt_hit_fire Reaction from a shot that puts him into stall
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0}, // fgt_block Saber Defense
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0}, // fgt_blockhit Saber protection
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, // fgt_blockbreak Punch block
    {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0},
    // fgt_parry Parry, a defensive move that brings the enemy into a stall
    {0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0}, // fgt_recoil Bounce back
    {0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0}, // fgt_strafe_l Bounce left
    {0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0}, // fgt_strafe_r Bounce right
};

const char *Character::fightNamesTbl[fgt_max] = {
    "fgt_none",          // There is no fighting
    "fgt_attack_fast",   // Quick hit
    "fgt_attack_force",  // Swipe
    "fgt_attack_round",  // Circular hit
    "fgt_attack_break",  // Piercing hit
    "fgt_attack_feint",  // Feint - special trick
    "fgt_attack_feintc", // Continuation of the feint in case of a counterattack
    "fgt_fire",          // Pistol shot
    "fgt_hit_attack",    // The reaction of hitting a character putting him into the stall
    "fgt_hit_feint",     // The reaction from the feint putting him into the stall
    "fgt_hit_parry",     // Parry reaction putting him into stall
    "fgt_hit_round",     // Knockback reaction from a circular hit
    "fgt_hit_fire",      // The reaction from the shot putting him into stall
    "fgt_block",         // Saber protection
    "fgt_blockhit",      // Saber protection
    "fgt_blockbreak",    // Punching the block
    "fgt_parry",         // Parry, a defensive move putting the opponent into a stall
    "fgt_recoil",        // Bounce back
    "fgt_strafe_l",      // Bounce to the left
    "fgt_strafe_r",      // Bounce right
};

Character::ActionCharacter::ActionCharacter()
{
    name = nullptr;
    tblend = 0.0f;
}

void Character::ActionCharacter::SetName(const char *_name)
{
    if (name)
        delete[] name;
    name = nullptr;
    if (_name && _name[0])
    {
        const int32_t l = strlen(_name) + 1;
        name = new char[l];
        memcpy(name, _name, l);
    }
}

void Character::ActionCharacter::ChangeName(const char *_name)
{
    if (!_name)
        return;
    SetName(_name);
}

void Character::ActionCharacter::ChangeName(const char *_name, bool musket)
{
    if (!_name)
        return;
    SetName(storm::location::actionInMode(_name, musket).c_str());
}

Character::ActionCharacter::~ActionCharacter()
{
    if (name)
        delete[] name;
    name = nullptr;
}

Character::ActionMove::ActionMove()
{
    speed = 0.0f;
    turnspd = 0.0f;
}

Character::ActionIdle::ActionIdle()
{
    p = 1.0f;
}

Character::ActionDead::ActionDead()
{
    ang = 0.0f;
}

Character::Blender::Blender()
{
    old = 0.0f;
    dlt = 0.0f;
    kTime = 0.0f;
    time = 1.0f;
}

void Character::Blender::Blend(float _old, float _new, float _time)
{
    old = _old;
    dlt = _new - _old;
    if (_time > 0.0f)
    {
        kTime = 1.0f / _time;
        time = 0.0f;
    }
    else
    {
        kTime = 1.0f;
        time = 1.0f;
    }
}

bool Character::Blender::Update(float dltTime)
{
    if (kTime <= 0.0f)
        return false;
    time += kTime * dltTime;
    if (time > 1.0f)
    {
        time = 1.0f;
        kTime = 0.0f;
    }
    return true;
}

float Character::Blender::Get() const
{
    return old + powf(time, 0.1f) * dlt;
}

Character::Detector::Detector(LocatorArray *_la)
{
    la = _la;
    lastLocator = -1;
    timeInLocator = 0.0f;
    lastEventTime = 0.0f;
}

// A door's zone (group "reload") is left only kReloadExitMargin m past its radius: the script keeps the door
// (characters_events.c chrWaitReloadLocator) and its «войти» action until the exit event, and a touch player
// who stops on seeing the button overshoots a small zone (a town gate: radius 1 m, crossed in 0.4 s at a run).
// Entering, and so an automatic reload, still takes the game's radius.
constexpr float kReloadExitMargin = 1.5f;

void Character::Detector::Check(float dltTime, Character *ch)
{
    auto *const location = ch->GetLocation();
    auto dist = 0.0f;
    static const int32_t reloadHash = LocatorArray::CalcHashString("reload");
    auto lIndex = la->FindNearesLocatorCl(ch->curPos.x, ch->curPos.y, ch->curPos.z, 1.0f, dist);
    if (lIndex < 0 && lastLocator >= 0 && la->CompareGroup("reload", reloadHash) &&
        la->InCylinder(lastLocator, ch->curPos.x, ch->curPos.y, ch->curPos.z, kReloadExitMargin, dist))
        lIndex = lastLocator;
    if (lIndex >= 0)
    {
        if (lastLocator >= 0)
        {
            timeInLocator += dltTime;
            if (lastLocator == lIndex)
            {
                if (lastEventTime > 1.0f)
                {
                    lastEventTime = 0.0f;
                    core.Event("Location_CharacterInLocator", "iissff", location->GetId(), ch->GetId(),
                               la->GetGroupName(), la->Name(lastLocator), dist, timeInLocator);
                }
                else
                    lastEventTime += dltTime;
                return;
            }
            core.Event("Location_CharacterExitFromLocator", "iissff", location->GetId(), ch->GetId(),
                       la->GetGroupName(), la->Name(lastLocator), dist, timeInLocator);
        }
        timeInLocator = 0.0f;
        lastEventTime = 0.0f;
        lastLocator = lIndex;
        core.Event("Location_CharacterEntryToLocator", "iissf", location->GetId(), ch->GetId(), la->GetGroupName(),
                   la->Name(lastLocator), dist);
    }
    else
    {
        if (lastLocator >= 0)
        {
            core.Event("Location_CharacterExitFromLocator", "iissf", location->GetId(), ch->GetId(), la->GetGroupName(),
                       la->Name(lastLocator), timeInLocator + dltTime);
            lastLocator = -1;
        }
    }
}

void Character::Detector::Exit(Character *ch)
{
    auto *const location = ch->GetLocation();

    if (lastLocator >= 0)
    {
        core.Event("Location_CharacterExitFromLocator", "iissf", location->GetId(), ch->GetId(), la->GetGroupName(),
                   la->Name(lastLocator), timeInLocator);
    }
    timeInLocator = 0.0f;
    lastEventTime = 0.0f;
    lastLocator = -1;
}

Character::RTuner::RTuner()
{
    alpha = 1.0f;
    chrAlpha = 1.0f;
    camAlpha = 1.0f;
    selected = 0.0f;
    character = nullptr;
    isVisible = true;
}

void Character::RTuner::Set(MODEL *model, VRenderer *rs)
{
    // The water where the character stands, for its wetness (a place with a sea; the renderer keeps the history).
    if (auto *sb = static_cast<SEA_BASE *>(core.GetEntityPointer(character->sea)))
    {
        const storm::render::EffectsCharacterWater water{.identity = reinterpret_cast<uintptr_t>(character),
                                                         .feet = character->curPos.y,
                                                         .height = character->height,
                                                         .water = sb->WaveXZ(character->curPos.x, character->curPos.z)};
        storm::render::SetEffectsCharacterWater(&water);
    }
    auto *n = model->GetNode(0);
    if (!n)
        return;
    if (n->GetTechnique()[0])
        return;
    if (alpha < 0.0f)
        alpha = 0.0f;
    if (alpha > 1.0f)
        alpha = 1.0f;
    if (chrAlpha < 0.0f)
        chrAlpha = 0.0f;
    if (chrAlpha > 1.0f)
        chrAlpha = 1.0f;
    if (camAlpha < 0.0f)
        camAlpha = 0.0f;
    if (camAlpha > 1.0f)
        camAlpha = 1.0f;
    auto a = camAlpha * chrAlpha * alpha * scriptAlpha;
    if (!isVisible)
        a = 0.0f;
    if (a < 0.5f)
        rs->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    if (a > 1.0f)
        a = 1.0f;
    if (selected < 0.0f)
        selected = 0.0f;
    if (selected > 1.0f)
        selected = 1.0f;
    const auto r = static_cast<int32_t>(0x40 * selected);
    const auto g = static_cast<int32_t>(0x10 * selected);
    const auto b = static_cast<int32_t>(0x10 * selected);
    rs->SetRenderState(D3DRS_TEXTUREFACTOR, (static_cast<uint32_t>(a * 255.0f) << 24) | (r << 16) | (g << 8) | b);
    if (selected > 0.0f)
    {
        if (a >= 1.0f)
        {
            n->SetTechnique("AnimationSelected");
        }
        else
        {
            n->SetTechnique("AnimationSelectedBlend");
        }
    }
    else
    {
        if (a >= 1.0f)
        {
            n->SetTechnique("Animation");
        }
        else
        {
            n->SetTechnique("AnimationBlend");
        }
    }
    if (auto *const location = character->GetLocation())
    {
        auto *ls = location->GetLights();
        if (ls)
            ls->SetLightsAt(character->curPos);
    }
}

void Character::RTuner::Restore(MODEL *model, VRenderer *rs)
{
    storm::render::SetEffectsCharacterWater(nullptr);
    if (auto *const location = character->GetLocation())
    {
        auto *ls = location->GetLights();
        if (ls)
            ls->UnsetLights();
    }
    auto *n = model->GetNode(0);
    if (!n)
        return;
    const auto *const chr = n->GetTechnique();
    if (*((uint32_t *)chr) != 'minA' || *((uint32_t *)(chr + 4)) != 'oita')
        return;
    n->SetTechnique("");
    rs->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
}

void Character::FadeVisual(float alpha, float seconds)
{
    visualFadeTarget = alpha;
    if (seconds > 0.0f)
        visualFadeRate = 1.0f / seconds;
    else
        tuner.scriptAlpha = alpha;
}

float Character::RTuner::GetAlpha() const
{
    auto a = camAlpha * chrAlpha * alpha * scriptAlpha;
    if (a > 1.0f)
        a = 1.0f;
    if (a < 0.0f)
        a = 0.0f;
    return a;
}

// Accept event
void Character::EventListener::Event(Animation *animation, int32_t index, int32_t eventID, AnimationEvent event)
{
    if (!animation || index != 0)
        return;
    const auto *const c = animation->Player(0).GetAction();
    if (!c)
        return;
    character->ActionEvent(c, animation, index, eventID, event);
}

// Accept event
void Character::EventListener::Event(Animation *animation, int32_t playerIndex, const char *eventName)
{
    if (!animation || !eventName || playerIndex != 0)
        return;
    character->ActionEvent(animation, playerIndex, eventName);
}

Character::Character()
{
    isPlayerEnemy = false;
    enemyBarsAlpha = 0.0f;
    isLookFromEyes = false;
    soundService = nullptr;
    currentNode = -1;
    tuner.character = this;
    loc_id = {};
    // Character sizes
    radiusNrm = 0.7f;
    radiusFgt = 1.5f;
    radius = radiusNrm;
    isDeleted = false;
    curPos = oldPos = grsPos = glm::vec3(0.0f);
    vy = 0.0f;
    ay = 0.0f;
    nay = 0.0f;
    turnDir = 0.0f;
    isTurnLock = false;
    height = 1.8f;
    // Actions
    turnSpeed = 1.0f;
    // Walking forward
    walk.SetName("walk");
    // Walking back
    backwalk.SetName("back walk");
    // Running forward
    run.SetName("run");
    // Running back
    backrun.SetName("back run");
    // Go up the stairs
    stsUp.SetName("stairs up");
    // Go down the stairs
    stsDown.SetName("stairs down");
    // Go up the stairs back
    stsUpBack.SetName("back stairs up");
    // Go down the stairs back
    stsDownBack.SetName("back stairs down");
    // Run up the stairs
    stsUpRun.SetName("run stairs up");
    // Run down the stairs
    stsDownRun.SetName("run stairs down");
    // Run up the stairs back
    stsUpRunBack.SetName("back run stairs up");
    // Run down the stairs back
    stsDownRunBack.SetName("back run stairs down");
    // Swim
    swim.SetName("swim");
    // Jump off
    jump.SetName("jump");
    fall.SetName("fall");
    fall_land.SetName("fall_land");
    fall_water.SetName("fall_water");
    // Reaction outside combat mode
    nfhit.SetName("HitNoFight");
    // Left turn action
    actionTurnL.SetName("turn left");
    // Right turn action
    actionTurnR.SetName("turn right");
    // Standing action
    actionIdle[0].SetName("idle_1");
    actionIdle[1].SetName("idle_2");
    actionIdle[2].SetName("idle_3");
    actionIdle[3].SetName("idle_4");
    actionIdle[4].SetName("idle_5");
    actionIdle[5].SetName("idle_6");
    actionIdle[6].SetName("idle_7");
    actionIdle[7].SetName("idle_8");
    actionIdle[8].SetName("idle_9");
    actionIdle[9].SetName("idle_10");
    actionIdle[10].SetName("idle_11");
    numActionIdles = 11;
    // Combat mode
    // Standing action in combat mode
    actionFightIdle[0].SetName("fight stand_1");
    actionFightIdle[1].SetName("fight stand_2");
    actionFightIdle[2].SetName("fight stand_3");
    actionFightIdle[3].SetName("fight stand_4");
    actionFightIdle[4].SetName("fight stand_5");
    actionFightIdle[5].SetName("fight stand_6");
    actionFightIdle[6].SetName("fight stand_7");
    numFightActionIdles = 7;
    // Walking forward in combat mode
    fightwalk.SetName("fight walk");
    // Walking back in combat mode
    fightbackwalk.SetName("fight back walk");
    // Running forward in combat mode
    fightrun.SetName("fight run");
    // Running back in combat mode
    fightbackrun.SetName("fight back run");
    // Death
    actionDead[0].SetName("death_citizen_1");
    actionDead[1].SetName("death_citizen_2");
    numActionDead = 2;
    actionFightDead[0].SetName("death_2");
    actionFightDead[1].SetName("death_2");
    actionFightDead[2].SetName("death_2");
    actionFightDead[3].SetName("death_2");
    numActionFightDead = 4;
    // Attacks Blocks Feints Parry
    char buf[64];
    for (int32_t i = 0; i < 4; i++)
    {
        sprintf_s(buf, sizeof(buf) - 1, "attack_fast_%i", i + 1);
        attackFast[i].SetName(buf);
        sprintf_s(buf, sizeof(buf) - 1, "attack_force_%i", i + 1);
        attackForce[i].SetName(buf);
        sprintf_s(buf, sizeof(buf) - 1, "attack_round_%i", i + 1);
        attackRound[i].SetName(buf);
        sprintf_s(buf, sizeof(buf) - 1, "attack_break_%i", i + 1);
        attackBreak[i].SetName(buf);
        sprintf_s(buf, sizeof(buf) - 1, "attack_feint_%i", i + 1);
        attackFeint[i].SetName(buf);
        sprintf_s(buf, sizeof(buf) - 1, "attack_feintc_%i", i + 1);
        attackFeintC[i].SetName(buf);
        sprintf_s(buf, sizeof(buf) - 1, "hit_attack_%i", i + 1);
        hit[i].SetName(buf);
        sprintf_s(buf, sizeof(buf) - 1, "parry_%i", i + 1);
        parry[i].SetName(buf);
    }
    numAttackFast = 3;
    numAttackForce = 4;
    numAttackRound = 2;
    numAttackBreak = 4;
    numAttackFeint = 4;
    numParry = 4;
    shot.SetName("Shot");
    numHits = 3;
    hitFeint.SetName("hit_feint");
    hitParry.SetName("hit_parry");
    hitRound.SetName("hit_round");
    hitFire.SetName("hit_fire");
    block.SetName("block");
    blockaxe.SetName("block_axe");
    blockhit.SetName("block_hit");
    blockaxehit.SetName("block_axe_hit");
    blockbreak.SetName("block_break");
    recoil.SetName("recoil");
    strafe_l.SetName("strafeleft");
    strafe_r.SetName("straferight");
    fgtCurType = fgtSetType = fgt_none;
    fgtCurIndex = fgtSetIndex = -1;
    isParryState = false;
    isFeintState = false;
    isRecoilState = false;
    isFireState = false;
    isMove = false;
    isBack = false;
    isRun = false;
    isRunDisable = false;
    isDialog = false;
    isTurn = 0.0f;
    isFightWOWps = false;
    movecs = 1.0f;
    curMove = nullptr;
    speed = 0.0f;
    turnspd = turnSpeed;
    chclass = 0.5f;
    fatigue = 0.0f;
    kSpd = 1.0f;
    kSpdCur = 1.0f;
    kSpdDlt = rand() * (0.1f / RAND_MAX) - 0.05f;
    numDetectors = 0;
    startColCharacter = 0;
    numColCharacter = 0;
    isSlide = false;
    liveValue = 0.0f;
    eventListener.character = this;
    ayStackPointer = 0;
    isResetAutoAction = true;
    isSetPriorityAction = false;
    deadName = nullptr;
    curIdleIndex = -1;
    isFired = true;
    isLockIdleForCamera = false;
    isSwim = false;
    swimChange = 0.0f;
    priorityActionMoveSpd = 0.0f;
    priorityActionRotSpd = 0.0f;
    isBladeSet = false;
    isGunSet = false;
    isJump = false;
    isJumpSnd = false;
    isEnableJump = false;
    jumpSound = SOUND_INVALID_ID;
    isNFHit = false;
    characterID = nullptr;
    lockMove = false;
    lockRotate = false;
    impulse = glm::vec3(0.0f);
    strafeMove = 0.0f;
    recoilWait = 0.0f;
    recoilLook = false;
    strafeWait = 0.0f;
    camRotWait = 0.0f;
    isMale = true;
    recoilSound = SOUND_INVALID_ID;
    soundStep = false;
    soundGrass = false;
    group[0] = 0;
    numTargets = 0;
    groupID = -1;
    lockFightMode = false;
    stepsRate = 0.0f;
    noBlendTime = 1.0f;
    isActiveState = false;
    strafeAngle = 0.0f;
    strafeVel = 0.0f;

    m_pcHandLightLocator = "Saber_hand";
    m_nHandLightID = -1;

    curHeadLookState = HeadLookState::dflt;
    headLookChrTarget = {};
    headLookPointTarget = glm::vec3(0.0f);
    curHeadAX = 0.0f;
    curHeadAY = 0.0f;
}

Character::~Character()
{
    auto *m = static_cast<MODEL *>(core.GetEntityPointer(mdl));
    if (m)
    {
        auto *a = m->GetAnimation();
        if (a)
        {
            a->SetEventListener(nullptr);
            if (eventId)
            {
                a->DelEvent(eventId);
            }
        }
    }

    auto *const location = GetLocation();
    // remove the source in hand
    // (none when every entity is erased at once, in any order: the lights can go before the character)
    if (auto *const lights = m_nHandLightID >= 0 && location && !isDeleted ? location->GetLights() : nullptr)
        lights->DelMovingLight(m_nHandLightID);
    m_nHandLightID = -1;

    // Removing from groups
    core.Send_Message(core.GetEntityId("CharactersGroups"), "si", "UnloadCharacter", GetId());

    // Analyzing detectors
    // Removing detectors
    for (int32_t i = 0; i < numDetectors; i++)
        delete detector[i];
    if (location && !isDeleted)
        location->supervisor.DelCharacter(this);
    core.EraseEntity(waterrings);
    core.EraseEntity(mdl);
    core.EraseEntity(blade);
    core.EraseEntity(sign);
    delete[] characterID;
}

bool Character::Init()
{
    auto *const location = GetLocation();
    if (!location)
        return false;
    effects = core.GetEntityId("LocationEffects");
    soundService = static_cast<VSoundService *>(core.GetService("SoundService"));
    // register our appearance in the location
    location->supervisor.AddCharacter(this);
    // The sea
    sea = core.GetEntityId("sea");
    // save the identifier
    const char *id = nullptr;
    if (AttributesPointer)
        id = AttributesPointer->GetAttribute("id");
    if (!id)
        id = "<none>";
    const int32_t len = strlen(id) + 1;
    characterID = new char[len];
    strcpy_s(characterID, len, id);
    // Add to the group
    core.Send_Message(core.GetEntityId("CharactersGroups"), "sis", "MoveCharacter", GetId(), group);
    SetSignModel();
    SetSignTechnique();
    return PostInit();
}

uint64_t Character::ProcessMessage(MESSAGE &message)
{
    if (message.GetCurrentFormatType() == 's')
    {
        return zPlaySound(message);
    }
    const auto messageID = message.Long();
    if (messageID == MSG_CHARACTER_EX_MSG)
    {
        return zExMessage(message);
    }
    if (deadName)
    {
        if (messageID == MSG_CHARACTER_GETPOS || messageID == MSG_CHARACTER_GETAY)
            return ProcessPositionMessage(messageID, message);
        if (liveValue >= 0)
        {
            if (messageID == MSG_CHARACTER_EXIT_FROM_LOCATION)
            {
                ExitFromLocation();
                DelSavePosition(false);
                return 1;
            }
        }
        return 0;
    }
    switch (messageID)
    {
    case MSG_CHARACTER_SETMODEL:
        return zLoadModel(message);
    case MSG_CHARACTER_GETMODEL:
        message.ScriptVariablePointer()->Set(mdl);
        return 1;
    case MSG_CHARACTER_GETPOS:
    case MSG_CHARACTER_GETAY:
        return ProcessPositionMessage(messageID, message);
    case MSG_CHARACTER_DIST2D:
        return zDistByCharacter(message, true);
    case MSG_CHARACTER_DIST3D:
        return zDistByCharacter(message, false);
    case MSG_CHARACTER_TELEPORT:
        return zTeleport(message, false);
    case MSG_CHARACTER_TELEPORT_AY:
        return zTeleport(message, true);
    case MSG_CHARACTER_TELEPORT_TO_LOCATOR:
        return zTeleportL(message);
    case MSG_CHARACTER_ADD_DETECTOR:
        return zAddDetector(message);
    case MSG_CHARACTER_DEL_DETECTOR:
        return zDelDetector(message);
    case MSG_CHARACTER_ENTRY_TO_LOCATION:
        return zEntry(message);
    case MSG_CHARACTER_EXIT_FROM_LOCATION:
        ExitFromLocation();
        DelSavePosition(false);
        return 1;
    case MSG_CHARACTER_TURNBYLOC:
        return zTurnByLoc(message);
    case MSG_CHARACTER_TURNBYCHR:
        return zTurnByChr(message);
    case MSG_CHARACTER_TURNBYPOINT:
        return zTurnByPoint(message);
    case MSG_CHARACTER_TURNAY:
        Turn(message.Float());
        return 1;
    case MSG_CHARACTER_TURNPUSH:
        if (ayStackPointer >= sizeof(ayStack) / sizeof(float))
            return 0;
        ayStack[ayStackPointer++] = nay;
        return 1;
    case MSG_CHARACTER_TURNPOP:
        if (ayStackPointer <= 0)
            return 0;
        Turn(ayStack[--ayStackPointer]);
        return 1;
    case MSG_CHARACTER_SETBLADE:
        return zSetBlade(message);
    case MSG_CHARACTER_SETGUN:
        return zSetGun(message);
    case MSG_CHARACTER_ACTIONPLAY:
        return zActionPlay(message);
    case MSG_CHARACTER_FINDNEAR:
        FindNearCharacters(message);
        return 1;
    case MSG_CHARACTER_VISIBLE:
        return CharactersVisibleTest(message);
    case MSG_CHARACTER_BLADEHAND:
        if (message.Long() == 0)
        {
            core.Send_Message(blade, "ll", MSG_BLADE_BELT, 0);
            core.Send_Message(blade, "ll", MSG_BLADE_BELT, 1);
        }
        else
        {
            core.Send_Message(blade, "ll", MSG_BLADE_HAND, 0);
            core.Send_Message(blade, "ll", MSG_BLADE_HAND, 1);
        }
        return 1;
    case MSG_CHARACTER_VIEWDAMAGE: {
        auto *const location = GetLocation();
        float hit = message.Float();
        float chp = message.Float();
        float mhp = message.Float();
        if (hit < 0.0f)
            hit = 0.0f;
        if (chp < 0.0f)
            chp = 0.0f;
        if (mhp < 0.0f)
            mhp = 0.0f;
        location->AddDamageMessage(curPos + glm::vec3(0.0f, height, 0.0f), hit, chp, mhp);
    }
        return 1;
    case MSG_CHARACTER_ISACTIONPLAYING: {
        auto *a = Model() ? Model()->GetAnimation() : nullptr;
        message.ScriptVariablePointer()->Set(
            static_cast<int32_t>(a && a->Player(0).IsPlaying() && a->Player(0).GetPosition() < 1.0f));
        return a != nullptr;
    }
    case MSG_CHARACTER_STOPACTION:
        if (auto *a = Model() ? Model()->GetAnimation() : nullptr)
            a->Player(0).Stop();
        return 1;
    case MSG_CHARACTER_SETACTIONLOOP: {
        const bool loop = message.Long() != 0;
        if (auto *a = Model() ? Model()->GetAnimation() : nullptr)
            a->Player(0).SetAutoStop(!loop);
        return 1;
    }
    case MSG_CHARACTER_SETMUS: {
        const std::string &name = message.String();
        isMusketSet = !name.empty();
        if (!core.GetEntityPointer(blade) && !(blade = core.CreateEntity("blade")))
            return 0;
        core.Send_Message(blade, "lis", MSG_MUS_SET, mdl, name.c_str());
        UpdateWeapons();
        return 1;
    }
    case MSG_CHARACTER_MUSHAND:
        core.Send_Message(blade, "l", message.Long() != 0 ? MSG_MUSKET_HAND : MSG_MUSKET_BELT);
        return 1;
    case MSG_CHARACTER_ISRUN:
        message.ScriptVariablePointer()->Set(static_cast<int32_t>(IsRun()));
        message.ScriptVariablePointer()->Set(static_cast<int32_t>(isMove));
        return 1;
    case MSG_CHARACTER_GETCURANIMATION: {
        auto *a = Model() ? Model()->GetAnimation() : nullptr;
        const char *action = a ? a->Player(0).GetAction() : nullptr;
        message.ScriptVariablePointer()->Set(std::string(action ? action : ""));
        return 1;
    }
    case MSG_CHARACTER_STOPSTRAFE:
        strafeMove = 0.0f;
        return 1;
    case MSG_CHARACTER_VIEWSTRPOS: {
        const auto view = storm::location::ReadViewText(message);
        GetLocation()->AddTextMessage(curPos + glm::vec3(0.0f, height, 0.0f) + view.offset, view.text, view.color);
        return 1;
    }
    case MSG_CHARACTER_SMOOTHDMG: {
        const float hpBefore = message.Float();
        const bool critical = message.Long() != 0;
        GetLocation()->GetOverheadHud().SmoothDamage(GetId(), hpBefore, critical);
        return 1;
    }
    case MSG_CHARACTER_ACTIVEHEAL:
        GetLocation()->GetOverheadHud().ActiveHeal(GetId());
        return 1;
    case MSG_CHARACTER_HEADLOOK_DEFAULT:
        curHeadLookState = HeadLookState::dflt;
        return 1;
    case MSG_CHARACTER_HEADLOOK_CAMERA:
        curHeadLookState = HeadLookState::camera;
        return 1;
    case MSG_CHARACTER_HEADLOOK_CHARACTER:
        curHeadLookState = HeadLookState::character;
        headLookChrTarget = message.EntityID();
        return 1;
    case MSG_CHARACTER_HEADLOOK_POINT: {
        curHeadLookState = HeadLookState::point;

        float x = message.Float();
        float y = message.Float();
        float z = message.Float();
        headLookPointTarget = glm::vec3(x, y, z);
    }
        return 1;
    default:
        return ChlProcessMessage(messageID, message);
    }
    return 0;
}

uint64_t Character::ProcessPositionMessage(int32_t messageID, MESSAGE &message)
{
    if (messageID == MSG_CHARACTER_GETAY)
    {
        message.ScriptVariablePointer()->Set(ay);
        return 1;
    }
    message.ScriptVariablePointer()->Set(curPos.x);
    message.ScriptVariablePointer()->Set(curPos.y);
    message.ScriptVariablePointer()->Set(curPos.z);
    return 1;
}

// Changing an attribute
uint32_t Character::AttributeChanged(ATTRIBUTES *apnt)
{
    if (deadName || liveValue < 0)
        return 0;
    if (!apnt || !apnt->GetThisName())
        return 0;
    if (storm::iEquals(apnt->GetThisName(), "model"))
    {
        SetSignModel();
    }
    else if (storm::iEquals(apnt->GetThisName(), "technique"))
    {
        SetSignTechnique();
    }
    else if (storm::iEquals(apnt->GetThisName(), "id") && apnt->GetParent() && !apnt->GetParent()->GetParent())
    {
        const char *id = apnt->GetThisAttr();
        if (!id)
            id = "<none>";
        delete[] characterID;
        const int32_t len = strlen(id) + 1;
        characterID = new char[len];
        strcpy_s(characterID, len, id);
    }
    else if (storm::iEquals(apnt->GetThisName(), "actions") && apnt->GetParent() && !apnt->GetParent()->GetParent())
    {
        // Reading move actions
        // Simple
        walk.ChangeName(apnt->GetAttribute("walk"));
        backwalk.ChangeName(apnt->GetAttribute("backwalk"));
        run.ChangeName(apnt->GetAttribute("run"));
        backrun.ChangeName(apnt->GetAttribute("backrun"));
        stsUp.ChangeName(apnt->GetAttribute("stsUp"));
        stsDown.ChangeName(apnt->GetAttribute("stsDown"));
        stsUpBack.ChangeName(apnt->GetAttribute("stsUpBack"));
        stsDownBack.ChangeName(apnt->GetAttribute("stsDownBack"));
        stsUpRun.ChangeName(apnt->GetAttribute("stsUpRun"));
        stsDownRun.ChangeName(apnt->GetAttribute("stsDownRun"));
        stsUpRunBack.ChangeName(apnt->GetAttribute("stsUpRunBack"));
        stsDownRunBack.ChangeName(apnt->GetAttribute("stsDownRunBack"));
        swim.ChangeName(apnt->GetAttribute("swim"));
        swimSprint.ChangeName(apnt->GetAttribute("swim_sprint"));
        nfhit.ChangeName(apnt->GetAttribute("HitNoFight"));
        // Reading turn actions
        actionTurnL.ChangeName(apnt->GetAttribute("turnLeft"));
        actionTurnR.ChangeName(apnt->GetAttribute("turnRight"));
        // read the actions of death
        ATTRIBUTES *at = apnt->FindAClass(apnt, "dead");
        if (at)
        {
            const int32_t num = at->GetAttributesNum();
            int32_t j = 0;
            for (int32_t i = 0; i < num && j < sizeof(actionDead) / sizeof(ActionDead); i++)
            {
                const char *iname = at->GetAttribute(i);
                if (!iname || !iname[0])
                    continue;
                if (j == 0)
                    actionDead[j++].ChangeName(iname);
                else
                    actionDead[j++].SetName(iname);
            }
            if (j < 1)
                j = 1;
            numActionDead = j;
        }
        // Reading simple standing actions
        at = apnt->FindAClass(apnt, "idle");
        if (at)
        {
            curIdleIndex = -1;
            const int32_t num = at->GetAttributesNum();
            int32_t j = 0;
            for (int32_t i = 0; i < num && j < sizeof(actionIdle) / sizeof(ActionIdle); i++)
            {
                const char *iname = at->GetAttribute(i);
                if (!iname || !iname[0])
                    continue;
                if (j == 0)
                    actionIdle[j++].ChangeName(iname);
                else
                    actionIdle[j++].SetName(iname);
            }
            if (j < 1)
                j = 1;
            numActionIdles = j;
        }
        // Reading actions in battle mode
        // Moving
        fightwalk.ChangeName(apnt->GetAttribute("fightwalk"), musketActions);
        fightbackwalk.ChangeName(apnt->GetAttribute("fightbackwalk"), musketActions);
        fightrun.ChangeName(apnt->GetAttribute("fightrun"), musketActions);
        fightbackrun.ChangeName(apnt->GetAttribute("fightbackrun"), musketActions);
        // Direct attacks
        ReadFightActions(apnt->FindAClass(apnt, "attack_fast"), attackFast, numAttackFast, true);
        ReadFightActions(apnt->FindAClass(apnt, "attack_force"), attackForce, numAttackForce, true);
        ReadFightActions(apnt->FindAClass(apnt, "attack_round"), attackRound, numAttackRound, true);
        ReadFightActions(apnt->FindAClass(apnt, "attack_break"), attackBreak, numAttackBreak, true);
        int32_t fnt1, fnt2;
        ReadFightActions(apnt->FindAClass(apnt, "attack_feint"), attackFeint, fnt1, true);
        ReadFightActions(apnt->FindAClass(apnt, "attack_feintc"), attackFeintC, fnt2, true);
        numAttackFeint = std::min(fnt1, fnt2);
        // The musket has no clips of its own for these
        ReadFightActions(apnt->FindAClass(apnt, "attack_block_bypass"), attackBlockBypass, numAttackBlockBypass, false);
        ReadFightActions(apnt->FindAClass(apnt, "attack_power_break"), attackPowerBreak, numAttackPowerBreak, false);
        ReadFightActions(apnt->FindAClass(apnt, "attack_power_round"), attackPowerRound, numAttackPowerRound, false);
        ReadFightActions(apnt->FindAClass(apnt, "hit_attack"), hit, numHits, true);
        ReadFightActions(apnt->FindAClass(apnt, "parry"), parry, numParry, true);
        // Shot
        // The scripts of Caribbean Legend leave the shot to the engine's name, the musket's in musket mode
        if (const char *scripted = apnt->GetAttribute("shot"))
            shot.SetName(scripted);
        else
            shot.SetName(musketActions ? (std::string("Shot") + std::string(storm::location::kMusketTag)).c_str() : "Shot");
        // Hits
        hitFeint.ChangeName(apnt->GetAttribute("hit_feint"), musketActions);
        hitParry.ChangeName(apnt->GetAttribute("hit_parry"), musketActions);
        hitRound.ChangeName(apnt->GetAttribute("hit_round"), musketActions);
        hitFire.ChangeName(apnt->GetAttribute("hit_shot"), musketActions);
        block.ChangeName(apnt->GetAttribute("block"), musketActions);
        blockaxe.ChangeName(apnt->GetAttribute("block_axe"));
        blockhit.ChangeName(apnt->GetAttribute("blockhit"), musketActions);
        blockaxehit.ChangeName(apnt->GetAttribute("blockaxehit"));
        ReadBlockBreaks(apnt);
        recoil.ChangeName(apnt->GetAttribute("recoil"), musketActions);
        strafe_l.ChangeName(apnt->GetAttribute("strafeleft"), musketActions);
        strafe_r.ChangeName(apnt->GetAttribute("straferight"), musketActions);
        // read the actions of death
        at = apnt->FindAClass(apnt, "fightdead");
        if (at)
        {
            const int32_t num = at->GetAttributesNum();
            int32_t j = 0;
            for (int32_t i = 0; i < num && j < sizeof(actionFightDead) / sizeof(ActionDead); i++)
            {
                const char *iname = at->GetAttribute(i);
                if (!iname || !iname[0])
                    continue;
                if (j == 0)
                    actionFightDead[j++].ChangeName(iname);
                else
                    actionFightDead[j++].SetName(iname);
            }
            if (j < 1)
                j = 1;
            numActionFightDead = j;
        }
        // Standing
        at = apnt->FindAClass(apnt, "fightidle");
        if (at)
        {
            const int32_t num = at->GetAttributesNum();
            int32_t j = 0;
            for (int32_t i = 0; i < num && j < sizeof(actionFightIdle) / sizeof(ActionIdle); i++)
            {
                const char *iname = at->GetAttribute(i);
                if (!iname || !iname[0])
                    continue;
                actionFightIdle[j++].ChangeName(iname, musketActions);
            }
            if (j < 1)
                j = 1;
            numFightActionIdles = j;
        }
        if (apnt->GetAttribute("forward_walk"))
        {
            if (!directional)
                directional = std::make_unique<DirectionalActions>();
            ReadDirectionalActions(apnt);
        }
        else if (directional)
        {
            curMove = nullptr;
            directional.reset();
            stride.reset();
        }
        // Updating parameters
        UpdateActionsData();
        // Updating the animation being played
        UpdateAnimation();
    }
    return 0;
}

void Character::SetSignModel()
{
    ATTRIBUTES *apnt = AttributesPointer->FindAClass(AttributesPointer, "quest.questflag.model");
    const char *signModelName = "";
    if (apnt)
    {
        signModelName = apnt->GetThisAttr();
    }
    if (!signModelName)
        signModelName = "";
    if (signName == signModelName)
    {
        return;
    }
    signName = signModelName;
    core.EraseEntity(sign);
    if (!signModelName[0])
    {
        return;
    }
    // Path to textures
    VGEOMETRY *gs = static_cast<VGEOMETRY *>(core.GetService("geometry"));
    if (gs)
        gs->SetTexturePath("quest_signs\\");
    // Path to the model
    std::string path = "quest_signs\\";
    path += signModelName;
    // Create and load the model
    if (!(sign = core.CreateEntity("modelr")))
    {
        if (gs)
            gs->SetTexturePath("");
        return;
    }
    if (!core.Send_Message(sign, "ls", MSG_MODEL_LOAD_GEO, path.c_str()))
    {
        if (gs)
            gs->SetTexturePath("");
        core.Trace("Quest sign model '%s' not loaded", path.c_str());
        return;
    }

    if (!signTechniqueName.empty())
    {
        core.Send_Message(sign, "ls", MSG_MODEL_SET_TECHNIQUE, signTechniqueName.c_str());
    }

    if (gs)
        gs->SetTexturePath("");
    core.AddToLayer(REALIZE, sign, 20000);
    signShown = true;
    core.AddToLayer(SUN_TRACE, sign, 10);
}

void Character::SetSignTechnique()
{
    // set technique
    ATTRIBUTES *pATechnique = AttributesPointer->FindAClass(AttributesPointer, "quest.questflag.technique");
    if (!pATechnique)
        return;

    if (!pATechnique->HasValue())
    {
        return;
    }
    const char *pcTechniqueName = pATechnique->GetThisAttr();
    if (signTechniqueName == pcTechniqueName)
        return;
    signTechniqueName = pcTechniqueName;

    core.Send_Message(sign, "ls", MSG_MODEL_SET_TECHNIQUE, pcTechniqueName);
}

// `musketClips`: the musket has its own of these clips (the name follows the fight mode).
void Character::ReadFightActions(ATTRIBUTES *at, ActionCharacter actions[4], int32_t &counter, bool musketClips)
{
    if (at)
    {
        const int32_t num = at->GetAttributesNum();
        int32_t j = 0;
        for (int32_t i = 0; i < num && j < 4; i++)
        {
            const char *iname = at->GetAttribute(i);
            if (!iname || !iname[0])
                continue;
            if (musketClips)
                actions[j++].ChangeName(iname, musketActions);
            else
                actions[j++].SetName(iname);
        }
        if (j < 1)
            j = 1;
        counter = j;
    }
    else
    {
        counter = 1;
    }
}

// The broken block: one clip (actions.blockbreak), or groups of clips per variant.
void Character::ReadBlockBreaks(ATTRIBUTES *actions)
{
    static constexpr const char *groups[storm::location::kBlockBreaks] = {"blockbreak", "blockbreak_back",
                                                                         "blockbreak_bypass", "blockbreak_fire"};
    ATTRIBUTES *front = actions->FindAClass(actions, groups[0]);
    for (auto &n : numBlockBreaks)
        n = 0;
    if (!front || front->GetAttributesNum() == 0)
    {
        blockbreak.ChangeName(actions->GetAttribute("blockbreak"), musketActions);
        return;
    }
    for (size_t k = 0; k < storm::location::kBlockBreaks; k++)
    {
        ATTRIBUTES *group = actions->FindAClass(actions, groups[k]);
        const uint32_t num = group ? group->GetAttributesNum() : 0;
        for (uint32_t i = 0; i < num && numBlockBreaks[k] < 4; i++)
            if (const char *name = group->GetAttribute(i); name && name[0])
                blockBreaks[k][numBlockBreaks[k]++].ChangeName(name, musketActions);
    }
}

const Character::ActionCharacter &Character::BlockBreakClip(int32_t kind)
{
    if (kind < 0 || static_cast<size_t>(kind) >= storm::location::kBlockBreaks || numBlockBreaks[kind] == 0)
        return blockbreak;
    return blockBreaks[kind][blockBreakBags[kind].take(numBlockBreaks[kind], static_cast<uint32_t>(rand()))];
}

// Character model

MODEL *Character::Model() const
{
    return static_cast<MODEL *>(core.GetEntityPointer(mdl));
}

// Move model to point x, y, z
bool Character::Teleport(float x, float y, float z)
{
    auto *const location = GetLocation();
    // Model
    isJump = false;
    MODEL *man = Model();
    if (!man)
        return false;
    // New coordinates
    storm::math::pos(man->mtx) = glm::vec3(x, y, z);
    curPos = oldPos = grsPos = glm::vec3(x, y, z);
    vy = 0.0f;
    float bearingY;
    currentNode = location->GetPtcData().FindNode(curPos, bearingY);
    if (curPos.y < bearingY)
        curPos.y = bearingY;
    CharacterTeleport();
    return true;
}

// Move the model to point x, y, z and direct along ay
bool Character::Teleport(float x, float y, float z, float ay)
{
    auto *const location = GetLocation();
    // Model
    isJump = false;
    MODEL *man = Model();
    if (!man)
        return false;
    // New coordinates
    man->mtx = storm::math::eulerMatrix(0.0f, ay, 0.0f, x, y, z);
    curPos = oldPos = grsPos = glm::vec3(x, y, z);
    vy = 0.0f;
    Turn(ay);
    this->ay = nay;
    float bearingY;
    currentNode = location->GetPtcData().FindNode(curPos, bearingY);
    if (curPos.y < bearingY)
        curPos.y = bearingY;
    CharacterTeleport();
    return true;
}

// Move model to locator
bool Character::Teleport(const char *group, const char *locator, bool force)
{
    auto *const location = GetLocation();
    if (!group || !group[0] || !locator || !locator[0])
        return false;
    LocatorArray *la = location->FindLocatorsGroup(group);
    if (!la)
        return false;
    const int32_t li = la->FindByName(locator);
    if (li < 0)
        return false;
    glm::mat4 mtx;
    if (!la->GetLocatorPos(li, mtx))
        return false;
    // looking for the angle of rotation along Y
    double vz = storm::math::vz(mtx).z;
    const double vx = storm::math::vz(mtx).x;
    const double l = vx * vx + vz * vz;
    if (l > 0.0000001)
    {
        // Calculating angles
        vz = acos(vz / sqrt(l));
    }
    else
        vz = l;
    if (vx < 0)
        vz = -vz;

    const glm::vec3 pos = storm::math::pos(mtx);
    if (storm::location::landFacts().holdsSeats && storm::iEquals(group, "sit") &&
        !(AttributesPointer && AttributesPointer->FindAClass(AttributesPointer, "questSeat")))
    {
        if (heldSeat.empty())
            ignoreCollisionBeforeSeat = ignoreCollision;
        heldSeat = locator;
        ignoreCollision = true;
        return Teleport(pos.x, pos.y, pos.z, static_cast<float>(vz));
    }
    ReleaseSeat();

    // see if we can put the character in this locator
    float bearingY;
    if (!force && currentNode >= 0 && location->GetPtcData().FindNode(pos, bearingY) < 0)
    {
        core.Trace("Character Teleport Error: Locator is outside navigation patch: %s, %s", group, locator);
        return false;
    }
    if (location->supervisor.CheckPosition(pos.x, pos.y, pos.z, this))
        return Teleport(pos.x, pos.y, pos.z, static_cast<float>(vz));

    // someone is standing nearby, trying to find a point along a small radius
    const float radius = 1.75f;
    for (int32_t i = 0; i < 10; i++)
    {
        const float ang = static_cast<float>(i) / 9.0f * PIm2;
        const float x = radius * sinf(ang);
        const float z = radius * cosf(ang);

        // check if there is a patch here
        glm::vec3 src = glm::vec3(pos.x + x, pos.y + 2.0f, pos.z + z);
        glm::vec3 dst = glm::vec3(pos.x + x, pos.y - 2.0f, pos.z + z);
        const float k = location->GetPtcData().Trace(src, dst);
        // if there is no patch, then the next iteration
        if (k > 1.0f)
            continue;
        // if the point is free - teleport there
        const glm::vec3 pnt = src + (dst - src) * k + glm::vec3(0.0f, 0.01f, 0.0f);
        if (location->supervisor.CheckPosition(pnt.x, pnt.y, pnt.z, this))
            return Teleport(pnt.x, pnt.y, pnt.z, static_cast<float>(vz));
    }

    core.Trace("Character Teleport Error: Can't find free place near locator: %s, %s", group, locator);
    return Teleport(pos.x, pos.y, pos.z, static_cast<float>(vz));
}

// Set loading positions
void Character::SetSavePosition()
{
    if (!AttributesPointer)
        return;
    ATTRIBUTES *at = AttributesPointer->CreateSubAClass(AttributesPointer, "saveposition");
    at->SetAttributeUseFloat("x", curPos.x);
    at->SetAttributeUseFloat("y", curPos.y);
    at->SetAttributeUseFloat("z", curPos.z);
    at->SetAttributeUseFloat("ay", ay);
    at = at->CreateSubAClass(at, "savedata");
    SetSaveData(at);
}

// Delete positions for loading
void Character::DelSavePosition(bool isTeleport)
{
    if (!AttributesPointer)
        return;

    ATTRIBUTES *aPosLocator = AttributesPointer->FindAClass(AttributesPointer, "location");
    if (aPosLocator)
    {
        const char *pcLocGroupName = aPosLocator->GetAttribute("group");
        if (pcLocGroupName && storm::iEquals(pcLocGroupName, "sit"))
            isTeleport = false;
    }

    ATTRIBUTES *at = AttributesPointer->FindAClass(AttributesPointer, "saveposition");
    if (at)
    {
        if (isTeleport)
        {
            curPos.x = at->GetAttributeAsFloat("x", curPos.x);
            curPos.y = at->GetAttributeAsFloat("y", curPos.y);
            curPos.z = at->GetAttributeAsFloat("z", curPos.z);
            ay = at->GetAttributeAsFloat("ay", ay);
            Teleport(curPos.x, curPos.y, curPos.z, ay);
            GetSaveData(at->FindAClass(at, "savedata"));
        }
        AttributesPointer->DeleteAttributeClassX(at);
    }
}

void Character::ReleaseSeat()
{
    if (heldSeat.empty())
        return;
    heldSeat.clear();
    ignoreCollision = ignoreCollisionBeforeSeat;
}

// Character commands

// To go
void Character::StartMove(bool isBack)
{
    if (priorityAction.name)
        return;
    isMove = true;
    this->isBack = isBack;
    wantDir = isBack ? storm::location::MoveDir::back : storm::location::MoveDir::forward;
}

// Stay
void Character::StopMove()
{
    if (!LegsFollowInput())
        return;
    isMove = false;
}

// Guide the character with the vector
void Character::Turn(float dx, float dz)
{
    const double vx = dx;
    double vz = dz;
    const double l = vx * vx + vz * vz;
    if (l <= 0.0)
        return;
    vz = acos(vz / sqrt(l));
    if (vx < 0)
        vz = -vz;
    Turn(static_cast<float>(vz));
}

// Guide the character with the angle
void Character::Turn(float _ay)
{
    if (isTurnLock)
        return;
    const float pi = 3.14159265359f;
    nay = _ay;
    nay -= static_cast<int32_t>(nay / pi) * 2.0f * pi;
    if (nay - ay > pi)
        ay += 2 * pi;
    if (nay - ay < -pi)
        ay -= 2 * pi;
    if (fabs(nay - ay) > 0.00001f)
    {
        if (ay < nay)
            turnDir = 1.0f;
        else
            turnDir = -1.0f;
    }
}

void Character::Face(float angle)
{
    Turn(angle);
    ay = nay;
    if (MODEL *const model = Model())
        model->mtx = storm::math::eulerMatrix(0.0f, ay, 0.0f, curPos.x, curPos.y, curPos.z);
}

// Set running mode
void Character::SetRunMode(bool _isRun)
{
    if (priorityAction.name)
        return;
    isRun = _isRun;
}

// Check if can switch to combat mode
bool Character::IsFightEnable() const
{
    // Ask the script about the possibility of shooting
    VDATA *vd = core.Event("Location_CharacterIsFight", "i", GetId());
    int32_t res = 0;
    if (vd && vd->Get(res))
    {
        if (!res)
            return false;
    }
    else
    {
        return true;
    }
    return true;
}

// At the moment, there is a choice of a target for a shot (by the player)
bool Character::IsFireFindTarget() const
{
    if (!priorityAction.name)
        return false;
    if (IsShotAction(priorityAction.name))
        return !isFired;
    return false;
}

// to attack
void Character::Attack(Character *enemy, FightAction type)
{
    if (priorityAction.name)
        return;
    if (isSwim)
        return;
    if (!IsFight())
        return;
    if (type < fgt_attack_fast || type > fgt_attack_feintc)
        return;
    if (enemy)
    {
        enemyAttack = enemy->GetId();
        const float dx = enemy->curPos.x - curPos.x;
        const float dz = enemy->curPos.z - curPos.z;
        float cs = dx * dx + dz * dz;
        Turn(dx, dz);
        isTurnLock = true;
        /*
        if(cs > 0.0f)
        {
          float cdx = sinf(ay);
          float cdz = cosf(ay);
          cs = (cdx*dx + cdz*dz)/sqrtf(cs);
          static float csang = cosf(60.0f*3.141592654f/180.0f);
          if(cs >= csang)
          {
            Turn(dx, dz);
            isTurnLock = true;
          }
        }*/
    }
    else
        memset(&enemyAttack, 0, sizeof(enemyAttack));
    VDATA *res = nullptr;
    const char *aname = nullptr;
    switch (type)
    {
    case fgt_attack_fast:
        aname = FGT_ATTACK_FAST;
        fgtSetIndex = rand() % numAttackFast;
        break;
    case fgt_attack_force:
        aname = FGT_ATTACK_FORCE;
        ObstacleZone zone[4];
        // lunge 1
        zone[0].use = true;
        zone[0].x = 0.f;
        zone[0].z = 1.f;
        zone[0].dw = 0.001f;
        // lunge 2
        zone[1].use = true;
        zone[1].x = 0.f;
        zone[1].z = 1.f;
        zone[1].dw = 0.001f;
        // lunge 3
        zone[2].use = true;
        zone[2].x = 0.f;
        zone[2].z = 1.f;
        zone[2].dw = 0.001f;
        // lunge 4
        zone[3].use = true;
        zone[3].x = 0.f;
        zone[3].z = 1.f;
        zone[3].dw = 0.001f;
        fgtSetIndex = GetRandomIndexByObstacle(zone, 4);
        // if the attack on the spade is behind the patch, then we make a quick blow, not a lunge
        if (fgtSetIndex < 0)
        {
            type = fgt_attack_fast;
            aname = FGT_ATTACK_FAST;
            fgtSetIndex = rand() % numAttackFast;
        }
        break;
    case fgt_attack_round:
        aname = FGT_ATTACK_ROUND;
        fgtSetIndex = rand() % numAttackRound;
        break;
    case fgt_attack_break:
        aname = FGT_ATTACK_BREAK;
        fgtSetIndex = rand() % numAttackBreak;
        break;
    case fgt_attack_feint:
        aname = FGT_ATTACK_FEINT;
        fgtSetIndex = rand() % numAttackFeint;
        break;
    case fgt_attack_feintc:
        fgtSetType = fgt_attack_feintc; // fix boal
        // fgtCurType =
        if (fgtCurIndex >= 0 && fgtCurIndex < numAttackFeint)
        {
            fgtSetIndex = fgtCurIndex;
        }
        else
        {
            fgtSetIndex = rand() % numAttackFeint;
        }
        return; // fix boal
        break;
    default:
        fgtSetType = fgt_none;
        fgtSetIndex = -1;
        return;
    }
    if (aname) //~!~
    {
        res = core.Event("ChrAttackAction", "is", GetId(), aname);
        if (res)
        {
            int32_t isEnable = 1;
            if (res->Get(isEnable))
            {
                if (!isEnable)
                {
                    res = nullptr;
                }
            }
            else
            {
                res = nullptr;
            }
        }
    }
    if (res)
    {
        fgtSetType = type;
        attackHitDone = false;
        specialAttack = ChooseSpecialAttack(enemy, aname);
    }
    else
    {
        fgtSetType = fgt_none;
        fgtSetIndex = -1;
    }
}

const Character::ActionCharacter *Character::ChooseSpecialAttack(Character *enemy, const char *type)
{
    const bool targetBlocks = enemy && (enemy->fgtCurType == fgt_block || enemy->fgtCurType == fgt_blockhit);
    const auto special = storm::location::fightRules().Special(
        type, targetBlocks,
        [&](const char *event) -> std::optional<int32_t> {
            int32_t answer;
            if (VDATA *vd = core.Event(event, "iis", GetId(), enemy->GetId(), type); vd && vd->Get(answer))
                return answer;
            return std::nullopt;
        },
        [&](const char *event) -> std::optional<int32_t> {
            int32_t answer;
            if (VDATA *vd = core.Event(event, "i", GetId()); vd && vd->Get(answer))
                return answer;
            return std::nullopt;
        });
    const auto pick = [](const ActionCharacter *group, int32_t count) -> const ActionCharacter * {
        return count > 0 ? &group[rand() % count] : nullptr;
    };
    switch (special)
    {
    case storm::location::SpecialAttack::BlockBypass:
        return pick(attackBlockBypass, numAttackBlockBypass);
    case storm::location::SpecialAttack::PowerBreak:
        return pick(attackPowerBreak, numAttackPowerBreak);
    case storm::location::SpecialAttack::PowerRound:
        return pick(attackPowerRound, numAttackPowerRound);
    case storm::location::SpecialAttack::None:
        break;
    }
    return nullptr;
}

void Character::PushByShot(Character *victim)
{
    glm::vec3 away = victim->curPos - curPos;
    away.y = 0.0f;
    const float distance = glm::length(away);
    const float speed = storm::location::fightRules().FireRepulse(distance, [&](const char *event) -> std::optional<float> {
        float answer;
        if (VDATA *vd = core.Event(event, "ii", GetId(), victim->GetId()); vd && vd->Get(answer))
            return answer;
        return std::nullopt;
    });
    if (speed > 0.0f && distance > 0.0f)
        victim->impulse += away / distance * speed;
}

// Block
void Character::Block()
{
    if (isSwim)
        return;
    if (!IsFight())
        return;
    if (fgtCurType != fgt_blockhit && fgtSetType != fgt_blockhit && fgtCurType != fgt_blockbreak &&
        fgtSetType != fgt_blockbreak)
    {
        // Already blocking that way: nothing to do, the clip goes on; callers block every frame.
        const auto dir = static_cast<int32_t>(BlockDir()); // 0: standing
        if (fgtCurType == fgt_block && fgtCurIndex == dir)
            return;
        if (FightsByNewerModel() && !blockRaising && fgtCurType != fgt_block)
            blockRaising = true;
        fgtSetType = fgt_block;
        fgtSetIndex = dir;
        isTurnLock = false;
    }
}

// Parry
void Character::Parry()
{
    if (priorityAction.name)
        return;
    if (isSwim)
        return;
    if (!IsFight())
        return;
    fgtSetType = fgt_parry;

    ObstacleZone zone[4];
    // moving to the left
    zone[0].use = true;
    zone[0].x = -1.f;
    zone[0].z = 0.f;
    zone[0].dw = 0.5f;
    // moving to the right block from above
    zone[1].use = true;
    zone[1].x = 1.f;
    zone[1].z = 0.f;
    zone[1].dw = 0.5f;
    // move to the right block from the bottom
    zone[2].use = true;
    zone[2].x = 1.f;
    zone[2].z = 0.f;
    zone[2].dw = 0.5f;
    // no moving - on the spot
    zone[3].use = true;
    zone[3].x = 0.f;
    zone[3].z = 0.f;
    zone[3].dw = 0.5f;
    fgtSetIndex = GetRandomIndexByObstacle(zone, 4);
    if (fgtSetIndex < 0)
        fgtSetIndex = 3;

    isTurnLock = false;
}

// Rebound
void Character::Recoil()
{
    if (priorityAction.name)
        return;
    if (isSwim)
        return;
    if (!IsFight())
        return;
    if (recoilWait > 0.0f)
        return;
    if (!GetLocation()->IsSwimming())
        return;
    VDATA *res = core.Event("ChrCheckEnergy", "is", GetId(), "recoil");
    int32_t isActionPossible = 1;
    if (res)
    {
        res->Get(isActionPossible);
    }
    if (isActionPossible)
    {
        fgtSetType = fgt_recoil;
        fgtSetIndex = 0;
        recoilWait = kRecoilDelay;
        isTurnLock = false;
    }
    else
    {
        fgtSetType = fgt_none;
        fgtSetIndex = -1;
    }
}

// Jump left
void Character::StrafeLeft()
{
    if (priorityAction.name)
        return;
    if (isSwim)
        return;
    if (strafeWait > 0.0f)
        return;
    if (!GetLocation()->IsSwimming())
        return;
    VDATA *res = core.Event("ChrCheckEnergy", "is", GetId(), "strafe_l");
    int32_t isActionPossible = 1;
    if (res)
    {
        res->Get(isActionPossible);
    }
    if (isActionPossible)
    {
        fgtSetType = fgt_strafe_l;
        fgtSetIndex = 0;
        strafeWait = 0.8f;
        isTurnLock = false;
    }
    else
    {
        fgtSetType = fgt_none;
        fgtSetIndex = -1;
    }
}

// Jump right
void Character::StrafeRight()
{
    if (priorityAction.name)
        return;
    if (isSwim)
        return;
    if (strafeWait > 0.0f)
        return;
    if (!GetLocation()->IsSwimming())
        return;
    VDATA *res = core.Event("ChrCheckEnergy", "is", GetId(), "strafe_r");
    int32_t isActionPossible = 1;
    if (res)
    {
        res->Get(isActionPossible);
    }
    if (isActionPossible)
    {
        fgtSetType = fgt_strafe_r;
        fgtSetIndex = 0;
        strafeWait = 0.8f;
        isTurnLock = false;
    }
    else
    {
        fgtSetType = fgt_none;
        fgtSetIndex = -1;
    }
}

// Feint
void Character::Hit(FightAction type, storm::location::BlockBreak breakKind)
{
    /*
    entid_t eid;
    if(storm::iEquals(characterID, "Blaze"))
    {
      core.FindClass(&eid, "ILogAndActions", 0);
    }
    char sbuf[256];
    sprintf_s(sbuf, "Hit! cur act: %s", fightNamesTbl[fgtCurType]);
    core.Send_Message(eid, "lls", 45020, false, sbuf);
    //*/
    if (aimClip != storm::location::AimClip::none)
        return PlayAimClip(aim.struck());
    if (priorityAction.name)
        return;
    if (isSwim)
        return;
    // Hit kinds are numbered as HitKind.
    static_assert(fgt_hit_attack == static_cast<int32_t>(storm::location::HitKind::attack) &&
                  fgt_hit_feint == static_cast<int32_t>(storm::location::HitKind::feint) &&
                  fgt_hit_parry == static_cast<int32_t>(storm::location::HitKind::parry) &&
                  fgt_hit_round == static_cast<int32_t>(storm::location::HitKind::round) &&
                  fgt_hit_fire == static_cast<int32_t>(storm::location::HitKind::fire) &&
                  fgt_blockbreak == static_cast<int32_t>(storm::location::HitKind::blockBreak));
    // a block still being raised does not hold yet
    const bool blocking = (fgtCurType == fgt_block || fgtCurType == fgt_blockhit) && !BlockStillRising();
    if (FightsByNewerModel() && !hitStun.Take(type, blocking))
        return;
    isNFHit = false;
    {
        if (!IsDead())
        {
            isNFHit = true;
        }
    }
    impulse = glm::vec3(0.0f);
    const bool restBlockBreak = (fgtSetType == fgt_blockbreak);
    const int32_t restBreakKind = fgtSetIndex;
    switch (type)
    {
    case fgt_hit_attack:
        if (!blocking)
        {
            HitChild(false);
            if (fgtSetType < fgt_hit_attack)
            {
                fgtSetType = fgt_hit_attack;
                fgtSetIndex = rand() % numHits;
            }
        }
        else
        {
            HitChild(true);
            fgtSetType = fgt_blockhit;
            fgtSetIndex = 0;
        }
        break;
    case fgt_hit_round:
        if (!blocking)
        {
            HitChild(false);
            fgtSetType = fgt_hit_round;
            fgtSetIndex = 0;
        }
        else
        {
            HitChild(true);
            fgtSetType = fgt_blockhit;
            fgtSetIndex = 0;
        }
        break;
    case fgt_blockbreak:
        if (!blocking)
        {
            HitChild(false);
            fgtSetType = fgt_hit_attack;
            fgtSetIndex = rand() % numHits;
        }
        else
        {
            HitChild(true);
            fgtSetType = fgt_blockbreak;
            fgtSetIndex = static_cast<int32_t>(breakKind);
        }
        break;
    case fgt_hit_feint:
        HitChild(false);
        fgtSetType = fgt_hit_feint;
        fgtSetIndex = 0;
        break;
    case fgt_hit_parry:
        HitChild(true);
        fgtSetType = fgt_hit_parry;
        fgtSetIndex = 0;
        break;
    case fgt_hit_fire:
        if (blocking &&
            numBlockBreaks[static_cast<size_t>(storm::location::BlockBreak::fire)] > 0)
        {
            // a shot breaks the block of a character whose scripts give it the broken block for a shot
            HitChild(true);
            fgtSetType = fgt_blockbreak;
            fgtSetIndex = static_cast<int32_t>(storm::location::BlockBreak::fire);
            break;
        }
        HitChild(false);
        fgtSetType = fgt_hit_fire;
        fgtSetIndex = 0;
        break;
    default:
        HitChild(false);
        fgtSetType = fgt_hit_attack;
        fgtSetIndex = rand() % numHits;
    }
    if (restBlockBreak)
    {
        fgtSetType = fgt_blockbreak;
        fgtSetIndex = restBreakKind;
    }
}

float Character::StunIcon() const
{
    return FightsByNewerModel() ? hitStun.Icon() : 0.0f;
}

// Shot
void Character::Fire()
{
    if (priorityAction.name)
        return;
    if (isSwim)
        return;
    if (!IsGunLoad())
        return;
    if (!GetLocation()->IsSwimming())
        return;
    // set the action of shooting
    fgtSetType = fgt_fire;
    fgtSetIndex = 0;
}

// Check if the gun is loaded
bool Character::IsGunLoad() const
{
    // In musket mode the musket fires
    if (!isGunSet && fightMode != storm::location::FightMode::musket)
        return false;
    if (!IsFight() || liveValue < 0 || deadName)
        return false;
    return ScriptsAllowFire();
}

// Death
void Character::Dead()
{
    if (deadName)
        return;
    DelSavePosition(false);
    int32_t num = numActionDead;
    ActionDead *dead = actionDead;
    if (IsFight())
    {
        num = numActionFightDead;
        dead = actionFightDead;
    }
    Assert(num);
    Assert(dead);
    // spread weights depending on the direction
    const float _ay = ay;
    auto *const location = GetLocation();
    for (int32_t i = 0; i < num; i++)
    {
        ay = _ay + dead[i].ang;
        auto fnd = location->supervisor.FindCharacters(this, 2.0f, 0.0f, 0.0f);
        if (!fnd.empty())
            dead[i].p *= 0.1f;
        const float cs = cosf(dead[i].ang);
        const float sn = sinf(dead[i].ang);
        glm::vec3 p = curPos + glm::vec3(0.0f, 0.5f, 0.0f);
        if (!location->VisibleTest(p, p + glm::vec3(cs, 0.0f, sn)))
            dead[i].p *= 0.5f;
        p += glm::vec3(sn * 0.5f, 0.0f, -cs * 0.5f);
        if (!location->VisibleTest(p, p + glm::vec3(cs, 0.0f, sn)))
            dead[i].p *= 0.5f;
        p -= glm::vec3(sn * 1.0f, 0.0f, -cs * 1.0f);
        if (!location->VisibleTest(p, p + glm::vec3(cs, 0.0f, sn)))
            dead[i].p *= 0.5f;
        p = curPos + glm::vec3(0.0f, 1.0f, 0.0f);
        if (!location->VisibleTest(p, p + glm::vec3(cs, 0.0f, sn)))
            dead[i].p *= 0.5f;
        p += glm::vec3(sn * 0.5f, 0.0f, -cs * 0.5f);
        if (!location->VisibleTest(p, p + glm::vec3(cs, 0.0f, sn)))
            dead[i].p *= 0.5f;
        p -= glm::vec3(sn * 1.0f, 0.0f, -cs * 1.0f);
        if (!location->VisibleTest(p, p + glm::vec3(cs, 0.0f, sn)))
            dead[i].p *= 0.5f;
        p = curPos + glm::vec3(0.0f, 1.5f, 0.0f);
        if (!location->VisibleTest(p, p + glm::vec3(cs, 0.0f, sn)))
            dead[i].p *= 0.9f;
        p += glm::vec3(sn * 0.5f, 0.0f, -cs * 0.5f);
        if (!location->VisibleTest(p, p + glm::vec3(cs, 0.0f, sn)))
            dead[i].p *= 0.9f;
        p -= glm::vec3(sn * 1.0f, 0.0f, -cs * 1.0f);
        if (!location->VisibleTest(p, p + glm::vec3(cs, 0.0f, sn)))
            dead[i].p *= 0.9f;
    }
    ay = _ay;
    // Summed probability segment
    float sum = 0.0f;
    int32_t i;
    for (i = 0; i < num; i++)
        sum += dead[i].p;
    // Choosing actions
    if (sum > 0.0f)
    {
        const float p = rand() * sum / RAND_MAX;
        sum = 0.0f;
        for (i = 0; i < num; i++)
        {
            sum += dead[i].p;
            if (sum >= p)
                break;
        }
    }
    else
    {
        i = rand() % num;
    }
    Assert(i < num);
    // put the action
    deadName = dead[i].name;
    core.Event("Event_ChrSnd_Dead", "i", GetId());
}

// Entering the location
void Character::EntryToLocation()
{
    tuner.alpha = 0.0f;
    liveValue = 1.2f;
}

// Exit the location
void Character::ExitFromLocation()
{
    liveValue = -1.2f;
}

void Character::StartJump()
{
    if (!isJump && BuildJump(curPos, ay))
    {
        isJump = true;
        isJumpSnd = true;
        jumpSound = SOUND_INVALID_ID;
        SetPriorityAction(jump.name);
    }
}

// Reset state
void Character::Reset()
{
    if (fgtCurType == fgt_block && !IsPlayer())
        fgtCurType = fgt_none;
}

// Move the character to the desired position
void Character::Move(float dltTime)
{
    auto *const location = GetLocation();

    if (lockMove)
        dltTime = 0.0f;
    if (recoilWait > 0.0f)
        recoilWait -= dltTime;
    if (strafeWait > 0.0f)
        strafeWait -= dltTime;
    if (camRotWait > 0.0f)
        camRotWait -= dltTime;
    if (isTurnLock)
    {
        if (fgtCurType >= fgt_attack_fast && fgtCurType <= fgt_attack_feintc)
        {
            auto *eAttack = static_cast<Character *>(core.GetEntityPointer(enemyAttack));
            if (eAttack)
            {
                isTurnLock = false;
                Turn(eAttack->curPos.x - curPos.x, eAttack->curPos.z - curPos.z);
                isTurnLock = true;
            }
        }
    }

    // Remove selection
    if (tuner.selected > 0.0f)
        tuner.selected -= dltTime * 3.0f;
    // Speed factor
    float k = dltTime * 0.5f;
    if (k > 1.0f)
        k = 1.0f;
    if (kSpd < 0.0f)
        kSpd = 0.0f;
    if (kSpd > 1.0f)
        kSpd = 1.0f;
    kSpdCur += (kSpd - kSpdCur) * k;
    // The clip's anim_speed scales its playback and its travel alike, as Caribbean Legend's scripts expect. A clip
    // without travel (strikes, reactions, idles) plays at exactly that speed; older games vary every clip per
    // character.
    const bool standingClip = bspeed.old + bspeed.dlt == 0.0f;
    k = (FightsByNewerModel() && standingClip ? 1.0f : kSpdCur * 0.3f + 0.7f + kSpdDlt) * animSpeed;
#ifdef STORM_TOUCH_UI
    const auto touch = storm::location::CharacterMotion::touchStep(*this);
#else
    const storm::location::CharacterMotion::TouchStep touch;
#endif
    MODEL *m = Model();
    if (m)
    {
        Animation *a = m->GetAnimation();
        if (a)
        {
            a->Player(0).SetSpeed(a->Player(0).GetDefSpeed() * k * touch.pace);
            a->Player(1).SetSpeed(a->Player(1).GetDefSpeed() * k * touch.pace);
        }
    }
    // Current position
    oldPos = curPos;
    if (!isJump)
    {
        // Travel speed
        if (bspeed.Update(dltTime))
            speed = bspeed.Get();
        // Rotational speed
        if (bturn.Update(dltTime))
            turnspd = bturn.Get();
        // Moving
        storm::location::CharacterMotion::displace(*this, dltTime, k, touch);
        const float kStrafe = dltTime * 8.0f;
        bool noStrafe = true;
        bool noStrafeMove = true;
        if (fabsf(speed) > 0.1f)
        {
            float sm = strafeMove;
            if (speed < 0.0f)
            {
                sm = -sm;
            }
            if (sm > 0.1f)
            {
                noStrafe = false;
                strafeAngle += kStrafe;
                if (strafeAngle > 1.0f)
                    strafeAngle = 1.0f;
            }
            else if (sm < -0.1f)
            {
                noStrafe = false;
                strafeAngle -= kStrafe;
                if (strafeAngle < -1.0f)
                    strafeAngle = -1.0f;
            }
        }
        else
        {
            if (!IsFight())
            {
                if (strafeMove > 0.1f)
                {
                    noStrafeMove = false;
                    strafeVel += kStrafe;
                    if (strafeVel > 1.0f)
                        strafeVel = 1.0f;
                }
                else if (strafeMove < -0.1f)
                {
                    noStrafeMove = false;
                    strafeVel -= kStrafe;
                    if (strafeVel < -1.0f)
                        strafeVel = -1.0f;
                }
            }
        }
        if (noStrafe)
        {
            if (strafeAngle >= 0.0f)
            {
                strafeAngle -= kStrafe;
                if (strafeAngle < 0.0f)
                    strafeAngle = 0.0f;
            }
            else
            {
                strafeAngle += kStrafe;
                if (strafeAngle > 0.0f)
                    strafeAngle = 0.0f;
            }
        }
        if (noStrafeMove)
        {
            if (strafeVel >= 0.0f)
            {
                strafeVel -= kStrafe;
                if (strafeVel < 0.0f)
                    strafeVel = 0.0f;
            }
            else
            {
                strafeVel += kStrafe;
                if (strafeVel > 0.0f)
                    strafeVel = 0.0f;
            }
        }
        storm::location::CharacterMotion::strafeInPlace(*this, dltTime, touch);
        // Rotation
        if (turnDir > 0.0f)
        {
            ay += turnspd * dltTime;
            if (ay > nay)
            {
                ay = nay;
                turnDir = 0.0f;
            }
            isTurn += 0.8f * turnspd * dltTime;
            if (isTurn > 1.0f)
                isTurn = 1.0f;
        }
        else if (turnDir < 0.0f)
        {
            ay -= turnspd * dltTime;
            if (ay < nay)
            {
                ay = nay;
                turnDir = 0.0f;
            }
            isTurn -= 0.8f * turnspd * dltTime;
            if (isTurn < -1.0f)
                isTurn = -1.0f;
        }
        else
        {
            if (isTurn > 0.0f)
            {
                isTurn -= dltTime * 1.7f;
                if (isTurn < 0.0f)
                    isTurn = 0.0f;
            }
            else if (isTurn < 0.0f)
            {
                isTurn += dltTime * 1.7f;
                if (isTurn > 0.0f)
                    isTurn = 0.0f;
            }
        }
        // location->Print(curPos, 1000.0f, 4, 1.0f, 0xffffffff, 1.0f, "ay = %f, nay = %f, turnDir = %f, turnspd = %f",
        kSpd = 1.0f;
    }
    else
    {
        // moving along the trajectory of the fall
        curJumpFallTime += dltTime;
        if (isJumpSnd && priorityAction.name)
        {
            auto *sb = static_cast<SEA_BASE *>(core.GetEntityPointer(sea));
            if (sb && location->IsSwimming())
            {
                seaY = sb->WaveXZ(curPos.x, curPos.z, nullptr);
                if (seaY > curPos.y + 0.01f && PriorityActionIsJump())
                {
                    PlaySound("jump_water");
                    isJumpSnd = false;
                    core.Send_Message(effects, "sffff", "Splashes", curPos.x, seaY - 0.01f, curPos.z, 1.0f);
                    isSwim = true;
                }
            }
        }
        if (curJumpFallTime < jumpFallTime)
        {
            // Looking for key positions
            int32_t s = static_cast<int32_t>(curJumpFallTime / CHARACTER_JUMP_TIMESTEP);
            if (s >= jumpPoints)
                s = jumpPoints - 1;
            int32_t e = s + 1;
            if (e >= jumpPoints)
                e = jumpPoints - 1;
            float kBlend = (curJumpFallTime / CHARACTER_JUMP_TIMESTEP) - s;
            if (s + kBlend > e)
                kBlend = static_cast<float>(e - s);
            if (kBlend < 0.0f)
                kBlend = 0.0f;
            if (kBlend > 1.0f)
                kBlend = 1.0f;
            curPos = jumpTrack[s] + (jumpTrack[e] - jumpTrack[s]) * kBlend;
        }
        else
        {
            // Finished the jump
            if (isJumpSnd)
            {
                PlaySound("jump");
                isJumpSnd = false;
            }
            Teleport(osculationPoint.x, osculationPoint.y, osculationPoint.z, ay);

            if (priorityAction.name)
            {
                MODEL *m = Model();
                if (m)
                {
                    Animation *a = m->GetAnimation();
                    if (a)
                    {
                        // continue playing
                        a->Player(0).Play();
                    }
                    else
                        priorityAction.SetName(nullptr);
                }
                else
                    priorityAction.SetName(nullptr);
            }
        }
        if (isJumpSnd)
        {
        }
        else
        {
            jumpSound = SOUND_INVALID_ID;
        }
    }
    // Weaken the momentum
    k = dltTime * 5.0f;
    if (k > 1.0f)
        k = 1.0f;
    impulse -= impulse * k;

    // if(core.Controls->GetDebugAsyncKeyState('7') < 0) core.Send_Message(effects, "sffff", "Splashes", curPos.x,

    // Wave height at a given point
    if (!location->IsSwimming())
    {
        swimChange -= dltTime;
        return;
    }
    auto *sb = static_cast<SEA_BASE *>(core.GetEntityPointer(sea));
    glm::vec3 n(0.0f);
    const float surface = sb ? sb->WaveXZ(curPos.x, curPos.z, &n) : 0.0f;
    if (swimChange <= 0.0f)
    {
        // Swimming or wading: decided at most every 0.8 s, so the state does not flicker on a wave
        const bool old = isSwim;
        isSwim = false;
        isRunDisable = false;
        if (sb)
        {
            seaY = surface;
            isRunDisable = seaY - curPos.y > CHARACTER_SEA_NOTRUN;
            if (seaY > curPos.y + CHARACTER_SEA_MOVE * height)
            {
                // The player is blown away or he floats
                const float dlt = old ? -0.03f : 0.03f;
                if (seaY > curPos.y + CHARACTER_SEA_SWIM * height + dlt)
                {
                    // The player swims
                    seaY -= CHARACTER_SEA_SWIM * height;
                    isSwim = true;
                }
                float k = 5.0f * (seaY - curPos.y - CHARACTER_SEA_MOVE * height) * dltTime;
                if (k > 2.0f)
                    k = 2.0f;
                n.y = 0.0f;
                curPos += n * k;
            }
        }
        if (isSwim != old)
            swimChange = 0.8f;
    }
    else
        swimChange -= dltTime;
    if (sb && surface > curPos.y)
    {
        stepsRate += dltTime;
        if (stepsRate > 0.15f)
        {
            stepsRate = 0.0f;
            core.Send_Message(waterrings, "ffflll", curPos.x, curPos.z, ay, isMove, IsRun(), isSwim);
        }
    }
}

// Update character position
// Caribbean Legend: the cylinder (half the character's radius: wider in a fight, its height) slides along
// the props from where the frame started; the slid position goes back on the patch, and a patch step that would carry
// it into a prop is cut short there.
void Character::CollideWithProps(const glm::vec3 &start, int32_t startNode, PtcData &ptc)
{
    const storm::location::PropCollision &props = GetLocation()->Props();
    if (props.Empty())
        return;
    const float r = radius * 0.5f;
    bool hit = false;
    const glm::vec3 slid = props.MoveAndSlide(start, curPos, r, height, hit);
    if (!hit)
        return;
    oldPos = start;
    currentNode = ptc.Move(startNode, slid, oldPos);
    curPos = oldPos;
    const storm::location::PropHit cut = props.Sweep(start, curPos, r, height);
    if (!cut.hit)
        return;
    const glm::vec3 move = curPos - start;
    const float length = std::max(std::sqrt(move.x * move.x + move.z * move.z), 0.001f);
    oldPos = start;
    currentNode = ptc.Move(startNode, start + move * std::max(0.0f, cut.t - props.kSkin / length), oldPos);
    curPos = oldPos;
}

void Character::Update(float dltTime)
{
    if (modeClip != storm::location::ModeClip::none && !priorityAction.name)
        FinishModeClip();

    auto *const location = GetLocation();
    if (forcedStopMove)
    {
        forcedStopMove = false;
        StopMove();
    }
    UpdatePendingShot(dltTime);
    UpdateAiming(dltTime);
    hitStun.Update(dltTime);
    blockRaised = blockRaising ? blockRaised + dltTime : 0.0f;
    location->GetOverheadHud().Update(*this, dltTime);

    // Updating bars
    if (isPlayerEnemy && IsFight() && !IsDead())
    {
        enemyBarsAlpha += dltTime * 2.0f;
        if (enemyBarsAlpha > 1.0f)
            enemyBarsAlpha = 1.0f;
    }
    else
    {
        enemyBarsAlpha -= dltTime * 2.0f;
        if (enemyBarsAlpha < 0.0f)
            enemyBarsAlpha = 0.0f;
    }
    if (enemyBarsAlpha > 1.0f / 255.0f)
        location->SubmitOverheadBars(*this, tuner.GetAlpha() * enemyBarsAlpha);
    if (lockMove)
        dltTime = 0.0f;
    // calculate the time for group work
    {
        for (int32_t i = 0; i < numTargets; i++)
        {
            grpTargets[i].time += dltTime;
        }
    }
    // Animation blending time
    noBlendTime -= dltTime;
    if (noBlendTime <= 0.0f)
        noBlendTime = 0.0f;
    // Blending weapons
    {
        const float alpha = tuner.GetAlpha() * 255.0f;
        const uint32_t blendColor = (static_cast<uint32_t>(alpha) << 24) | 0x00ffffff;
        core.Send_Message(blade, "ll", MSG_BLADE_ALPHA, blendColor);
    }
    PtcData &ptc = location->GetPtcData();
    if (deadName)
    {
        if (!priorityAction.name || !storm::iEquals(priorityAction.name, deadName))
        {
            priorityAction.SetName(deadName);
            isSetPriorityAction = false;
        }
    }
    MODEL *m = Model();
    if (!m)
        return;
    if (StepInteraction(dltTime))
    {
        // placed by a position blend: no fall and no floor this frame
    }
    else if (const auto held = interaction_.HeldHeight(); held && !isJump)
    {
        // Held on a seat: no fall and no floor under it (the seat is above the walking patch).
        curPos.y = oldPos.y = *held;
        vy = 0.0f;
    }
    else if (!isJump)
    {
        // Falling speed
        vy -= 9.8f * dltTime;
        curPos.y += vy * dltTime;
        // Checking the patch
        const glm::vec3 start = oldPos;
        const int32_t startNode = currentNode;
        currentNode = ptc.Move(currentNode, curPos, oldPos);
        curPos = oldPos;
        if (!ignoreCollision)
            CollideWithProps(start, startNode, ptc);
        if (ptc.isBearing)
            vy = 0.0f;
        isSlide = ptc.isSlide;
        if (ptc.isSlide && isEnableJump)
        {
            if (fall.name && !IsFight() && !priorityAction.name)
            {
                if (TestJump(curPos + glm::vec3(0.001f * sinf(ay), -0.001f, 0.001f * cosf(ay))))
                {
                    PlaySound("recoil");
                    isJump = true;
                    isJumpSnd = true;
                    jumpSound = SOUND_INVALID_ID;
                    PlaySound("clothes");
                    if (fabsf(curPos.y - osculationPoint.y) > 1.5f)
                        SetPriorityAction(fall.name);
                    return;
                }
            }
        }
    }
    else
    {
        vy = 0.0f;
        if (!ignoreCollision && !location->Props().Empty())
        {
            bool hit = false;
            curPos = location->Props().MoveAndSlide(oldPos, curPos, radius * 0.5f, height, hit);
        }
    }
    // Wave height at a given point
    glm::vec3 chrPos = curPos;
    if (isSwim && location->IsSwimming())
    {
        vy = 0.0f;
        chrPos.y = seaY;
    }
    // put the matrix for the model
    m->mtx = storm::math::eulerMatrix(glm::vec3(0.0f, ay + strafeAngle * 3.1415f * 0.25f * 0.8f, 0.0f), chrPos);
    // Walking up the stairs
    float sn = 0.0f;
    ptc.GetNodeNormal(currentNode, floorNormal);
    float k = 10.0f * dltTime;
    if (k > 1.0f)
        k = 1.0f;
    movecs += (floorNormal.y - movecs) * k;
    isUp = floorNormal.x * storm::math::vz(m->mtx).x + floorNormal.z * storm::math::vz(m->mtx).z <= 0;
    /*
    if(storm::iEquals(characterID, "Blaze"))
    {
      location->GetRS()->Print(10, 150, "curFgt = %s", fightNamesTbl[fgtCurType]);
      location->GetRS()->Print(10, 170, "setFgt = %s", fightNamesTbl[fgtSetType]);
    }
    */
    UpdateAnimation();
    // Analyzing detectors
    for (int32_t i = 0; i < numDetectors; i++)
        detector[i]->Check(dltTime, this);
    // If fell, write a debug line
    if (curPos.y < -1000.0f)
    {
        core.Trace("Character [%s] fall to underworld!!!", characterID ? characterID : "Unknow id");
        curPos.y = -500.0f;
        vy = 0.0f;
    }
    // Appearance, removal
    if (liveValue != 0.0f)
    {
        tuner.alpha += liveValue * dltTime;
        if (liveValue > 0.0f)
        {
            if (tuner.alpha >= 1.0f)
            {
                tuner.alpha = 1.0f;
                liveValue = 0.0f;
                core.Event("Location_CharacterEntryToLocation", "e", GetId());
            }
        }
        else
        {
            if (tuner.alpha <= 0.0f)
            {
                tuner.alpha = 0.0f;
                if (deadName)
                {
                    core.Event("Location_CharacterDead", "e", GetId());
                }
                else
                {
                    core.Event("Location_CharacterExitFromLocation", "e", GetId());
                }
                core.EraseEntity(GetId());
            }
        }
    }
    if (tuner.scriptAlpha != visualFadeTarget)
    {
        const float step = visualFadeRate * dltTime;
        tuner.scriptAlpha = tuner.scriptAlpha < visualFadeTarget
                                ? std::min(tuner.scriptAlpha + step, visualFadeTarget)
                                : std::max(tuner.scriptAlpha - step, visualFadeTarget);
    }
    glm::vec3 camPos, camAng;
    float perspective;
    location->GetRS()->GetCamera(camPos, camAng, perspective);
    // The camera within CHARACTER_HIDE_DIST of the body (the vertical from the feet to the top of the head) fades
    // the character out; above his head (a camera looking down over him) it does not.
    const float bodyY = std::clamp(camPos.y, curPos.y, curPos.y + height);
    const float dxz = (curPos.x - camPos.x) * (curPos.x - camPos.x) + (bodyY - camPos.y) * (bodyY - camPos.y) +
                      (curPos.z - camPos.z) * (curPos.z - camPos.z);
    if (dxz < CHARACTER_HIDE_DIST * CHARACTER_HIDE_DIST)
    {
        tuner.chrAlpha -= dltTime * 3.0f;
        if (tuner.chrAlpha < 0.1f)
            tuner.chrAlpha = 0.1f;
    }
    else
    {
        tuner.chrAlpha += dltTime * 3.0f;
        if (tuner.chrAlpha > 1.0f)
            tuner.chrAlpha = 1.0f;
    }
    k = dltTime * 4.0f;
    if (k > 1.0f)
        k = 1.0f;
    grsPos += (curPos - grsPos) * k;
    // Footstep sound
    if (soundStep)
    {
        PlayStep();
        soundStep = false;
    }
    soundGrass = false;
    MODEL *signMdl = static_cast<MODEL *>(core.GetEntityPointer(sign));
    if (signMdl)
    {
        glm::vec3 dir = camPos - curPos;
        dir.y = 0.0f;
        const float len = sqrtf(storm::math::lengthSquared(dir));
        if (len > 1e-10f)
        {
            storm::math::vz(signMdl->mtx) = dir / len;
            storm::math::vy(signMdl->mtx) = glm::vec3(0.0f, 1.0f, 0.0f);
            storm::math::vx(signMdl->mtx) = glm::cross(storm::math::vz(signMdl->mtx), storm::math::vy(signMdl->mtx));
        }
        storm::math::pos(signMdl->mtx) = curPos;
        const bool shown = !location->AttributesPointer->GetAttributeAsDword("landQuestMarksHidden", 0) &&
                           !IsFight() && !deadName && liveValue >= 0;
        if (shown != signShown)
        {
            signShown = shown;
            if (shown)
                core.AddToLayer(REALIZE, sign, 20000);
            else
                core.RemoveFromLayer(REALIZE, sign);
        }
    }

    // character light source
    if (m_nHandLightID >= 0)
    {
        location->GetLights()->UpdateMovingLight(m_nHandLightID, GetHandLightPos());
    }

    Animation *ani = m->GetAnimation();
    if (!ani)
        return;

    bool isControllableHead = ani->IsControllableHead();

    if (curHeadLookState != HeadLookState::dflt || isControllableHead)
    {
        const float headMovSpeed = 4.0f;

        float destHeadAX = 0.0f;
        float destHeadAY = 0.0f;

        if (curHeadLookState == HeadLookState::camera)
        {
            destHeadAX = camAng.x - 0.2f;
            destHeadAY = atan2(sin(ay - camAng.y), cos(ay - camAng.y));
        }
        else if (curHeadLookState == HeadLookState::character || curHeadLookState == HeadLookState::point)
        {
            bool hasTarget = true;
            glm::vec3 targetPos(0.0f);

            if (curHeadLookState == HeadLookState::character)
            {
                auto *targetChrPtr = static_cast<Character *>(core.GetEntityPointer(headLookChrTarget));

                if (targetChrPtr)
                {
                    targetChrPtr->GetPosition(targetPos);
                    targetPos += glm::vec3(0.0f, targetChrPtr->GetHeight(), 0.0f); // Look at chr's face
                }
                else
                {
                    hasTarget = false;
                    curHeadLookState = HeadLookState::dflt;
                }
            }
            else
                targetPos = headLookPointTarget;

            if (hasTarget)
            {
                glm::vec3 dist = targetPos - (curPos + glm::vec3(0.0f, height, 0.0f));
                float angX = -atan2(dist.y, sqrt(dist.x * dist.x + dist.z * dist.z));
                float angY = atan2(dist.x, dist.z);

                destHeadAX = angX;
                destHeadAY = atan2(sin(ay - angY), cos(ay - angY));
            }
        }

        if (destHeadAX < -0.6f)
            destHeadAX = -0.6f;
        else if (destHeadAX > 0.4f)
            destHeadAX = 0.4f;

        if (destHeadAY < -1.0f)
            destHeadAY = -1.0f;
        else if (destHeadAY > 1.0f)
            destHeadAY = 1.0f;

        if (curHeadAX < destHeadAX)
        {
            curHeadAX += headMovSpeed * dltTime;
            if (curHeadAX > destHeadAX)
                curHeadAX = destHeadAX;
        }
        else if (curHeadAX > destHeadAX)
        {
            curHeadAX -= headMovSpeed * dltTime;
            if (curHeadAX < destHeadAX)
                curHeadAX = destHeadAX;
        }

        if (curHeadAY < destHeadAY)
        {
            curHeadAY += headMovSpeed * dltTime;
            if (curHeadAY > destHeadAY)
                curHeadAY = destHeadAY;
        }
        else if (curHeadAY > destHeadAY)
        {
            curHeadAY -= headMovSpeed * dltTime;
            if (curHeadAY < destHeadAY)
                curHeadAY = destHeadAY;
        }

        ani->RotateHead(curHeadAX, curHeadAY);

        if (curHeadLookState == HeadLookState::dflt)
        {
            if (curHeadAX == destHeadAX && curHeadAY == destHeadAY)
                ani->HeadControl(false);
        }
        else if (!isControllableHead)
            ani->HeadControl(true);
    }
}

// Action animation end event
void Character::ActionEvent(const char *actionName, Animation *animation, int32_t index, int32_t eventID,
                            AnimationEvent event)
{
    if (index != 0)
        return;
    if (event == ae_end)
        curIdleIndex = -1;
    if (directional && event == ae_end && curMove && curMove->name && storm::iEquals(actionName, curMove->name))
    {
        stride.clipEnded();
        curMove = nullptr;
    }

    if (fgtCurType != fgt_block)
        fgtCurType = fgt_none;
    isTurnLock = false;
    if (priorityAction.name && storm::iEquals(actionName, priorityAction.name))
    {
        if (modeClip != storm::location::ModeClip::none)
            ModeClipEvent(event == ae_end, animation);
        else if (aimClip != storm::location::AimClip::none)
        {
            if (event == ae_end)
                AimClipEnded(animation);
        }
        else if (IsShotAction(priorityAction.name))
        {
            core.Send_Message(blade, "l", MSG_BLADE_GUNBELT);
            if (event == ae_end)
            {
                // The shot ended
                quickShotName.clear();
                priorityAction.SetName(nullptr);
                animation->Player(0).Pause();
                animation->Player(0).SetPosition(1.0f);
                if (fgtCurType == fgt_fire)
                {
                    fgtSetType = fgtCurType = fgt_none;
                }
            }
        }
        else if (recoil.name && storm::iEquals(priorityAction.name, recoil.name))
        {
            if (rand() % 10 > 7)
                recoilLook = true; // able to play the teaser
            priorityAction.SetName(nullptr);
        }
        else if (deadName && storm::iEquals(priorityAction.name, deadName))
        {
            animation->Player(0).Pause();
            animation->Player(0).SetPosition(1.0f);
            core.Event("Location_Character_Dead", "i", GetId());
        }
        else if (PriorityActionIsJump())
        {
            priorityAction.SetName(nullptr);
            animation->Player(0).Pause();
            animation->Player(0).SetPosition(1.0f);

            // check where we fell and play the animation after falling to the ground and into the water.
            SEA_BASE *sb = static_cast<SEA_BASE *>(core.GetEntityPointer(sea));
            if (sb)
            {
                if (sb->WaveXZ(curPos.x, curPos.z, nullptr) - curPos.y > CHARACTER_SEA_SWIM)
                    SetPriorityAction(fall_water.name);
                else
                    SetPriorityAction(fall_land.name);
            }
            else
                SetPriorityAction(fall_land.name);
        }
        else if (storm::iEquals(priorityAction.name, fall_land.name) ||
                 storm::iEquals(priorityAction.name, fall_water.name))
        {
            priorityAction.SetName(nullptr);
            animation->Player(0).Pause();
            animation->Player(0).SetPosition(1.0f);
        }
    }
    else if (userIdle.name)
    {
        if (!storm::iEquals(actionName, userIdle.name))
            return;
        core.Event("Location_Character_EndAction", "i", GetId());
    }
}

void Character::ActionEvent(Animation *animation, int32_t playerIndex, const char *eventName)
{
    if (playerIndex)
        return;
    const char *actionName = animation->Player(playerIndex).GetAction();
    const char *alliace = nullptr;
    if (!actionName)
        return;
    if (ModeAnimationEvent(eventName))
        return;
    if (storm::iEquals(eventName, "LStep"))
    {
        soundStep = true;
        if (stride.phase != storm::location::StridePhase::stopping)
            stride.lastStep = storm::location::Foot::left;
    }
    else if (storm::iEquals(eventName, "RStep"))
    {
        soundStep = true;
        if (stride.phase != storm::location::StridePhase::stopping)
            stride.lastStep = storm::location::Foot::right;
    }
    else if (storm::iEquals(eventName, "swim"))
    {
        PlaySound("swiming");
    }
    else if ((alliace = GetValueByPrefix(eventName, "SndAlliace_")) != nullptr)
    {
        PlaySound(alliace);
    }
    else
        /*
        if(storm::iEquals(eventName, "Sound_wind_fast"))
        {
          PlaySound("sword_wind_fast");
        }else
        if(storm::iEquals(eventName, "Sound_wind_force"))
        {
          PlaySound("sword_wind_force");
        }else
        if(storm::iEquals(eventName, "Sound_wind_round"))
        {
          PlaySound("sword_wind_round");
        }else
        if(storm::iEquals(eventName, "Sound_wind_break"))
        {
          PlaySound("sword_wind_break");
        }else
        if(storm::iEquals(eventName, "Sound_wind_feint"))
        {
          PlaySound("sword_wind_feint");
        }else
        if(storm::iEquals(eventName, "Sound_wind_feintc"))
        {
          PlaySound("sword_wind_feintc");
        }else
        if(storm::iEquals(eventName, "Sound_wind_feintend"))
        {
          PlaySound("sword_wind_feintend");
        }else*/
        if (storm::iEquals(eventName, "Resact"))
        {
            fgtSetType = fgt_none;
            fgtSetIndex = -1;
        }
        else if (storm::iEquals(eventName, "Attack"))
        {
            CheckAttackHit(false, false);
        }
        else if (storm::iEquals(eventName, "Block bypass"))
        {
            CheckAttackHit(false, true);
        }
        else if (storm::iEquals(eventName, "GBAttack"))
        {
            CheckAttackHit(true, false);
        }
        else if (storm::iEquals(eventName, "Parry start"))
        {
            isParryState = true;
            isFeintState = false;
            isRecoilState = false;
        }
        else if (storm::iEquals(eventName, "Parry end"))
        {
            isParryState = false;
            isFeintState = false;
            isRecoilState = false;
        }
        else if (storm::iEquals(eventName, "Feint start"))
        {
            isParryState = false;
            isFeintState = true;
            isRecoilState = false;
        }
        else if (storm::iEquals(eventName, "Feint end"))
        {
            isParryState = false;
            isFeintState = false;
            isRecoilState = false;
        }
        else if (storm::iEquals(eventName, "Recoil start"))
        {
            isParryState = false;
            isFeintState = false;
            isRecoilState = true;
        }
        else if (storm::iEquals(eventName, "Recoil end"))
        {
            isParryState = false;
            isFeintState = false;
            isRecoilState = false;
        }
        else /*
    if(storm::iEquals(eventName, "sound_pistol"))
    {
        PlaySound("pistol_out");
    }else
    if(storm::iEquals(eventName, "Blade to hand"))
    {
        if(!isFightWOWps)
        {
            float pos = animation->Player(0).GetPosition();
            if(pos < 0.99f) PlaySound("sword_sh");
        }
    }else
    if(storm::iEquals(eventName, "Blade to belt"))
    {
        if(!isFightWOWps)
        {
            float pos = animation->Player(0).GetPosition();
            if(pos < 0.99f) PlaySound("sword_out");
        }
    }else */
            if (storm::iEquals(eventName, "Death sound"))
            {
                core.Event("Event_ChrSnd_Body", "i", GetId());
            }
            else if ((alliace = GetValueByPrefix(eventName, "itemaction_")) != nullptr)
            {
                const char *pcActionName = nullptr;
                int32_t nIdx = -1;
                if (storm::iEquals(alliace, "set", 3))
                {
                    pcActionName = "set";
                    if (alliace[3] >= '0' && alliace[3] <= '9')
                        nIdx = atoi(&alliace[3]);
                }
                else if (storm::iEquals(alliace, "reset", 5))
                {
                    pcActionName = "reset";
                    if (alliace[5] >= '0' && alliace[5] <= '9')
                        nIdx = atoi(&alliace[5]);
                }
                if (pcActionName)
                    core.Event("Location_CharacterItemAction", "isl", GetId(), pcActionName, nIdx);
            }
            else if (priorityAction.name && storm::iEquals(actionName, priorityAction.name))
            {
                if (modeClip != storm::location::ModeClip::none)
                    ModeClipEvent(false, animation);
                else if (IsShotAction(priorityAction.name))
                {
                    if (eventName)
                    {
                        if (storm::iEquals(eventName, CHARACTER_FIGHT_GUNBELT))
                        {
                            core.Send_Message(blade, "l", MSG_BLADE_GUNBELT);
                        }
                        else if (storm::iEquals(eventName, CHARACTER_FIGHT_GUNHAND))
                        {
                            core.Send_Message(blade, "l", MSG_BLADE_GUNHAND);
                            isFireState = true;
                        }
                        else if (storm::iEquals(eventName, CHARACTER_FIGHT_GUNFIRE))
                        {
                            isFireState = false;
                            isFired = true;
                            StartShot(false, -1.0f);
                        }
                    }
                }
                else if (isJump && PriorityActionIsJump())
                {
                    if (eventName && storm::iEquals("Jump pause", eventName))
                    {
                        animation->Player(playerIndex).Pause();
                    }
                }
            }
            else if (userIdle.name)
            {
                if (storm::iEquals(actionName, userIdle.name))
                {
                    if (IsShotAction(actionName))
                    {
                        if (eventName)
                        {
                            if (storm::iEquals(eventName, CHARACTER_FIGHT_GUNBELT))
                            {
                                core.Send_Message(blade, "l", MSG_BLADE_GUNBELT);
                            }
                            else if (storm::iEquals(eventName, CHARACTER_FIGHT_GUNHAND))
                            {
                                core.Send_Message(blade, "l", MSG_BLADE_GUNHAND);
                            }
                            else if (storm::iEquals(eventName, CHARACTER_FIGHT_GUNFIRE))
                            {
                                core.Send_Message(blade, "l", MSG_BLADE_GUNFIRE);
                                core.Event("ActorMakeShot", "i", GetId());
                            }
                        }
                    }
                }
            }
}

int32_t Character::PlaySound(const char *soundName, bool isLoop, bool isCached)
{
    if (!soundService)
        return SOUND_INVALID_ID;
    glm::vec3 pos = curPos + glm::vec3(0.0f, 1.0f, 0.0f);
    const int32_t sID = soundService->SoundPlay(soundName, PCM_3D, VOLUME_FX, false, false, isCached, 0, &pos);
    return sID;
}

void Character::PlayStep()
{
    if (!soundService)
        return;
    if (isSwim)
        return;
    auto *sb = static_cast<SEA_BASE *>(core.GetEntityPointer(sea));
    auto *const location = GetLocation();
    if (sb && location->IsSwimming())
    {
        // Check the sea height
        seaY = sb->WaveXZ(curPos.x, curPos.z, nullptr);
        if (seaY > curPos.y)
        {
            PlaySound("step_water", false, true);
            return;
        }
    }
    // walk on the ground

    if (IsRun() && !isBack)
    {
        if (!soundGrass)
        {
            const char *defSnd = "run_grass";
            const char *mtl = location->GetPtcData().GetMaterial(currentNode);
            if (mtl)
            {
                if (storm::iEquals(mtl, "run_grass"))
                {
                    defSnd = "run_grass";
                }
                else if (storm::iEquals(mtl, "snd_wood"))
                {
                    defSnd = "run_wood";
                }
                else if (storm::iEquals(mtl, "snd_ground"))
                {
                    defSnd = "run_ground";
                }
                else if (storm::iEquals(mtl, "snd_sand"))
                {
                    defSnd = "run_sand";
                }
                else if (storm::iEquals(mtl, "snd_stone"))
                {
                    defSnd = "run_stone";
                }
                else if (storm::iEquals(mtl, "snd_stairway"))
                {
                    defSnd = "run_stairway";
                }
                else if (storm::iEquals(mtl, "snd_carpet"))
                {
                    defSnd = "run_carpet";
                }
                else if (storm::iEquals(mtl, "snd_church"))
                {
                    defSnd = "run_church";
                }
                else if (storm::iEquals(mtl, "snd_echo"))
                {
                    defSnd = "run_echo";
                }
            }
            PlaySound(defSnd, false, true);
        }
        else
        {
            PlaySound("run_grass_noise", false, true);
        }
    }
    else
    {
        if (!soundGrass)
        {
            const char *defSnd = "step_grass";
            const char *mtl = location->GetPtcData().GetMaterial(currentNode);
            if (mtl)
            {
                if (storm::iEquals(mtl, "snd_grass"))
                {
                    defSnd = "step_grass";
                }
                else if (storm::iEquals(mtl, "snd_wood"))
                {
                    defSnd = "step_wood";
                }
                else if (storm::iEquals(mtl, "snd_ground"))
                {
                    defSnd = "step_ground";
                }
                else if (storm::iEquals(mtl, "snd_sand"))
                {
                    defSnd = "step_sand";
                }
                else if (storm::iEquals(mtl, "snd_stone"))
                {
                    defSnd = "step_stone";
                }
                else if (storm::iEquals(mtl, "snd_stairway"))
                {
                    defSnd = "step_stairway";
                }
                else if (storm::iEquals(mtl, "snd_carpet"))
                {
                    defSnd = "step_carpet";
                }
                else if (storm::iEquals(mtl, "snd_church"))
                {
                    defSnd = "step_church";
                }
                else if (storm::iEquals(mtl, "snd_echo"))
                {
                    defSnd = "step_echo";
                }
                else if (storm::iEquals(mtl, "snd_iron"))
                {
                    defSnd = "step_iron";
                }
            }
            PlaySound(defSnd, false, true);
        }
        else
        {
            PlaySound("grass_noise", false, true);
        }
    }
}

bool Character::zLoadModel(MESSAGE &message)
{
    char mpath[300];
    core.EraseEntity(waterrings);
    core.EraseEntity(mdl);
    const std::string &name = message.String();
    const std::string &ani = message.String();
    // Path to textures
    auto *gs = static_cast<VGEOMETRY *>(core.GetService("geometry"));
    if (gs)
        gs->SetTextures(WornTextures(name));
    // Path to the model
    strcpy_s(mpath, "characters\\");
    strcat_s(mpath, name.c_str());
    // Create and load the model
    if (!(mdl = core.CreateEntity("modelr")))
    {
        if (gs)
            gs->SetTexturePath("");
        return false;
    }
    // While the game is played its files are read in the background and it is drawn a few frames later; the
    // character, its animation and actions are there at once.
    if (!core.Send_Message(mdl, "ls", MSG_MODEL_LOAD_GEO_DEFERRED, mpath))
    {
        if (gs)
            gs->SetTexturePath("");
        core.Trace("Character model '%s' not loaded", mpath);
        return false;
    }
    if (gs)
        gs->SetTexturePath("");
    if (!core.Send_Message(mdl, "ls", MSG_MODEL_LOAD_ANI, ani.c_str()) != 0)
    {
        core.Trace("Character animation '%s' not loaded", ani.c_str());
        core.EraseEntity(mdl);
        return false;
    }
    auto *m = static_cast<MODEL *>(core.GetEntityPointer(mdl));
    if (!m)
    {
        core.EraseEntity(mdl);
        return false;
    }
    Animation *a = m->GetAnimation();
    if (a)
    {
        a->SetEventListener(&eventListener);
        eventId = a->SetEvent(ae_end, 0, &eventListener);
    }
    m->SetRenderTuner(&tuner);
    core.AddToLayer(REALIZE, mdl, 20);
    core.AddToLayer(SUN_TRACE, mdl, 10);
    if (!core.GetEntityId("waterrings"))
    {
        waterrings = core.CreateEntity("waterrings");
    }
    UpdateActionsData();
    return true;
}

bool Character::zTeleport(MESSAGE &message, bool isAy)
{
    const float x = message.Float();
    const float y = message.Float();
    const float z = message.Float();
    if (isAy)
        return Teleport(x, y, z, message.Float());
    return Teleport(x, y, z);
}

bool Character::zTeleportL(MESSAGE &message)
{
    const std::string &group = message.String();
    const std::string &name = message.String();
    return Teleport(group.c_str(), name.c_str(), storm::location::ReadOptionalLong(message, 3).value_or(1) != 0);
}

bool Character::zAddDetector(MESSAGE &message)
{
    if (numDetectors >= sizeof(detector) / sizeof(Detector *))
        return false;
    const std::string &group = message.String();
    if (group.empty())
        return false;
    // Checking for creation
    for (int32_t i = 0; i < numDetectors; i++)
    {
        if (storm::iEquals(detector[i]->la->GetGroupName(), group))
            return false;
    }
    // Looking for a group
    auto *const location = GetLocation();
    LocatorArray *la = location->FindLocatorsGroup(group.c_str());
    if (!la)
        return false;
    detector[numDetectors++] = new Detector(la);
    return true;
}

bool Character::zDelDetector(MESSAGE &message)
{
    const std::string &group = message.String();
    for (int32_t i = 0; i < numDetectors; i++)
    {
        if (storm::iEquals(detector[i]->la->GetGroupName(), group))
        {
            detector[i]->Exit(this);
            delete detector[i];
            detector[i] = detector[--numDetectors];
            return true;
        }
    }
    return false;
}

bool Character::zActionPlay(MESSAGE &message)
{
    const std::string &buf = message.String();
    if (!buf.empty())
    {
        userIdle.SetName(buf.c_str());
        MODEL *m = Model();
        if (!m)
            return false;
        Animation *a = m->GetAnimation();
        if (!a)
            return false;
        UpdateActionCharacterData(userIdle, a);
    }
    else
        userIdle.SetName(nullptr);
    return true;
}

bool Character::zEntry(MESSAGE &message)
{
    EntryToLocation();
    const std::string &grp = message.String();
    const std::string &name = message.String();
    return Teleport(grp.c_str(), name.c_str());
}

bool Character::zSetBlade(MESSAGE &message)
{
    int32_t nBladeIdx = 0;
    if (message.GetFormat() == "llsfll")
    {
        nBladeIdx = message.Long();
    } // else "lsfll"

    isBladeSet = false;
    const std::string &name = message.String();
    isBladeSet = true;
    if (name.empty())
    {
        isBladeSet = false;
        SetFightMode(false);
    }

    // sabergun
    if (nBladeIdx == 1)
    {
        isGunSet = !name.empty();
    }

    const float t = message.Float();
    const int32_t s = message.Long();
    const int32_t e = message.Long();
    if (!core.GetEntityPointer(blade))
    {
        if (!(blade = core.CreateEntity("blade")))
            return false;
    }
    core.Send_Message(blade, "llisfll", MSG_BLADE_SET, nBladeIdx, mdl, name.c_str(), t, s, e);
    UpdateWeapons();
    return true;
}

bool Character::zSetGun(MESSAGE &message)
{
    isGunSet = false;
    // if(!isBladeSet) return false; // eddy. let the gun hang, it does not interfere
    const std::string &name = message.String();
    isGunSet = true;
    if (name.empty())
        isGunSet = false;
    if (!core.GetEntityPointer(blade))
    {
        if (!(blade = core.CreateEntity("blade")))
            return false;
    }
    core.Send_Message(blade, "lis", MSG_BLADE_GUNSET, mdl, name.c_str());
    UpdateWeapons();
    return true;
}

bool Character::zTurnByLoc(MESSAGE &message)
{
    const std::string &group = message.String();
    const std::string &name = message.String();
    auto *const location = GetLocation();
    LocatorArray *la = location->FindLocatorsGroup(group.c_str());
    if (!la)
        return false;
    const int32_t li = la->FindByName(name.c_str());
    if (li < 0)
        return false;
    glm::mat4 mtx;
    if (!la->GetLocatorPos(li, mtx))
        return false;
    const bool isTo = message.Long() != 0;
    if (isTo)
    {
        Turn(storm::math::pos(mtx).x - curPos.x, storm::math::pos(mtx).z - curPos.z);
    }
    else
    {
        Turn(storm::math::vz(mtx).x, storm::math::vz(mtx).z);
    }
    return true;
}

bool Character::zTurnByChr(MESSAGE &message)
{
    const entid_t chr = message.EntityID();
    auto *c = static_cast<Character *>(core.GetEntityPointer(chr));
    if (!c)
        return false;
    Turn(c->curPos.x - curPos.x, c->curPos.z - curPos.z);
    return true;
}

bool Character::zTurnByPoint(MESSAGE &message)
{
    const float dx = message.Float() - curPos.x;
    message.Float();
    const float dz = message.Float() - curPos.z;
    Turn(dx, dz);
    return true;
}

bool Character::zDistByCharacter(MESSAGE &message, bool is2D)
{
    const entid_t chr = message.EntityID();
    auto *c = static_cast<Character *>(core.GetEntityPointer(chr));
    if (!c)
        return false;
    const float dx = curPos.x - c->curPos.x;
    const float dz = curPos.z - c->curPos.z;
    if (is2D)
    {
        message.ScriptVariablePointer()->Set(sqrtf(dx * dx + dz * dz));
    }
    else
    {
        const float dy = curPos.y - c->curPos.y;
        message.ScriptVariablePointer()->Set(sqrtf(dx * dx + dy * dy + dz * dz));
    }
    return true;
}

uint64_t Character::zExMessage(MESSAGE &message)
{
    const std::string &msg = message.String();
    LocatorArray *la;
    int32_t i;
    VDATA *v;
    glm::vec3 pos;
    if (storm::iEquals(msg, "TieItem"))
    {
        i = message.Long();
        const std::string &modelName = message.String();
        const std::string &locatorName = message.String();
        // The flag keeps the item through a removal of all items, which this engine's blade never does.
        storm::location::ReadOptionalLong(message, 5);
        if (!core.GetEntityPointer(blade))
        {
            if (!(blade = core.CreateEntity("blade")))
                return 0;
            UpdateWeapons();
        }
        core.Send_Message(blade, "lilss", 1001, mdl, i, modelName.c_str(), locatorName.c_str());
        return 1;
    }
    if (storm::iEquals(msg, "RefreshSkin"))
    {
        // Without a skin named: the one kept for what the character wears now.
        std::optional<std::string> skin;
        if (message.GetFormat().size() > 2)
            skin = message.String();
        return RefreshSkin(skin);
    }
    if (storm::iEquals(msg, "RefreshHatSkin"))
    {
        const std::string model = message.String(), skin = message.String();
        if (skin.empty())
            return true;
        storm::location::ReportNotImplemented("RefreshHatSkin", "a hat keeps its own look");
        return false;
    }
    if (storm::iEquals(msg, "UntieItem"))
    {
        i = message.Long();
        core.Send_Message(blade, "ll", 1002, i);
        return 1;
    }
    auto *const location = GetLocation();
    if (storm::iEquals(msg, "HandLightOn"))
    {
        // remove the old source
        if (m_nHandLightID >= 0)
            location->GetLights()->DelMovingLight(m_nHandLightID);
        // create a new
        const std::string &secondMsg = message.String();
        // Held at a height over the feet and so far ahead of them, for a character without a lantern of its own.
        m_handLightPlace.reset();
        if (message.GetCurrentFormatType() == 'f')
        {
            const float height = message.Float();
            m_handLightPlace = glm::vec2(height, message.GetCurrentFormatType() == 'f' ? message.Float() : 0.0f);
        }
        m_nHandLightID = location->GetLights()->AddMovingLight(secondMsg.c_str(), GetHandLightPos());
        return 1;
    }
    if (storm::iEquals(msg, "HandLightOff"))
    {
        if (m_nHandLightID >= 0)
            location->GetLights()->DelMovingLight(m_nHandLightID);
        m_nHandLightID = -1;
        return 1;
    }
    if (storm::iEquals(msg, "PlaySound"))
    {
        const std::string &secondMsg = message.String();
        return PlaySound(secondMsg.c_str()) != SOUND_INVALID_ID;
    }
    if (storm::iEquals(msg, "IsFightMode"))
    {
        return IsFight();
    }
    if (storm::iEquals(msg, "IsSetGun"))
    {
        // Pure observation; IsGunLoad also invokes a script event and must not
        // be polled by the Android HUD merely to display equipment readiness.
        return isGunSet;
    }
    if (storm::iEquals(msg, "RecoilWait"))
    {
        // The share of the backstep's delay still to wait, in thousandths: the HUD's dash cooldown.
        return static_cast<uint64_t>(std::clamp(recoilWait / kRecoilDelay, 0.0f, 1.0f) * 1000.0f);
    }
    if (storm::iEquals(msg, "IsSetBalde"))
    {
        return IsSetBlade();
    }
    if (storm::iEquals(msg, "IsDead"))
    {
        return deadName != nullptr;
    }
    if (storm::iEquals(msg, "IsSetMusket"))
        return isMusketSet;
    if (storm::iEquals(msg, "IsMusMode"))
        return fightMode == storm::location::FightMode::musket;
    // Pure observations for the touch HUD, which offers the aim and weapon switch controls only when they act.
    if (storm::iEquals(msg, "CanAim"))
        return CanAim();
    if (storm::iEquals(msg, "CanChangeFightMode"))
        return CanChangeFightMode();
    if (storm::iEquals(msg, "AimStep"))
        return static_cast<uint64_t>(GetAimStep());
    if (storm::iEquals(msg, "ForcedStopMove"))
    {
        forcedStopMove = true;
        return 1;
    }
    if (storm::iEquals(msg, "SetBarTexture"))
    {
        GetLocation()->GetOverheadHud().SetBarTexture(GetId(), message.String());
        return 1;
    }
    if (storm::iEquals(msg, "SetArchetypeTexture"))
    {
        GetLocation()->GetOverheadHud().SetArchetypeTexture(GetId(), message.String());
        return 1;
    }
    if (!deadName)
    {
        if (storm::iEquals(msg, "FindDialogCharacter"))
        {
            Character *chr = FindDialogCharacter();
            if (chr && chr->AttributesPointer)
            {
                return static_cast<int32_t>(chr->AttributesPointer->GetAttributeAsDword("index", -1));
            }
            return -1;
        }
        if (storm::iEquals(msg, "SetFightMode"))
            return ChangeFightMode(static_cast<storm::location::FightMode>(message.Long()), true, false);
        if (storm::iEquals(msg, "ChangeFightMode"))
            return ChangeFightMode(static_cast<storm::location::FightMode>(message.Long()), true, true);
        if (storm::iEquals(msg, "FindForvardLocator"))
        {
            // Group name
            const std::string &grp = message.String();
            // Variable for locator name
            v = message.ScriptVariablePointer();
            // Looking for a locator
            la = location->FindLocatorsGroup(grp.c_str());
            i = location->supervisor.FindForvardLocator(la, curPos, glm::vec3(sinf(ay), 0.0f, cosf(ay)));
            if (i < 0)
            {
                v->Set("");
                return 0;
            }
            v->Set((char *)la->LocatorName(i));
            return 1;
        }
        if (storm::iEquals(msg, "DistToLocator"))
        {
            // Group name
            const std::string &grp = message.String();
            // Locator name
            const std::string &msg = message.String();
            v = message.ScriptVariablePointer();
            la = location->FindLocatorsGroup(grp.c_str());
            i = -1;
            if (la)
                i = la->FindByName(msg.c_str());
            if (i < 0)
            {
                v->Set(-1.0f);
                return 0;
            }
            la->GetLocatorPos(i, pos.x, pos.y, pos.z);
            v->Set(sqrtf(storm::math::lengthSquared(pos - curPos)));
            return 1;
        }
        if (storm::iEquals(msg, "InDialog"))
        {
            isDialog = message.Long() != 0;
            return 1;
        }
        if (storm::iEquals(msg, "SetSex"))
        {
            isMale = storm::location::ReadIsMale(message);
            return 1;
        }
        if (storm::iEquals(msg, "SetFightWOWeapon"))
        {
            isFightWOWps = message.Long() != 0;
            UpdateWeapons();
            return 1;
        }
        if (storm::iEquals(msg, "LockFightMode"))
        {
            lockFightMode = message.Long() != 0;
            return 1;
        }
        if (storm::iEquals(msg, "CheckFightMode"))
            return static_cast<uint32_t>(fightMode);
        if (storm::iEquals(msg, "IsActive"))
        {
            return isActiveState;
        }
        if (storm::iEquals(msg, "CheckID"))
        {
#ifdef _DEBUG
            const std::string &msg = message.String();
            if (AttributesPointer)
            {
                const char *id = AttributesPointer->GetAttribute("id");
                if (id)
                {
                    if (strcmp(id, characterID) != 0)
                        psnip_trap();
                    if (strcmp(id, msg.c_str()) != 0)
                        psnip_trap();
                }
            }
            if (strcmp(msg.c_str(), characterID) != 0)
                psnip_trap();
#endif
            return 1;
        }
        if (storm::iEquals(msg, "GunBelt"))
        {
            if (message.Long() != 0)
                core.Send_Message(blade, "l", MSG_BLADE_GUNBELT);
            else
                core.Send_Message(blade, "l", MSG_BLADE_GUNHAND);
            return 0;
        }
        if (const auto handled = zExMessageCaribbeanLegend(msg, message))
            return *handled;
        if (const auto handled = zExMessageInteraction(msg, message))
            return *handled;
        storm::location::ReportUnknownCommand("character", msg);
    }
    return 0;
}

std::optional<uint64_t> Character::zExMessageCaribbeanLegend(const std::string &msg, MESSAGE &message)
{
    if (storm::iEquals(msg, "IsValidChangeMode"))
        return CanChangeFightMode();
    if (storm::iEquals(msg, "SetMusketer"))
    {
        musketerByCommand = message.Long() != 0;
        return 1;
    }
    if (storm::iEquals(msg, "IsAimingMode"))
        return aim.isAiming();
    if (storm::iEquals(msg, "GetAimingStep"))
    {
        message.ScriptVariablePointer()->Set(std::string(storm::location::aimStepName(aim.step())));
        return 1;
    }
    if (storm::iEquals(msg, "IsSprint"))
        return IsSprint();
    if (storm::iEquals(msg, "StopSprint"))
    {
        SetSprint(false);
        return 1;
    }
    if (storm::iEquals(msg, "SetOverload"))
    {
        overload = message.Long() > 0;
        return 1;
    }
    if (storm::iEquals(msg, "SetBonusPush"))
    {
        message.Long();
        storm::location::ReportWithoutEffect(msg, "a stronger push is not applied");
        return 1;
    }
    if (storm::iEquals(msg, "MakeUnpushable"))
    {
        unpushable = message.Long() != 0;
        return 1;
    }
    if (storm::iEquals(msg, "IgnoreCollision"))
    {
        // A held seat keeps the others passing through (its release brings back the value before the seat).
        ignoreCollision = message.Long() != 0 || !heldSeat.empty();
        return 1;
    }
    if (storm::iEquals(msg, "ReleaseSitLocator"))
    {
        ReleaseSeat();
        return 1;
    }
    if (storm::iEquals(msg, "MarkDialogCharacter"))
    {
        const entid_t partner = message.Long() != 0 ? message.EntityID() : invalid_entity;
        GetLocation()->GetOverheadHud().MarkDialogCharacter(partner);
        return 1;
    }
    if (storm::iEquals(msg, "SetPlaybackDlt"))
    {
        playbackDlt = message.Float();
        if (auto *a = Model() ? Model()->GetAnimation() : nullptr; a && a->Player(0).IsPlaying())
            a->Player(0).SetSpeed(a->Player(0).GetDefSpeed() + playbackDlt);
        return 1;
    }
    if (storm::iEquals(msg, "SetMass"))
    {
        mass = static_cast<float>(std::max(message.Long(), int32_t{1}));
        return 1;
    }
    if (storm::iEquals(msg, "forceBlend"))
    {
        forceBlend = true;
        return 1;
    }
    return std::nullopt;
}

bool Character::zPlaySound(MESSAGE &message)
{
    const std::string &name = message.String();
    return PlaySound(name.c_str()) != SOUND_INVALID_ID;
}

// Check the ability to fly
bool Character::TestJump(glm::vec3 pos)
{
    auto *const location = GetLocation();
    MODEL *jpm = location->JmpPatch();
    if (!jpm)
        return false;
    const glm::vec3 src(pos.x, pos.y + 1.0f, pos.z);
    const glm::vec3 dst(pos.x, pos.y - 1.0f, pos.z);
    if (jpm->Trace(src, dst) >= 1.0f)
        return false;
    // Checking the trajectory of the fall
    const float speed = 3.3f;
    glm::vec3 v(speed * sinf(ay), vy, speed * cosf(ay));
    for (int32_t i = 0; i < CHARACTER_MAXJUMPPOINTS; i++)
    {
        // Save position in the track
        jumpTrack[i] = pos;
        // Checking the next segment
        glm::vec3 dlt = v * CHARACTER_JUMP_TIMESTEP;
        v.y -= 9.8f * CHARACTER_JUMP_TIMESTEP;
        glm::vec3 src = pos - dlt * 0.001f;
        glm::vec3 dst = pos + dlt * 1.001f;
        const float k = location->GetPtcData().Trace(src, dst);
        if (k < 1.0f)
        {
            // Found a landing point
            osculationPoint = src + (dst - src) * k + glm::vec3(0.0f, 0.01f, 0.0f);
            jumpFallTime = (i + k) * CHARACTER_JUMP_TIMESTEP;
            curJumpFallTime = 0.0f;
            jumpPoints = i + 1;
            return true;
        }
        // Save the new position
        pos += dlt;
    }
    return false;
}

bool Character::BuildJump(glm::vec3 pos, float fAng)
{
    auto *const location = GetLocation();
    // no jumping patch - no jumping
    MODEL *jpm = location->JmpPatch();
    if (!jpm)
        return false;

    const glm::vec3 src(pos.x, pos.y + 1.0f, pos.z);
    const glm::vec3 dst(pos.x, pos.y - 1.0f, pos.z);
    const float fTrace = location->GetPtcData().Trace(src, dst);
    if (fTrace > 1.0f)
        return false;
    pos.y = src.y + (dst.y - src.y) * (fTrace - 0.1f);

    // Checking the trajectory of the jump
    const float speed = 3.3f;
    glm::vec3 v(speed * sinf(fAng), speed, speed * cosf(fAng)); // jump speed
    // Building a jump track
    for (int32_t i = 0; i < CHARACTER_MAXJUMPPOINTS; i++)
    {
        // Save position in the track
        jumpTrack[i] = pos;
        // Checking the next segment
        glm::vec3 dlt = v * CHARACTER_JUMP_TIMESTEP;
        v.y -= 9.8f * CHARACTER_JUMP_TIMESTEP;
        glm::vec3 src = pos - dlt * 0.001f;
        glm::vec3 dst = pos + dlt * 1.001f;
        // if we bump into any thread, we can't jump
        const float k = location->GetPtcData().Trace(src, dst);
        if (k < 1.0f)
        {
            // Found a landing point
            osculationPoint = src + (dst - src) * k + glm::vec3(0.0f, 0.01f, 0.0f);
            jumpFallTime = (i + k) * CHARACTER_JUMP_TIMESTEP;
            curJumpFallTime = 0.0f;
            jumpPoints = i + 1;

            // check landing on the jump patch
            if (jpm)
            {
                //~!~
                dst = src = osculationPoint;
                src.y += 10.f;
                dst.y -= 20.f;
                const float fT = jpm->Trace(src, dst);
                // yes we land on the jump patch
                if (fT < 1.f)
                {
                    glm::vec3 vdlt = src + (dst - src) * fT - osculationPoint;
                    // take into account the correction if it is large enough
                    if (glm::length(vdlt) > 0.1f)
                    {
                        vdlt *= 1.f / jumpPoints;
                        for (int32_t i = 1; i < jumpPoints; i++)
                        {
                            jumpTrack[i] += vdlt;
                        }
                    }
                }
            }

            return true;
        }
        if (TraceWithObstacle(src, dst))
            return false;
        // Save the new position
        pos += dlt;
    }
    return false;
}

bool Character::TraceWithObstacle(const glm::vec3 &src, const glm::vec3 &dst)
{
    auto *const location = GetLocation();
    if (location->Trace(src, dst) > 1.f)
        return false;
    return true;
}

void Character::UpdateActionsData()
{
    MODEL *m = Model();
    if (!m)
        return;
    Animation *a = m->GetAnimation();
    if (!a)
        return;
    // Move actions
    turnSpeed = 2.0f;
    const char *s = a->GetData("Turn speed");
    if (s && s[0])
        turnSpeed = static_cast<float>(atof(s));
    UpdateActionMoveData(walk, a);
    UpdateActionMoveData(backwalk, a);
    UpdateActionMoveData(run, a);
    UpdateActionMoveData(backrun, a);
    UpdateActionMoveData(stsUp, a);
    UpdateActionMoveData(stsDown, a);
    UpdateActionMoveData(stsUpBack, a);
    UpdateActionMoveData(stsDownBack, a);
    UpdateActionMoveData(stsUpRun, a);
    UpdateActionMoveData(stsDownRun, a);
    UpdateActionMoveData(stsUpRunBack, a);
    UpdateActionMoveData(stsDownRunBack, a);
    UpdateActionMoveData(swim, a);
    UpdateActionMoveData(swimSprint, a);
    UpdateActionMoveData(fall, a);
    UpdateActionMoveData(fall_land, a);
    UpdateActionMoveData(fall_water, a);
    // Of death
    int32_t i;
    for (i = 0; i < numActionDead; i++)
        UpdateActionDeadData(actionDead[i], a);
    for (i = 0; i < numActionFightDead; i++)
        UpdateActionDeadData(actionFightDead[i], a);
    // The fight
    UpdateActionMoveData(fightwalk, a);
    UpdateActionMoveData(fightbackwalk, a);
    UpdateActionMoveData(fightrun, a);
    UpdateActionMoveData(fightbackrun, a);
    if (directional)
        UpdateDirectionalData(a);
    for (i = 0; i < numAttackFast; i++)
        UpdateActionCharacterData(attackFast[i], a);
    for (i = 0; i < numAttackForce; i++)
        UpdateActionCharacterData(attackForce[i], a);
    for (i = 0; i < numAttackRound; i++)
        UpdateActionCharacterData(attackRound[i], a);
    for (i = 0; i < numAttackBreak; i++)
        UpdateActionCharacterData(attackBreak[i], a);
    for (i = 0; i < numAttackFeint; i++)
        UpdateActionCharacterData(attackFeint[i], a);
    for (i = 0; i < numAttackFeint; i++)
        UpdateActionCharacterData(attackFeintC[i], a);
    UpdateActionCharacterData(shot, a);
    for (i = 0; i < numHits; i++)
        UpdateActionCharacterData(hit[i], a);
    for (i = 0; i < numParry; i++)
        UpdateActionCharacterData(parry[i], a); // eddy
    UpdateActionCharacterData(hitFeint, a);
    UpdateActionCharacterData(hitParry, a);
    UpdateActionCharacterData(hitRound, a);
    UpdateActionCharacterData(hitFire, a);
    UpdateActionCharacterData(block, a);
    UpdateActionCharacterData(blockaxe, a);
    UpdateActionCharacterData(blockhit, a);
    UpdateActionCharacterData(blockaxehit, a);
    UpdateActionCharacterData(blockbreak, a);
    for (size_t k = 0; k < storm::location::kBlockBreaks; k++)
        for (int32_t j = 0; j < numBlockBreaks[k]; j++)
            UpdateActionCharacterData(blockBreaks[k][j], a);
    UpdateActionCharacterData(recoil, a);
    // Turn in place actions
    UpdateActionCharacterData(actionTurnL, a);
    UpdateActionCharacterData(actionTurnR, a);
    // Standing actions while standing
    for (i = 0; i < numActionIdles; i++)
        UpdateActionIdleData(actionIdle[i], a);
    // Standing actions in combat mode
    for (i = 0; i < numFightActionIdles; i++)
        UpdateActionIdleData(actionFightIdle[i], a);
    noBlendTime = forceBlend ? 0.0f : 1.0f;
    forceBlend = false;
    UpdateAnimation();
}

void Character::UpdateActionMoveData(ActionMove &am, Animation *a)
{
    const char *s;
    if (!a)
        return;
    am.inAnimation = false;
    // set player action
    if (!a->Player(1).SetAction(am.name))
        return;
    am.inAnimation = true;
    am.easing = storm::location::Easing::none;
    s = a->Player(1).GetData("Easing");
    if (s && s[0])
    {
        if (const auto easing = storm::location::parseEasing(s))
            am.easing = *easing;
        else
            core.Trace("Character animation: unknown easing \"%s\" of action \"%s\"", s, am.name);
    }
    // speed
    am.speed = 0.0f;
    s = a->Player(1).GetData("Walk speed");
    if (s && s[0])
        am.speed = static_cast<float>(atof(s));
    // Blend time
    am.tblend = 0.2f;
    s = a->Player(1).GetData("Blend time");
    if (s && s[0])
        am.tblend = static_cast<float>(atof(s));
    if (am.tblend < 0.0f)
        am.tblend = 0.0f;
    // Turn speed
    am.turnspd = turnSpeed;
    s = a->Player(1).GetData("Turn speed");
    if (s && s[0])
        am.turnspd = static_cast<float>(atof(s));
    // reset player
    a->Player(1).SetAction(nullptr);
}

void Character::UpdateActionCharacterData(ActionCharacter &ac, Animation *a)
{
    const char *s;
    if (!a)
        return;
    // set player action
    if (!a->Player(2).SetAction(ac.name))
        return;
    // Blend time
    ac.tblend = 0.0f;
    s = a->Player(2).GetData("Blend time");
    if (s && s[0])
        ac.tblend = static_cast<float>(atof(s));
    if (ac.tblend < 0.0f)
        ac.tblend = 0.0f;
    // reset player
    a->Player(2).SetAction(nullptr);
}

void Character::UpdateActionIdleData(ActionIdle &ai, Animation *a)
{
    const char *s;
    if (!a)
        return;
    // set player action
    if (!a->Player(2).SetAction(ai.name))
        return;
    // Blend time
    ai.tblend = 0.0f;
    s = a->Player(2).GetData("Blend time");
    if (s && s[0])
        ai.tblend = static_cast<float>(atof(s));
    if (ai.tblend < 0.0f)
        ai.tblend = 0.0f;
    // Probability
    ai.p = 1.0f;
    s = a->Player(2).GetData("Probability");
    if (s && s[0])
        ai.p = static_cast<float>(atof(s));
    if (ai.p > 1.0f)
        ai.p = 1.0f;
    if (ai.p < 0.0f)
        ai.p = 0.0f;
    // reset player
    a->Player(2).SetAction(nullptr);
}

void Character::UpdateActionDeadData(ActionDead &ai, Animation *a)
{
    const char *s;
    if (!a)
        return;
    // set player action
    if (!a->Player(2).SetAction(ai.name))
        return;
    // Blend time
    ai.tblend = 0.0f;
    s = a->Player(2).GetData("Blend time");
    if (s && s[0])
        ai.tblend = static_cast<float>(atof(s));
    if (ai.tblend < 0.0f)
        ai.tblend = 0.0f;
    // Probability
    ai.p = 1.0f;
    s = a->Player(2).GetData("Probability");
    if (s && s[0])
        ai.p = static_cast<float>(atof(s));
    if (ai.p > 1.0f)
        ai.p = 1.0f;
    if (ai.p < 0.0f)
        ai.p = 0.0f;
    // s
    ai.ang = 0.0f;
    s = a->Player(2).GetData("Angle");
    if (s && s[0])
        ai.ang = static_cast<float>(atof(s));
    if (ai.ang > 360.0f)
        ai.ang = 360.0f;
    if (ai.ang < 0.0f)
        ai.ang = 0.0f;
    ai.ang *= 3.141592654f / 180.0f;
    // reset player
    a->Player(2).SetAction(nullptr);
}

bool Character::SetAction(const char *actionName, float tblend, float movespeed, float trnspeed, bool forceStart)
{
    MODEL *m = Model();
    if (!m)
        return false;
    Animation *a = m->GetAnimation();
    if (!a)
        return false;
    animSpeed = 1.0f;
    const char *curAction = "";
    if (a->Player(0).IsPlaying() && !a->Player(0).IsPause())
    {
        curAction = a->Player(0).GetAction();
        if (!forceStart && curAction && actionName && storm::iEquals(curAction, actionName))
            return true;
    }
    const auto next = TakeNextActionBlend(actionName);
    if (next)
        tblend = next->seconds;
    else if (noBlendTime > 0.0f)
        tblend = 0.0f;
    bspeed.Blend(speed, movespeed, tblend);
    bturn.Blend(turnspd, trnspeed, tblend * 0.1f);
    if (!actionName || !actionName[0])
    {
        if (tblend <= 0.0f)
        {
            a->Player(0).Stop();
            a->Player(0).SetAction(nullptr);
            a->Player(1).Stop();
            a->Player(1).SetAction(nullptr);
            return true;
        }
        if (a->Player(1).IsPlaying())
        {
            a->Player(1).Stop();
            a->Player(1).SetAction(nullptr);
        }
        if (!a->Player(0).IsPlaying())
            return true;
        float start = 0.0f;
        if (a->Timer(0).IsWork())
        {
            start = (1.0f - a->Timer(0).GetCurrent()) * tblend;
            Assert(0.0f <= start && start <= tblend);
        }
        if (start < tblend)
        {
            a->Timer(0).ResetTimer();
            a->Timer(0).Start(tblend, start);
            a->Timer(0).SetPlayer(0, true);
            a->Player(0).SetAutoStop(true);
        }
        else
        {
            a->Player(0).Stop();
            a->Player(0).SetAction(nullptr);
        }
        return true;
    }
    // drop the tied things
    core.Send_Message(blade, "l", 1003);
    // Current player index
    if (a->Player(0).IsPlaying())
        a->CopyPlayerState(0, 1);
    a->Player(0).SetAction(nullptr);
    const bool res = a->Player(0).SetAction(actionName) && a->Player(0).Play();
    if (res && next && next->holdUntilBlendEnd)
        HoldActionUntilBlendEnd(*a);
    if (res && playbackDlt != 0.0f)
        a->Player(0).SetSpeed(a->Player(0).GetDefSpeed() + playbackDlt);
    a->Timer(0).ResetTimer();
    a->Timer(1).ResetTimer();
    if (tblend)
    {
        a->Timer(0).Start(tblend);
        a->Player(0).SetAutoStop(false);
        a->Player(1).SetAutoStop(true);
        a->Timer(0).SetPlayer(0, false);
        a->Timer(0).SetPlayer(1, true);
    }
    else
    {
        a->Player(1).Stop();
        a->Player(1).SetAction(nullptr);
    }
    return res;
}

void Character::UpdateAnimation()
{
    isActiveState = true;
    if (priorityAction.name)
    {
        curIdleIndex = -1;
        // Special actions
        if (!isSetPriorityAction)
        {
            isSetPriorityAction = true;
            if (SetAction(priorityAction.name, priorityAction.tblend, priorityActionMoveSpd, priorityActionRotSpd))
                animSpeed = PriorityAnimSpeed();
            else
                core.Trace("Character animation: not set priority action: \"%s\"", priorityAction.name);
            curMove = nullptr;
            fgtCurType = fgtSetType = fgt_none;
            fgtSetIndex = -1;
            // A mode change on the move carries the stride; any other priority action stops it
            if (modeClip == storm::location::ModeClip::none)
                stride.reset();
        }
        else if (modeClip != storm::location::ModeClip::none)
            FollowModeClip();
    }
    else if (isSwim)
    {
        const ActionMove &clip = SwimSprinting() ? swimSprint : swim;
        if (!SetAction(clip.name, clip.tblend, clip.speed, clip.turnspd))
            core.Trace("Character animation: not set swim action: \"%s\"", clip.name);
        curMove = nullptr;
        stride.reset();
        fgtCurType = fgtSetType = fgt_none;
        fgtSetIndex = -1;
    }
    else
    {
        isSetPriorityAction = false;
        if (!IsFight())
        {
            if (isNFHit)
            {
                isNFHit = false;
                curMove = nullptr;
                if (userIdle.name && (storm::iEquals(userIdle.name, "Ground_SitDown") ||
                                      storm::iEquals(userIdle.name, "Ground_StandUp")))
                {
                    core.Trace("Not int: \"%s\"", userIdle.name);
                }
                else
                {
                    if (!SetAction(nfhit.name, nfhit.tblend, 0.0f, 0.0f))
                    {
                        curIdleIndex = -1;
                        if (noBlendTime <= 0.0f)
                            core.Trace("Character animation: not set non fight hit action: \"%s\"", nfhit.name);
                    }
                }
            }
            else if (isJump)
            {
                if (!SetAction(fall.name, fall.tblend, 0.0f, 0.0f))
                {
                    core.Trace("Character animation: not fall action: \"%s\"", fall.name);
                }
            }
            else if (directional && StepStride())
            {
                PlayDirectionalClip();
            }
            else if (!directional && isMove)
            {
                curIdleIndex = -1;
                if (movecs > CHARACTER_COS_STAIR || IsRun())
                {
                    if (!IsRun())
                    {
                        if (!isBack)
                        {
                            // Simple walking
                            if (curMove != &walk)
                            {
                                curMove = &walk;
                                if (!SetAction(curMove->name, curMove->tblend, curMove->speed, curMove->turnspd))
                                {
                                    core.Trace("Character animation: not set walk action: \"%s\"", curMove->name);
                                }
                            }
                        }
                        else
                        {
                            // Walking back
                            if (curMove != &backwalk)
                            {
                                curMove = &backwalk;
                                if (!SetAction(curMove->name, curMove->tblend, curMove->speed, curMove->turnspd))
                                {
                                    core.Trace("Character animation: not set back walk action: \"%s\"", curMove->name);
                                }
                            }
                        }
                    }
                    else
                    {
                        if (!isBack)
                        {
                            // Run
                            if (curMove != &run)
                            {
                                curMove = &run;
                                if (!SetAction(curMove->name, curMove->tblend, curMove->speed, curMove->turnspd))
                                {
                                    core.Trace("Character animation: not set run action: \"%s\"", curMove->name);
                                }
                            }
                        }
                        else
                        {
                            // Running back
                            if (curMove != &backrun)
                            {
                                curMove = &backrun;
                                if (!SetAction(curMove->name, curMove->tblend, curMove->speed, curMove->turnspd))
                                {
                                    core.Trace("Character animation: not set buck run action: \"%s\"", curMove->name);
                                }
                            }
                        }
                    }
                }
                else
                {
                    if (!IsRun() || true)
                    {
                        if (!isBack)
                        {
                            // Stair walking
                            if (isUp)
                            {
                                curMove = &stsUp;
                                if (!SetAction(curMove->name, curMove->tblend, curMove->speed, curMove->turnspd))
                                {
                                    core.Trace("Character animation: not set stair up action: \"%s\"", curMove->name);
                                }
                            }
                            else
                            {
                                curMove = &stsDown;
                                if (!SetAction(curMove->name, curMove->tblend, curMove->speed, curMove->turnspd))
                                {
                                    core.Trace("Character animation: not set stair down action: \"%s\"", curMove->name);
                                }
                            }
                        }
                        else
                        {
                            // Walking back the stairs
                            if (isUp)
                            {
                                curMove = &stsUpBack;
                                if (!SetAction(curMove->name, curMove->tblend, curMove->speed, curMove->turnspd))
                                {
                                    core.Trace("Character animation: not set back stair up action: \"%s\"",
                                               curMove->name);
                                }
                            }
                            else
                            {
                                curMove = &stsDownBack;
                                if (!SetAction(curMove->name, curMove->tblend, curMove->speed, curMove->turnspd))
                                {
                                    core.Trace("Character animation: not set back stair down action: \"%s\"",
                                               curMove->name);
                                }
                            }
                        }
                    }
                    else
                    {
                        Assert(false);
                        if (!isBack)
                        {
                            // Stair run forward
                            if (isUp)
                            {
                                curMove = &stsUpRun;
                                if (!SetAction(curMove->name, curMove->tblend, curMove->speed, curMove->turnspd))
                                {
                                    core.Trace("Character animation: not set run stair up action: \"%s\"",
                                               curMove->name);
                                }
                            }
                            else
                            {
                                curMove = &stsDownRun;
                                if (!SetAction(curMove->name, curMove->tblend, curMove->speed, curMove->turnspd))
                                {
                                    core.Trace("Character animation: not set run stair down action: \"%s\"",
                                               curMove->name);
                                }
                            }
                        }
                        else
                        {
                            // Back stairs running
                            if (isUp)
                            {
                                curMove = &stsUpRunBack;
                                if (!SetAction(curMove->name, curMove->tblend, curMove->speed, curMove->turnspd))
                                {
                                    core.Trace("Character animation: not set back run stair up action: \"%s\"",
                                               curMove->name);
                                }
                            }
                            else
                            {
                                curMove = &stsDownRunBack;
                                if (!SetAction(curMove->name, curMove->tblend, curMove->speed, curMove->turnspd))
                                {
                                    core.Trace("Character animation: not set back run stair down action: \"%s\"",
                                               curMove->name);
                                }
                            }
                        }
                    }
                }
            }
            else
            {
                float ts;
                const char *an;
                // Default standing animation
                if (!curMove)
                {
                    if (fabsf(strafeVel) < 0.1f)
                    {
                        // Standing
                        an = FindIdleAnimation(ts);
                        if (an)
                        {
                            if (!SetIdleAction(an, ts))
                            {
                                curIdleIndex = -1;
                                if (noBlendTime <= 0.0f)
                                    core.Trace("Character animation: not set idle action: \"%s\"", an);
                            }
                        }
                        else
                        {
                            core.Trace("Character: No set idle animation!!!");
                            if (noBlendTime <= 0.0f)
                                SetAction(nullptr, 0.3f, 0.0f, turnSpeed);
                        }
                    }
                    else
                    {
                        // step aside
                        if (strafeVel < 0.0f)
                        {
                            curIdleIndex = -1;
                            if (!SetAction("strafe_left", 0.2f, 0.0f, turnSpeed))
                            {
                                if (noBlendTime <= 0.0f)
                                    core.Trace("Character animation: not set \"strafe_left\" action");
                            }
                        }
                        else
                        {
                            curIdleIndex = -1;
                            if (!SetAction("strafe_right", 0.2f, 0.0f, turnSpeed))
                            {
                                if (noBlendTime <= 0.0f)
                                    core.Trace("Character animation: not set \"strafe_right\" action");
                            }
                        }
                    }
                }
                else
                {
                    // Stay
                    an = FindIdleAnimation(ts);
                    if (an)
                    {
                        if (!SetIdleAction(an, ts))
                        {
                            curIdleIndex = -1;
                            if (noBlendTime <= 0.0f)
                                core.Trace("Character animation: not set idle action: \"%s\"", an);
                        }
                    }
                    else
                    {
                        SetAction(nullptr, curMove->tblend, 0.0f, turnSpeed);
                        curIdleIndex = -1;
                        if (noBlendTime <= 0.0f)
                            core.Trace("Character: No set idle animation!!!");
                    }
                    curMove = nullptr;
                }
            }
        }
        else
        {
            // Combat mode

            if (fgtSetType == fgt_blockbreak)
            {
                int i = 0;
            }

            // a block held while walking changes its clip with the direction
            const bool blockTurns = fgtCurType == fgt_block && fgtSetType == fgt_block && fgtSetIndex != fgtCurIndex;
            if (!fightTbl[fgtCurType][fgtSetType] && !blockTurns)
                return;
            // A strike asked for while the block is still being raised waits for the raise to end.
            if (blockRaising && fgtSetType < fgt_fire)
            {
                if (BlockStillRising())
                    return;
                blockRaising = false;
            }
            bool isSet = false;
            if (fgtSetType != fgt_none)
            {
                isParryState = false;
                isFeintState = false;
                isRecoilState = false;
                /*
                        if(storm::iEquals(characterID, "Blaze"))
                        {
                          entid_t eid;
                          core.FindClass(&eid, "ILogAndActions", 0);
                          char sbuf[256];
                          sprintf_s(sbuf, "Set act: %s", fightNamesTbl[fgtSetType]);
                          core.Send_Message(eid, "lls", 45020, false, sbuf);
                          if(fgtCurType == fgt_blockhit && fgtSetType == fgt_blockhit)
                          {
                            int i = 0;
                          }
                        }
                 */
                std::string weapon_id = "blade";
                VDATA *pdat = core.Event("eGetWeaponID", "s", characterID);
                if (pdat)
                {
                    weapon_id = pdat->GetString();
                }
                else
                {
                    // The scripts own the weapon kind; without their handler every fighter fights as a blade and
                    // the axe's chopping attacks and blocks are never chosen.
                    static bool reported = false;
                    if (!reported)
                    {
                        reported = true;
                        core.Trace("ERROR: Character fight: no eGetWeaponID handler; weapons are treated as \"blade\"");
                    }
                }
                VDATA *vd = nullptr;
                float recoilDist;

                switch (fgtSetType)
                {
                case fgt_attack_fast: // Quick hit
                    if (!(isSet = SetAction(AttackAction(attackFast[fgtSetIndex]).name, AttackAction(attackFast[fgtSetIndex]).tblend, 0.0f, 4.0f)))
                    {
                        core.Trace("Character animation: not set fast attack action: \"%s\"",
                                   attackFast[fgtSetIndex].name);
                    }
                    else
                    {
                        core.Send_Message(blade, "ll", MSG_BLADE_TRACE_ON, 0);
                        core.Event("Event_ChrSnd_Attack", "is", GetId(), "fast");
                        // boal transfer at the moment of hit core.Event ("ChrFgtActApply", "is", GetId (),
                        camRotWait = camRotMax = 0.3f;
                        impulse += 5.0f * GetEnemyDirForImpulse();
                    }
                    break;
                case fgt_attack_force: // Slash and lunge with a slashing blow
                    if (storm::iEquals(weapon_id, "topor") && fgtSetIndex == 3)
                    {
                        // if with an ax, then the lunge is changed to a chopping blow
                        fgtSetIndex = rand() % 2;
                    }
                    if (!(isSet =
                              SetAction(AttackAction(attackForce[fgtSetIndex]).name, AttackAction(attackForce[fgtSetIndex]).tblend, 0.0f, 4.0f)))
                    {
                        core.Trace("Character animation: not set force attack action: \"%s\"",
                                   attackForce[fgtSetIndex].name);
                    }
                    else
                    {
                        core.Send_Message(blade, "ll", MSG_BLADE_TRACE_ON, 0);
                        core.Event("Event_ChrSnd_Attack", "is", GetId(), "force");
                        // boal transfer at the moment of hit core.Event ("ChrFgtActApply", "is", GetId (),
                        camRotWait = camRotMax = 0.3f;
                        impulse += 2.5f * GetEnemyDirForImpulse();
                    }
                    break;
                case fgt_attack_round: // Circular blow
                    if (!(isSet =
                              SetAction(AttackAction(attackRound[fgtSetIndex]).name, AttackAction(attackRound[fgtSetIndex]).tblend, 0.0f, 4.0f)))
                    {
                        core.Trace("Character animation: not set round attack action: \"%s\"",
                                   attackRound[fgtSetIndex].name);
                    }
                    else
                    {
                        core.Send_Message(blade, "ll", MSG_BLADE_TRACE_ON, 0);
                        core.Event("Event_ChrSnd_Attack", "is", GetId(), "round");
                        // boal transfer at the moment of hit core.Event ("ChrFgtActApply", "is", GetId (),
                        camRotWait = camRotMax = 0.8f;
                    }
                    break;
                case fgt_attack_break: // Piercing blow
                    if (!(isSet =
                              SetAction(AttackAction(attackBreak[fgtSetIndex]).name, AttackAction(attackBreak[fgtSetIndex]).tblend, 0.0f, 4.0f)))
                    {
                        core.Trace("Character animation: not set break attack action: \"%s\"",
                                   attackBreak[fgtSetIndex].name);
                    }
                    else
                    {
                        core.Send_Message(blade, "ll", MSG_BLADE_TRACE_ON, 0);
                        core.Event("Event_ChrSnd_Attack", "is", GetId(), "break");
                        // boal transfer at the moment of hit core.Event ("ChrFgtActApply", "is", GetId (),
                        camRotWait = camRotMax = 0.3f;
                        impulse += 1.0f * GetEnemyDirForImpulse();
                    }
                    break;
                case fgt_attack_feint: // Feint - special trick
                    if (!(isSet =
                              SetAction(attackFeint[fgtSetIndex].name, attackFeint[fgtSetIndex].tblend, 0.0f, 4.0f)))
                    {
                        core.Trace("Character animation: not set feint action: \"%s\"", attackFeint[fgtSetIndex].name);
                    }
                    else
                    {
                        core.Send_Message(blade, "ll", MSG_BLADE_TRACE_ON, 0);
                        core.Event("Event_ChrSnd_Attack", "is", GetId(), "feint");
                        core.Event("ChrFgtActApply", "is", GetId(), FGT_ATTACK_FEINT);
                        camRotWait = camRotMax = 0.3f;
                    }
                    break;
                case fgt_attack_feintc: // Attacking continuation of the feint
                    if (!(isSet =
                              SetAction(attackFeintC[fgtSetIndex].name, attackFeintC[fgtSetIndex].tblend, 0.0f, 4.0f)))
                    {
                        core.Trace("Character animation: not set feint action: \"%s\"", attackFeintC[fgtSetIndex].name);
                    }
                    else
                    {
                        core.Send_Message(blade, "ll", MSG_BLADE_TRACE_ON, 0);
                        core.Event("Event_ChrSnd_Attack", "is", GetId(), "feintc");
                        core.Event("ChrFgtActApply", "is", GetId(), "feintc"); // boal eating energy for success
                        camRotWait = camRotMax = 0.3f;
                    }
                    break;
                case fgt_fire: // Pistol shot
                    core.Send_Message(blade, "ll", MSG_BLADE_TRACE_OFF, 0);
                    priorityAction.SetName(quickShotName.empty() ? shot.name : quickShotName.c_str());
                    priorityAction.tblend = shot.tblend;
                    priorityActionMoveSpd = 0.0f;
                    priorityActionRotSpd = 3.0f;
                    fgtCurType = fgtSetType = fgt_none;
                    fgtSetIndex = -1;
                    isFired = false;
                    break;
                case fgt_hit_attack: { // The reaction of hitting a character putting him into the stall
                    if (stunChance)
                    {
                        if (rand() % 100 >= stunChance)
                        {
                            break;
                        }
                    }
                    else
                    {
                        // COAS vanilla
                        if (IsPlayer() && rand() % 100 >= 50)
                        {
                            break;
                        }
                    }

                    core.Send_Message(blade, "ll", MSG_BLADE_TRACE_OFF, 0);
                    if (!(isSet = SetAction(hit[fgtSetIndex].name, hit[fgtSetIndex].tblend, 0.0f, 1.0f, true)))
                    {
                        core.Trace("Character animation: not set fight attack hit action: \"%s\"",
                                   hit[fgtSetIndex].name);
                    }
                    break;
                }
                case fgt_blockbreak: // The reaction of hitting a character putting him into the stall
                    core.Send_Message(blade, "ll", MSG_BLADE_TRACE_OFF, 0);
                {
                    const ActionCharacter &clip = BlockBreakClip(fgtSetIndex);
                    if (!(isSet = SetAction(clip.name, clip.tblend, 0.0f, 1.0f, true)))
                    {
                        core.Trace("Character animation: not set fight blockbreak action: \"%s\"", clip.name);
                    }
                    break;
                }
                case fgt_hit_feint: // The reaction from the feint putting him into the stall
                    core.Send_Message(blade, "ll", MSG_BLADE_TRACE_OFF, 0);
                    if (!(isSet = SetAction(hitFeint.name, hitFeint.tblend, 0.0f, 0.0f, true)))
                    {
                        core.Trace("Character animation: not set fight feint hit action: \"%s\"", hitFeint.name);
                    }
                    break;
                case fgt_hit_parry: // Parry reaction putting him into stall
                    core.Send_Message(blade, "ll", MSG_BLADE_TRACE_OFF, 0);
                    if (!(isSet = SetAction(hitParry.name, hitParry.tblend, 0.0f, 0.0f, true)))
                    {
                        core.Trace("Character animation: not set fight parry hit action: \"%s\"", hitParry.name);
                    }
                    core.Event("ChrFgtActApply", "is", GetId(), "hit_parry");
                    break;
                case fgt_hit_round: // Knockback reaction with a circular hit
                    core.Send_Message(blade, "ll", MSG_BLADE_TRACE_OFF, 0);
                    impulse.x -= 3.0f * sinf(ay);
                    impulse.z -= 3.0f * cosf(ay);
                    if (!(isSet = SetAction(hitRound.name, hitRound.tblend, 0.0f, 0.0f, true)))
                    {
                        core.Trace("Character animation: not set fight round hit action: \"%s\"", hitRound.name);
                    }
                    break;
                case fgt_hit_fire: { // The reaction from the shot, putting him into stall
                    if (stunChance)
                    {
                        if (rand() % 100 >= stunChance)
                        {
                            break;
                        }
                    }
                    else
                    {
                        // COAS vanilla
                        if (IsPlayer() && rand() % 100 >= 50)
                        {
                            break;
                        }
                    }

                    core.Send_Message(blade, "ll", MSG_BLADE_TRACE_OFF, 0);
                    if (!(isSet = SetAction(hitFire.name, hitFire.tblend, 0.0f, 0.0f, true)))
                    {
                        core.Trace("Character animation: not set fight fire hit action: \"%s\"", hitFire.name);
                    }
                    break;
                }
                case fgt_block: // Saber protection
                    core.Send_Message(blade, "ll", MSG_BLADE_TRACE_OFF, 0);
                    if (fgtSetIndex > 0)
                    {
                        isSet = PlayBlockWalk(static_cast<storm::location::MoveDir>(fgtSetIndex),
                                              storm::iEquals(weapon_id, "topor"), blockTurns);
                    }
                    else if (storm::iEquals(weapon_id, "topor"))
                    {
                        if (!(isSet = SetAction(blockaxe.name, blockaxe.tblend, 0.0f, 5.0f, true)))
                        {
                            core.Trace("Character animation: not set block action: \"%s\"", blockaxe.name);
                        }
                        else if (blockRaising)
                            blockRaiseTime = blockaxe.tblend;
                    }
                    else
                    {
                        if (!(isSet = SetAction(block.name, block.tblend, 0.0f, 5.0f, true)))
                        {
                            core.Trace("Character animation: not set block action: \"%s\"", block.name);
                        }
                        else if (blockRaising)
                            blockRaiseTime = block.tblend;
                    }
                    break;
                case fgt_blockhit: // Saber protection
                    if (storm::iEquals(characterID, "Blaze"))
                    // boal did not find a better one, but ours always has this ID, it will work
                    {
                        if (rand() % 100 >= 65)
                            break; // boal doesn't always break into animation
                    }
                    core.Send_Message(blade, "ll", MSG_BLADE_TRACE_OFF, 0);
                    if (storm::iEquals(weapon_id, "topor"))
                    {
                        if (!(isSet = SetAction(blockaxehit.name, blockaxehit.tblend, 0.0f, 2.0f, true)))
                        {
                            core.Trace("Character animation: not set block axe hit action: \"%s\"", blockaxehit.name);
                        }
                    }
                    else
                    {
                        if (!(isSet = SetAction(blockhit.name, blockhit.tblend, 0.0f, 2.0f, true)))
                        {
                            core.Trace("Character animation: not set block hit action: \"%s\"", blockhit.name);
                        }
                    }
                    break;
                case fgt_parry: // Parry, a defensive move putting the opponent into a stall
                    core.Send_Message(blade, "ll", MSG_BLADE_TRACE_OFF, 0);
                    if (!(isSet = SetAction(parry[fgtSetIndex].name, parry[fgtSetIndex].tblend, 0.0f, 5.0f)))
                    {
                        core.Trace("Character animation: not set block(parry) action: \"%s\"", parry[fgtSetIndex].name);
                    }
                    break;
                case fgt_recoil: // Bounce back
                    core.Send_Message(blade, "ll", MSG_BLADE_TRACE_OFF, 0);
                    PlaySound("recoil", true);
                    vd = core.Event("GetCharacterRecoilDistance", "is", GetId(), "recoil");
                    recoilDist = 2.0f;
                    if (vd)
                    {
                        vd->Get(recoilDist);
                    }
                    impulse.x -= recoilDist * sinf(ay);
                    impulse.z -= recoilDist * cosf(ay);
                    priorityAction.SetName(recoil.name); // to check the end of the animation
                    if (!(isSet = SetAction(recoil.name, recoil.tblend, -3.0f, 0.0f)))
                    {
                        core.Trace("Character animation: not set recoil action: \"%s\"", recoil.name);
                    }
                    break;
                case fgt_strafe_l: // Bounce to the left
                    core.Send_Message(blade, "ll", MSG_BLADE_TRACE_OFF, 0);
                    recoilSound = SOUND_INVALID_ID; // PlaySound("recoil", true);
                    vd = core.Event("GetCharacterRecoilDistance", "is", GetId(), "strafe");
                    recoilDist = 15.0f;
                    if (vd)
                    {
                        vd->Get(recoilDist);
                    }
                    impulse += recoilDist * glm::vec3(-cosf(ay), 0.0f, sinf(ay));
                    if (!(isSet = SetAction(strafe_l.name, strafe_l.tblend, 0.0f, 0.0f)))
                    {
                        core.Trace("Character animation: not set recoil action: \"%s\"", strafe_l.name);
                    }
                    break;
                case fgt_strafe_r: // Bounce to the left
                    core.Send_Message(blade, "ll", MSG_BLADE_TRACE_OFF, 0);
                    recoilSound = SOUND_INVALID_ID; // PlaySound("recoil", true);
                    vd = core.Event("GetCharacterRecoilDistance", "is", GetId(), "strafe");
                    recoilDist = 15.0f;
                    if (vd)
                    {
                        vd->Get(recoilDist);
                    }
                    impulse -= recoilDist * glm::vec3(-cosf(ay), 0.0f, sinf(ay));
                    if (!(isSet = SetAction(strafe_r.name, strafe_r.tblend, 0.0f, 0.0f)))
                    {
                        core.Trace("Character animation: not set recoil action: \"%s\"", strafe_l.name);
                    }
                    break;
                }
                if (isSet)
                {
                    animSpeed = FightAnimSpeed(fgtSetType);
                    fgtCurType = fgtSetType;
                    fgtCurIndex = fgtSetIndex;

                    if (fgtCurType == fgt_block || fgtCurType == fgt_blockhit)
                    {
                        blockStart = std::chrono::steady_clock::now();
                    }
                }
                fgtSetType = fgt_none;
                fgtSetIndex = -1;
                curMove = nullptr;
                curIdleIndex = -1;
            }
            else
            {
                core.Send_Message(blade, "ll", MSG_BLADE_TRACE_OFF, 0);
                if (directional && StepStride())
                {
                    PlayDirectionalClip();
                }
                else if (!directional && isMove)
                {
                    curIdleIndex = -1;
                    if (!IsRun())
                    {
                        if (!isBack)
                        {
                            // Striving forward
                            if (curMove != &fightwalk)
                            {
                                curMove = &fightwalk;
                                if (!SetAction(curMove->name, curMove->tblend, curMove->speed, curMove->turnspd))
                                {
                                    core.Trace("Character animation: not set fight walk action: \"%s\"", curMove->name);
                                }
                            }
                        }
                        else
                        {
                            // Walking back
                            if (curMove != &fightbackwalk)
                            {
                                curMove = &fightbackwalk;
                                if (!SetAction(curMove->name, curMove->tblend, curMove->speed, curMove->turnspd))
                                {
                                    core.Trace("Character animation: not set fight back walk action: \"%s\"",
                                               curMove->name);
                                }
                            }
                        }
                    }
                    else
                    {
                        if (!isBack)
                        {
                            // Running forward
                            if (curMove != &fightrun)
                            {
                                curMove = &fightrun;
                                if (!SetAction(curMove->name, curMove->tblend, curMove->speed, curMove->turnspd))
                                {
                                    core.Trace("Character animation: not set fight run action: \"%s\"", curMove->name);
                                }
                            }
                        }
                        else
                        {
                            // Running back
                            if (curMove != &fightbackrun)
                            {
                                curMove = &fightbackrun;
                                if (!SetAction(curMove->name, curMove->tblend, curMove->speed, curMove->turnspd))
                                {
                                    core.Trace("Character animation: not set fight back run action: \"%s\"",
                                               curMove->name);
                                }
                            }
                        }
                    }
                }
                else
                {
                    float ts;
                    const char *an;
                    // Default standing animation
                    if (!curMove)
                    {
                        // Standing
                        an = FindFightIdleAnimation(ts);
                        if (an)
                        {
                            if (!SetIdleAction(an, ts))
                            {
                                curIdleIndex = -1;
                                if (noBlendTime <= 0.0f)
                                    core.Trace("Character animation: not set fight idle \"%s\" action", an);
                            }
                        }
                        else
                        {
                            if (noBlendTime <= 0.0f)
                                core.Trace("Character: No set idle animation!!!");
                            SetAction(nullptr, 0.3f, 0.0f, turnSpeed);
                            curIdleIndex = -1;
                        }
                    }
                    else
                    {
                        // Stay
                        an = FindFightIdleAnimation(ts);
                        if (an)
                        {
                            if (!SetIdleAction(an, ts))
                            {
                                curIdleIndex = -1;
                                if (noBlendTime <= 0.0f)
                                    core.Trace("Character animation: not set fight idle \"%s\" action", an);
                            }
                        }
                        else
                        {
                            SetAction(nullptr, curMove->tblend, 0.0f, turnSpeed);
                            if (noBlendTime <= 0.0f)
                                core.Trace("Character: No set idle animation!!!");
                            curIdleIndex = -1;
                        }
                        curMove = nullptr;
                    }
                }
            }
        }
    }
}

const char *Character::FindIdleAnimation(float &tblend)
{
    // Custom animation
    if (userIdle.name)
    {
        curIdleIndex = -1;
        tblend = userIdle.tblend;
        return userIdle.name;
    }
    // Standard animation
    if (fabsf(isTurn) <= (curIdleIndex >= 0 ? 0.8f : 0.1f))
    {
        if (numActionIdles <= 0)
        {
            tblend = 0.0f;
            return nullptr;
        }
        if (!isLockIdleForCamera)
        {
            if (curIdleIndex < 0)
            {
                // calculate the current probabilities and the total probability
                float allp = 0.0f;
                int32_t i;
                for (i = 0; i < numActionIdles; i++)
                    allp += actionIdle[i].p;
                // Current action
                const float rnd = rand() * allp / RAND_MAX;
                // Choose from the list the one that we will play
                allp = 0.0f;
                for (i = 0; i < numActionIdles; i++)
                {
                    allp += actionIdle[i].p;
                    if (rnd < allp)
                        break;
                }
                if (i >= numActionIdles)
                    i = numActionIdles - 1;
                curIdleIndex = i;
            }
        }
        else
            curIdleIndex = 0;
        tblend = actionIdle[curIdleIndex].tblend;
        isActiveState = false;
        return actionIdle[curIdleIndex].name;
    }
    curIdleIndex = -1;
    // Turn
    if (isTurn < 0)
    {
        tblend = actionTurnL.tblend;
        return actionTurnL.name;
    }
    tblend = actionTurnR.tblend;
    return actionTurnR.name;
    return nullptr;
}

const char *Character::FindFightIdleAnimation(float &tblend)
{
    // Custom animation
    if (userIdle.name)
    {
        curIdleIndex = -1;
        tblend = userIdle.tblend;
        return userIdle.name;
    }
    if (curIdleIndex < 0 || curIdleIndex >= numFightActionIdles)
    {
        // calculate the current probabilities and the total probability
        float allp = 0.0f;
        int32_t i;
        for (i = 0; i < numFightActionIdles; i++)
            allp += actionFightIdle[i].p;
        // Current action
        const float rnd = rand() * allp / RAND_MAX;
        // Choose from the list the one that we will play
        allp = 0.0f;
        for (i = 0; i < numFightActionIdles; i++)
        {
            allp += actionFightIdle[i].p;
            if (rnd < allp)
                break;
        }
        if (i >= numFightActionIdles)
            i = numFightActionIdles - 1;
        if (recoilLook)
        {
            curIdleIndex = 7; // play the teaser after bouncing
            recoilLook = false;
        }
        else
            curIdleIndex = i;
    }
    if (fabsf(isTurn) <= (curIdleIndex >= 0 ? 0.8f : 0.1f))
        isActiveState = false;
    tblend = actionFightIdle[curIdleIndex].tblend;
    return actionFightIdle[curIdleIndex].name;
    /*
    // Standard animation
    if(fabsf(isTurn) <= 0.0001f)
    {
      tblend = actionFightIdle[curIdleIndex].tblend;
      return actionFightIdle[curIdleIndex].name;
    }else{
      // Turn
      if(isTurn < 0)
      {
        tblend = actionFightIdle[curIdleIndex].tblend;
        return actionFightIdle[curIdleIndex].name;
      }else{
        tblend = actionFightIdle[curIdleIndex].tblend;
        return actionFightIdle[curIdleIndex].name;
      }
    }
    return null;
    */
}

Character *Character::FindDialogCharacter()
{
    auto *const location = GetLocation();
    if (IsFight() || liveValue < 0 || deadName)
        return nullptr;
#ifdef STORM_TOUCH_UI
    // Touch: the talk button is this target and a tap talks to it; taken within the enter reach
    // and kept within the wider exit reach, so it does not flicker (android_dialog_target.hpp).
    auto fndCharacter = location->supervisor.FindCharacters(this, storm::android::dialogExit.radius);
    std::vector<storm::android::DialogCandidate> candidates;
    candidates.reserve(fndCharacter.size());
    for (const auto &fc : fndCharacter)
        candidates.push_back({fc.c->GetId(), fc.dx, fc.dy, fc.dz, fc.d2, !(fc.c->IsFight() || fc.c->liveValue < 0 || fc.c->deadName)});
    androidDialogTarget = storm::android::dialogTargetChoice(candidates, ay, androidDialogTarget);
    for (const auto &fc : fndCharacter)
        if (fc.c->GetId() == androidDialogTarget) return fc.c;
    androidDialogTarget = invalid_entity;
    return nullptr;
#else
    // Find the surrounding characters
    auto fndCharacter = location->supervisor.FindCharacters(this, 3.0f);
    if (fndCharacter.empty())
        return nullptr;
    // Choosing the best
    float minDst;
    int32_t j = -1;
    for (size_t i = 0; i < fndCharacter.size(); i++)
    {
        Supervisor::FindCharacter &fc = fndCharacter[i];
        // If we are at war, then we do not talk to him
        if (fc.c->IsFight() || fc.c->liveValue < 0 || fc.c->deadName)
            continue;
        if (fabsf(fc.dy) > 2.0f)
            continue;
        float d = sqrtf(fc.d2);
        // Angles
        static const float testAng = cosf(0.5f * CHARACTER_DIALOG_ANG * (3.1415926535f / 180.0f));
        float cs = -1.0f;
        if (fc.d2 > 0.0f)
            cs = (fc.dx * sinf(ay) + fc.dz * cosf(ay)) / d;
        if (cs < testAng)
            continue;
        // Distance based on angle
        d /= cs;
        if (j >= 0)
        {
            if (minDst > d)
            {
                minDst = d;
                j = i;
            }
        }
        else
        {
            minDst = d;
            j = i;
        }
    }
    if (j >= 0)
        return fndCharacter[j].c;
    return nullptr;
#endif
}

bool Character::SetPriorityAction(const char *action)
{
    FinishModeClip();
    priorityAction.SetName(nullptr);
    if (!action)
        return false;
    MODEL *m = Model();
    if (!m)
        return false;
    Animation *a = m->GetAnimation();
    if (!a)
        return false;
    isResetAutoAction = true;
    modeClip = storm::location::ModeClip::none;
    aimClip = storm::location::AimClip::none;
    priorityAction.SetName(action);
    priorityAction.tblend = 0.0f;
    priorityActionMoveSpd = 0.0f;
    priorityActionRotSpd = 0.0f;
    if (!a->Player(1).SetAction(action))
    {
        a->Player(1).SetAction(nullptr);
        priorityAction.SetName(nullptr);
        return false;
    }
    UpdateActionCharacterData(priorityAction, a);
    isSetPriorityAction = false;
    return true;
}

inline void Character::CheckAttackHit(bool isGunBlade, bool blockBypass)
{
    // Get the name of the attack and the reaction
    bool isBlockBreak = false;
    const char *aname;
    FightAction hitReaction;
    switch (fgtCurType)
    {
    case fgt_attack_fast:
        aname = FGT_ATTACK_FAST;
        hitReaction = fgt_hit_attack;
        break;
    case fgt_attack_force:
        aname = FGT_ATTACK_FORCE;
        hitReaction = fgt_hit_attack;
        break;
    case fgt_attack_round:
        aname = FGT_ATTACK_ROUND;
        hitReaction = fgt_hit_round;
        break;
    case fgt_attack_break:
        aname = FGT_ATTACK_BREAK;
        hitReaction = fgt_blockbreak;
        isBlockBreak = true;
        break;
    case fgt_attack_feintc:
        aname = FGT_ATTACK_FEINT;
        hitReaction = fgt_hit_feint;
        break;
    default:
        return;
    }
    float attackDist = 2.4f, attackAng = (fgtCurType != fgt_attack_round ? 60.0f : 0.0f);
    MODEL *m = Model();
    if (m)
    {
        Animation *a = m->GetAnimation();
        if (a)
        {
            const char *s = a->Player(0).GetData("Dist");
            if (s && s[0])
                attackDist = static_cast<float>(atof(s));
            s = a->Player(0).GetData("Ang");
            if (s && s[0])
                attackAng = static_cast<float>(atof(s));
        }
    }
    attackHitDone = true;
    const auto &rules = storm::location::fightRules();
    const auto askAttack = [this, aname](const char *event) -> std::optional<float> {
        float value;
        if (VDATA *vd = core.Event(event, "is", GetId(), aname); vd && vd->Get(value))
            return value;
        return std::nullopt;
    };
    const auto reach = rules.Reach({attackDist, attackAng}, askAttack);
    attackDist = reach.distance;
    attackAng = reach.angle;
    // Find the surrounding characters
    auto *const location = GetLocation();
    if (!location)
    {
        return;
    }
    auto fndCharacter = location->supervisor.FindCharacters(this, attackDist, attackAng, 0.1f, 0.0f, false, true);
    if (fndCharacter.empty())
        return;
    // go through all the enemies
    bool isParry = false;
    bool isDodge = false;
    bool isHrrrSound = true;
    bool isUseEnergy = true; // remove energy once boal
    for (size_t i = 0; i < fndCharacter.size(); i++)
    {
        Supervisor::FindCharacter &fc = fndCharacter[i];
        if (fc.c->liveValue < 0 || fc.c->deadName || fc.d2 <= 0.0f)
            continue;
        if (fc.c->isRecoilState)
        {
            int32_t resHit = 0;
            VDATA *vd = core.Event("Check_ChrHitAttack", "iil", GetId(), fc.c->GetId(),
                                   static_cast<int32_t>(fc.c->isRecoilState));
            if (vd && vd->Get(resHit))
            {
                if (resHit == 0)
                {
                    isDodge = true;
                }
            }
        }
        if (fc.c->fgtCurType == fgt_parry && fc.c->isParryState)
        {
            isParry = true;
        }
        else if (fc.c->fgtCurType == fgt_attack_feint && fc.c->isFeintState)
        {
            // boal was a bug, there is no reset animation, so you cannot play the attack clip -->
            // StopFightAnimation (); // stop the NPC itself
            // boal <--
            fc.c->Attack(this, fgt_attack_feintc);
            fc.c->UpdateAnimation(); // boal
        }
        else if (!isDodge)
        {
            float defenceAngle = fabsf(fc.c->ay - atan2f(curPos.x - fc.c->curPos.x, curPos.z - fc.c->curPos.z));
            defenceAngle = fmodf(defenceAngle, PIm2);
            if (defenceAngle > PI)
                defenceAngle = PIm2 - defenceAngle;
            const auto block = rules.Block(
                {(fc.c->fgtCurType == fgt_block || fc.c->fgtCurType == fgt_blockhit) && !fc.c->BlockStillRising(),
                 isBlockBreak, defenceAngle, blockBypass},
                [this, &fc](const char *event) -> std::optional<float> {
                    float value;
                    if (VDATA *vd = core.Event(event, "ii", GetId(), fc.c->GetId()); vd && vd->Get(value))
                        return value;
                    return std::nullopt;
                });
            const bool isBlocked = block.blocked;
            if (isBlocked)
            {
            }
            else
            {
                if (fc.c->fgtCurType >= fgt_attack_fast && fc.c->fgtCurType <= fgt_attack_feintc)
                {
                    fc.c->PlaySound("fgt_collision");
                }
                else
                {
                }
                if (isHrrrSound && (rand() & 3))
                {
                    isHrrrSound = false;
                    core.Event("Event_ChrSnd_Hit", "i", fc.c->GetId());
                }
            }
            fc.c->Hit(block.blockBreaks ? fgt_blockbreak : hitReaction, block.breakKind);
            const bool victimBlocks = fc.c->fgtCurType == fgt_block || fc.c->fgtCurType == fgt_blockhit;
            auto blockHeld = victimBlocks ? std::optional(std::chrono::steady_clock::now() - fc.c->blockStart)
                                          : std::nullopt;
            if (fc.c->FightsByNewerModel())
                blockHeld = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                    std::chrono::duration<float>(fc.c->blockRaised));
            MESSAGE attackEvent;
            rules.ResetAttackEvent(attackEvent, storm::location::landFacts().events,
                                   {GetId(), fc.c->GetId(), aname, isBlocked, isGunBlade, blockHeld, defenceAngle});
            core.Event("Location_CharacterAttack", attackEvent);
            // boal 09/12/06 energy consumption after impact -->
            if (isUseEnergy && fgtCurType != fgt_attack_feintc)
            {
                // for fgt_attack_feintc there is an overexertion in the animation, and here will be a "feint", and
                // it costs 0
                core.Event("ChrFgtActApply", "is", GetId(), aname);
                isUseEnergy = false;
            }
            // boal <--
        }
    }
    if (isParry)
    {
        Hit(fgt_hit_parry);
    }
}

// Find a character who was hit by a pistol
Character *Character::FindGunTarget(float &kDist, bool bOnlyEnemyTest, bool bAbortIfFriend)
{
    CharactersGroups *chrGroup;
    int32_t grp;
    if (bOnlyEnemyTest || bAbortIfFriend)
    {
        chrGroup = static_cast<CharactersGroups *>(core.GetEntityPointer(core.GetEntityId("CharactersGroups")));
        grp = chrGroup->FindGroupIndex(group);
        if (grp < 0)
            return nullptr;
    }

    // Find the surrounding characters
    auto *const location = GetLocation();
    auto fndCharacter = location->supervisor.FindCharacters(this, CHARACTER_FIGHT_FIREDIST, CHARACTER_FIGHT_FIREANG,
                                                            0.4f, 30.0f, false);
    if (fndCharacter.empty())
        return nullptr;
    float minDst;
    int32_t j = -1;
    for (size_t i = 0; i < fndCharacter.size(); i++)
    {
        Supervisor::FindCharacter &fc = fndCharacter[i];
        if (fc.d2 <= 0.0f || fc.c->radius <= 0.0f)
            continue;
        // Determine visibility
        if (!VisibleTest(fc.c))
            continue;
        if (bOnlyEnemyTest)
        {
            const int32_t enemygrpIndex = chrGroup->FindGroupIndex(fc.c->group);
            if (enemygrpIndex < 0)
                continue;
            if (chrGroup->FindRelation(enemygrpIndex, grp).curState != CharactersGroups::rs_enemy)
                continue;
        }
        // looking for a distance with amendments
        fc.d2 = sqrtf(fc.d2);
        float cs = (fc.dx * sinf(ay) + fc.dz * cosf(ay)) / fc.d2;
        cs *= cs * cs;
        if (cs < 0.1f)
            cs = 0.1f;
        const float dist = fc.d2 / cs;
        if (j >= 0)
        {
            if (minDst > dist)
            {
                minDst = dist;
                j = i;
            }
        }
        else
        {
            minDst = dist;
            j = i;
        }
    }

    if (j >= 0)
    {
        if (bAbortIfFriend)
        {
            int32_t enemygrpIndex = chrGroup->FindGroupIndex(fndCharacter[j].c->group);
            if (enemygrpIndex < 0)
                return nullptr;
            if (chrGroup->FindRelation(enemygrpIndex, grp).curState != CharactersGroups::rs_enemy)
                return nullptr;
        }
        kDist = 1.0f - fndCharacter[j].d2 / CHARACTER_FIGHT_FIREDIST;
        if (kDist < 0.0f)
            kDist = 0.0f;
        if (kDist > 1.0f)
            kDist = 1.0f;
        return fndCharacter[j].c;
    }
    return nullptr;
}

void Character::FindNearCharacters(MESSAGE &message)
{
    VDATA *array = message.ScriptVariablePointer();
    VDATA *num = message.ScriptVariablePointer();
    const float rad = message.Float();
    const float ax = message.Float();
    const float viewAng = message.Float();
    const float planeDist = message.Float();
    const bool visTest = message.Long() != 0;
    const bool isSort = message.Long() != 0;
    // Looking for characters
    // Find the surrounding characters
    auto *const location = GetLocation();
    auto fndCharacter = location->supervisor.FindCharacters(this, rad, viewAng, planeDist, ax, isSort);
    auto n = fndCharacter.size();
    if (fndCharacter.empty())
    {
        num->Set(0);
        return;
    }
    num->Set(n);
    if (!n)
        return;
    if (n > static_cast<int32_t>(array->GetElementsNum()))
        array->SetElementsNum(n);
    char buf[64];
    int32_t nn = 0;
    for (int32_t i = 0; i < n; i++)
    {
        // Information
        Supervisor::FindCharacter &fc = fndCharacter[i];
        Assert(fc.c);
        if (!fc.c->AttributesPointer)
            continue;
        // Determine visibility
        if (visTest && !VisibleTest(fc.c))
            continue;
        // Array element: the found ones stand in a row, without places for those skipped
        auto *e = (VDATA *)array->GetArrayElement(nn++);
        // Setting fields
        e->Set("index", fc.c->AttributesPointer->GetAttribute("index"));
        sprintf_s(buf, "%f", sqrtf(fc.d2));
        e->Set("dist", buf);
        sprintf_s(buf, "%f", fc.dx);
        e->Set("dx", buf);
        sprintf_s(buf, "%f", fc.dy);
        e->Set("dy", buf);
        sprintf_s(buf, "%f", fc.dz);
        e->Set("dz", buf);
    }
    num->Set(nn);
}

// Check visibility
bool Character::CharactersVisibleTest(MESSAGE &message)
{
    auto *chr = static_cast<Character *>(core.GetEntityPointer(message.EntityID()));
    if (!chr)
        return false;
    return VisibleTest(chr);
}

// Checking the visibility of two characters
bool Character::VisibleTest(Character *chr)
{
    if (!chr)
        return false;
    auto *const location = GetLocation();
    // Character axis test
    if (location->VisibleTest(curPos + glm::vec3(0.0f, height * 0.9f, 0.0f),
                              chr->curPos + glm::vec3(0.0f, chr->height * 0.97f, 0.0f)))
        return true;
    if (location->VisibleTest(curPos + glm::vec3(0.0f, height * 0.9f, 0.0f),
                              chr->curPos + glm::vec3(0.0f, chr->height * 0.67f, 0.0f)))
        return true;
    if (location->VisibleTest(curPos + glm::vec3(0.0f, height * 0.9f, 0.0f),
                              chr->curPos + glm::vec3(0.0f, chr->height * 0.37f, 0.0f)))
        return true;
    // Trace rays off-center
    if (location->VisibleTest(curPos + glm::vec3(0.0f, height * 0.9f, 0.0f),
                              chr->curPos + glm::vec3(0.3f * cosf(chr->ay), chr->height * 0.8f, -0.3f * sinf(chr->ay))))
        return true;
    if (location->VisibleTest(curPos + glm::vec3(0.0f, height * 0.9f, 0.0f),
                              chr->curPos + glm::vec3(-0.3f * cosf(chr->ay), chr->height * 0.8f, 0.3f * sinf(chr->ay))))
        return true;
    // Hid ...
    return false;
}

// Update weapon state
void Character::UpdateWeapons()
{
    if (isFightWOWps)
    {
        core.RemoveFromLayer(REALIZE, blade);
    }
    else
    {
        core.AddToLayer(REALIZE, blade, 65550);
    }
}

// Get direction towards the enemy to bounce on hit
glm::vec3 Character::GetEnemyDirForImpulse()
{
    auto *chr = static_cast<Character *>(core.GetEntityPointer(enemyAttack));
    if (!chr)
        return glm::vec3(0.0f);
    glm::vec3 dir = chr->curPos - curPos;
    dir.y = 0.0f;
    const float l = storm::math::lengthSquared(dir);
    if (l > 0.0f)
    {
        dir *= 1.0f / sqrtf(l);
        static const float jAng = cosf(20.0f * 3.141592653f / 180.0f);
        if ((dir.x * sinf(ay) + dir.z * cosf(ay)) >= jAng)
        {
            return dir;
        }
    }
    return glm::vec3(0.0f);
}

// Get postfix
const char *Character::GetValueByPrefix(const char *str, const char *pref)
{
    if (!str || !str[0])
        return nullptr;
    if (!pref || !pref[0])
        return nullptr;
    while (true)
    {
        if (*pref == 0)
            return str;
        if (*str++ != *pref++)
            break;
    }
    return nullptr;
}

glm::vec3 Character::GetHandLightPos()
{
    if (m_handLightPlace)
        return curPos + glm::vec3(std::sin(ay) * m_handLightPlace->y, m_handLightPlace->x,
                                  std::cos(ay) * m_handLightPlace->y);
    MODEL *mdlChr = Model();
    NODE *mdlNode = mdlChr ? mdlChr->GetNode(0) : nullptr;
    if (mdlNode)
    {
        int32_t sti = -1;
        auto idLocator = mdlNode->geo->FindName(m_pcHandLightLocator);

        if ((sti = mdlNode->geo->FindLabelN(sti + 1, idLocator)) > -1)
        {
            Animation *ani = mdlChr->GetAnimation();
            glm::mat4 *bones = &ani->GetAnimationMatrix(0);

            GEOS::LABEL lb;
            mdlNode->geo->GetLabel(sti, lb);
            glm::mat4 mt;
            storm::math::vx(mt) = glm::vec3(lb.m[0][0], lb.m[0][1], lb.m[0][2]);
            storm::math::vy(mt) = glm::vec3(lb.m[1][0], lb.m[1][1], lb.m[1][2]);
            storm::math::vz(mt) = glm::vec3(lb.m[2][0], lb.m[2][1], lb.m[2][2]);
            storm::math::pos(mt) = glm::vec3(lb.m[3][0], lb.m[3][1], lb.m[3][2]);

            glm::mat4 mbn = bones[lb.bones[0]] * mt;
            storm::math::pos(mbn).x *= -1.0f;
            storm::math::vx(mbn).x *= -1.0f;
            storm::math::vy(mbn).x *= -1.0f;
            storm::math::vz(mbn).x *= -1.0f;

            glm::mat4 scl;
            storm::math::vx(scl).x = -1.0f;
            storm::math::vy(scl).y = 1.0f;
            storm::math::vz(scl).z = 1.0f;
            mbn = glm::mat4(mbn) * scl;

            return storm::math::pos(mdlChr->mtx * mbn);
        }
    }

    return glm::vec3(0.f, 0.f, 0.f);
}

// boal -->
void Character::StopFightAnimation()
{
    FinishModeClip();
    MODEL *m = Model();
    Animation *a = nullptr;
    if (m)
        a = m->GetAnimation();
    if (a)
    {
        priorityAction.SetName(nullptr);
        a->Player(0).Pause();
        a->Player(0).SetPosition(1.0f);
        fgtSetType = fgtCurType = fgt_none;
    }
}

// boal <--

bool Character::CheckObstacle(float fx, float fz, float fzlen)
{
    const float ca = cosf(ay);
    const float sa = sinf(ay);
    const float fdx = fx * ca + fz * sa;
    const float fdz = fz * ca - fx * sa;
    const float fk = fzlen / sqrtf(fdx * fdx + fdz * fdz);
    const float xmed = curPos.x + fdx;
    const float zmed = curPos.z + fdz;
    const float xbeg = xmed - fk * fdz;
    const float xend = xmed + fk * fdz;
    const float zbeg = zmed + fk * fdx;
    const float zend = zmed - fk * fdx;

    float fTrace;
    float fHDist;
    glm::vec3 vsrc, vdst;

    auto *const location = GetLocation();

    // check the midpoint
    vsrc = glm::vec3(xmed, 50.f, zmed);
    vdst = glm::vec3(xmed, -50.f, zmed);
    fTrace = location->GetPtcData().Trace(vsrc, vdst);
    if (fTrace < 0.f || fTrace > 1.f)
        return true;
    fHDist = vsrc.y + fTrace * (vdst.y - vsrc.y) - curPos.y;
    if (fHDist * fHDist > 0.25f)
        return true;

    // check the starting point
    vsrc = glm::vec3(xbeg, 50.f, zbeg);
    vdst = glm::vec3(xbeg, -50.f, zbeg);
    fTrace = location->GetPtcData().Trace(vsrc, vdst);
    if (fTrace < 0.f || fTrace > 1.f)
        return true;
    fHDist = vsrc.y + fTrace * (vdst.y - vsrc.y) - curPos.y;
    if (fHDist * fHDist > 0.25f)
        return true;

    // check the end point
    vsrc = glm::vec3(xend, 50.f, zend);
    vdst = glm::vec3(xend, -50.f, zend);
    fTrace = location->GetPtcData().Trace(vsrc, vdst);
    if (fTrace < 0.f || fTrace > 1.f)
        return true;
    fHDist = vsrc.y + fTrace * (vdst.y - vsrc.y) - curPos.y;
    if (fHDist * fHDist > 0.25f)
        return true;

    return false;
}

int32_t Character::GetRandomIndexByObstacle(ObstacleZone *pZone, int32_t num)
{
    int32_t n, m, i, q;

    // find the number of zones used
    q = 0;
    for (i = 0; i < num; i++)
        if (pZone[i].use)
            q++;

    while (q > 0)
    {
        // find a random number from still used zones
        n = rand() % q;
        m = 0;
        for (i = 0; i < num; i++)
        {
            if (!pZone[i].use)
                continue;
            if (m == n)
                break;
            m++;
        }

        // there is nothing here
        if (i == num)
            break;

        // check the area for obstacles in it
        if (pZone[i].x == 0 && pZone[i].z == 0)
            return i;
        if (!CheckObstacle(pZone[i].x, pZone[i].z, pZone[i].dw))
            return i;

        // mark the zone as unused
        pZone[i].use = false;
        q--;
    }
    return -1;
}

Location *Character::GetLocation()
{
    auto *const location = static_cast<Location *>(core.GetEntityPointer(loc_id));

    if (location)
        return location;

    loc_id = core.GetEntityId("location");
    return static_cast<Location *>(core.GetEntityPointer(loc_id));
}

bool Character::CheckShotOnlyEnemyTest() const
{
    auto *vd = core.Event("NPC_Event_ShotOnlyEnemyTest", "i", GetId());
    int32_t tmpBool = 0;
    if (vd)
    {
        vd->Get(tmpBool);
    }
    return tmpBool != 0;
}

//    Spirenkov Maxim aka Sp-Max Shaman, 2001
//

#pragma once

#include <memory>
#include <optional>
#include <string>
#include <chrono>

#include "animation.h"
#include "character_interaction.hpp"
#include "fight_input.hpp"
#include "aiming.hpp"
#include "fight_mode.hpp"
#include "hit_stun.hpp"
#include "locomotion.hpp"
#include "storm_glm.h"
#include "model.h"
#include "string_compare.hpp"
#include "vma.hpp"

class Location;
class MODEL;
class Animation;
class LocatorArray;
class Supervisor;
class VSoundService;
class PtcData;

#define CHARACTER_ATTACK_DIST 2.4f // Maximum attack distance (m)
#define CHARACTER_ATTACK_ANG 60.0f // Maximum angle of attack (degrees)
#define CHARACTER_BLOCK_ANG 50.0f  // Maximum angle of block (degrees)
#define CHARACTER_FIGHT_FIREDIST 25.0f // meters
#define CHARACTER_MAX_JMP_STEPS 50
#define CHARACTER_COS_STAIR 0.9f // The ground under a character is stairs where its slope cosine is not above this

namespace storm::location
{
struct CharacterMotion;
struct ShotProfile;
}

class Character : public Entity
{
    float hScale;
    float wScale;

    friend Supervisor;
    friend storm::location::CharacterMotion;

    struct ActionCharacter
    {
        ActionCharacter();
        ~ActionCharacter();
        void SetName(const char *_name);
        void ChangeName(const char *_name);
        // A clip the musket has its own of: the name in the form the fight mode plays (fight_mode.hpp actionInMode)
        void ChangeName(const char *_name, bool musket);

        char *name;   // Action name
        float tblend; // Blending start time
    };

    // Move action
    struct ActionMove : public ActionCharacter
    {
        ActionMove();
        float speed;   // Travel speed for a given action m / s
        float turnspd; // Turn speed rad / sec
        storm::location::Easing easing = storm::location::Easing::none; // the speed curve of a start / stop clip
        bool inAnimation = false; // the animation set has this action
    };

    // Inaction action
    struct ActionIdle : public ActionCharacter
    {
        ActionIdle();
        float p; // The overall probability of choosing this action
    };

    // Combat actions

    // Attack
    struct ActionFightAttack : ActionCharacter
    {
        float hitTime; // Hit response time
    };

    // Death action
    struct ActionDead : public ActionIdle
    {
        ActionDead();
        float ang; // Fall direction
    };

    struct Blender
    {
        Blender();
        void Blend(float _old, float _new, float _time);
        bool Update(float dltTime);
        float Get() const;

        float old;
        float dlt;
        float kTime;
        float time;
    };

    struct Detector
    {
        Detector(LocatorArray *_la);
        void Check(float dltTime, Character *ch);
        void Exit(Character *ch);

        LocatorArray *la;
        int32_t lastLocator;
        float timeInLocator;
        float lastEventTime;
    };

    friend Detector;

    class RTuner : public MODEL::RenderTuner
    {
        void Set(MODEL *model, VRenderer *rs) override;
        void Restore(MODEL *model, VRenderer *rs) override;

      public:
        RTuner();
        float alpha;
        float chrAlpha;
        float camAlpha;
        float scriptAlpha = 1.0f; // the scripts' fade (FadeVisual)
        float selected;
        Character *character;
        bool isVisible;

        float GetAlpha() const;
    };

    class EventListener : public AnimationEventListener
    {
      public:
        Character *character;
        // Accept event
        void Event(Animation *animation, int32_t index, int32_t eventID, AnimationEvent event) override;
        // Accept event
        void Event(Animation *animation, int32_t playerIndex, const char *eventName) override;
    };

    friend RTuner;
    friend EventListener;

    struct ObstacleZone
    {
        float x, z;
        float dw;
        bool use;
    };

  protected:
    enum FightAction
    {
        fgt_none = 0,
        // There is no fighting
        fgt_attack_fast,
        // Quick hit
        fgt_attack_force,
        // Swipe
        fgt_attack_round,
        // Circular blow
        fgt_attack_break,
        // Piercing blow
        fgt_attack_feint,
        // Feint - special trick
        fgt_attack_feintc,
        // Continuation of the feint in case of a counterattack
        fgt_fire,
        // Pistol shot
        fgt_hit_attack,
        // The reaction of hitting a character putting him into the stall
        fgt_hit_feint,
        // The reaction from the feint putting him into the stall
        fgt_hit_parry,
        // The parry reaction putting him into the stall
        fgt_hit_round,
        // Knockback reaction with a circular hit
        fgt_hit_fire,
        // The reaction from the shot, putting him into stall
        fgt_block,
        // Saber protection
        fgt_blockhit,
        // Saber protection
        fgt_blockbreak,
        // Punching the block
        fgt_parry,
        // Parry, a defensive move putting the opponent into a stall
        fgt_recoil,
        // Bounce back
        fgt_strafe_l,
        // Bounce to the left
        fgt_strafe_r,
        // Bounce right
        fgt_max,
    };

  public:
    Character();
    virtual ~Character();

    bool Init() override;
    uint64_t ProcessMessage(MESSAGE &message) override;
    // Changing an attribute
    uint32_t AttributeChanged(ATTRIBUTES *apnt) override;

    void ProcessStage(Stage, uint32_t) override
    {
    }

    void SetSignModel();
    void SetSignTechnique();
    void ReadFightActions(ATTRIBUTES *at, ActionCharacter actions[4], int32_t &counter, bool musketClips);
    void ReadBlockBreaks(ATTRIBUTES *actions);
    // The clip of a broken block of variant `kind` (BlockBreak), each variant's clips in turn without repeats
    const ActionCharacter &BlockBreakClip(int32_t kind);

    virtual bool PostInit()
    {
        return true;
    };

    virtual uint64_t ChlProcessMessage(int32_t messageID, MESSAGE &message)
    {
        return 0;
    };

    void AlreadyDeleted();

    // Character model
  public:
    // Get a character model
    MODEL *Model() const;

    // Move model to point x, y, z
    bool Teleport(float x, float y, float z);
    // Move the model to point x, y, z and direct along ay
    bool Teleport(float x, float y, float z, float ay);
    // Move model to locator
    // force: place there even off the walk patch
    bool Teleport(const char *group, const char *locator, bool force = true);
    // Gives up the held seat (if any): IgnoreCollision comes back to what it was before
    void ReleaseSeat();

    // Set loading positions
    void SetSavePosition();
    // Delete loading positions
    void DelSavePosition(bool isTeleport);
    // Save parameters
    virtual void SetSaveData(ATTRIBUTES *sdata){};
    // Restore parameters
    virtual void GetSaveData(ATTRIBUTES *sdata){};
    void StopFightAnimation(); // boal

  protected:
    virtual void CharacterTeleport(){};

    virtual void HitChild(bool isInBlock){};

    // Character animation
  protected:
    enum class HeadLookState
    {
        dflt,
        camera,
        character,
        point,
    };

    // Character commands
  public:
    // To go
    void StartMove(bool isBack = false);
    // Directional locomotion: walk in this direction relative to the heading.
    void StartMove(storm::location::MoveDir dir);
    // Directional locomotion: the intent's direction (none: stop), gait and sprint, for the player and NPCs alike.
    void StartMove(const storm::location::MoveIntent &intent);
    // Sprint while wanted, if the game's energy check allows it when the sprint starts; answers whether it sprints.
    bool SetSprint(bool want);
    bool IsSprint() const;
    bool PlaysSprint() const;
    bool SwimSprinting() const;
    // A fight dodge: backstep or sidestep, energy-checked (Recoil, StrafeRight, StrafeLeft).
    void Dodge(storm::location::Dodge dodge);
    // Stay
    void StopMove();
    // Guide the character using the vector
    void Turn(float dx, float dz);
    // Guide the character using the angle
    void Turn(float _ay);
    // Faces that way at once, also while the game's time stands.
    void Face(float angle);
    // Find out direction
    float GetAY() const;
#ifdef STORM_TOUCH_UI
    bool UsesTouchCamera() const { return androidCameraRelative && !IsFight() && !isSwim && !isJump; }
    // The mobile camera mode (CameraFollow::MoveCamera): out of a fight the camera turns only
    // from the player's drag. A fight keeps the native camera, which already follows the drag.
    bool MobileCameraOrbit() const { return !IsFight(); }
#endif
    // Set running mode
    void SetRunMode(bool _isRun = true);
    // Are we moving
    bool IsMove() const;
    // Check running mode
    bool IsRun() const;
    // Are we sailing
    bool IsSwim() const;
    // Fight mode on (the weapon of the character's PriorityMode) or off; answers whether it is in a fight after
    bool SetFightMode(bool _isFight, bool isPlayAni = true);
    // A given mode (fight_mode.hpp), as the scripts' SetFightMode / ChangeFightMode and an NPC's AI ask it
    bool RequestFightMode(storm::location::FightMode mode, bool playAnimation);
    storm::location::FightMode GetFightMode() const { return fightMode; }
    // The blade / musket switch may be used now (IsValidChangeMode)
    bool CanChangeFightMode() const;
    // Aiming a firearm (aiming.hpp): held from StartAiming to StopAiming; Shoot fires from the raised gun at the aim
    // point (an NPC's) or along the camera (the player's)
    bool CanAim() const;
    bool StartAiming();
    void StopAiming();
    void SetAimPoint(const glm::vec3 &point);
    bool Shoot();
    storm::location::AimStep GetAimStep() const { return aim.step(); }
    bool IsAiming() const { return aim.isAiming(); }
    float AimTime() const { return aimTime; }
    // Check if can switch to combat mode
    bool IsFightEnable() const;
    // Check the battle mode
    bool IsFight() const;
    // At the moment, there is a choice of a target for a shot (by the player)
    bool IsFireFindTarget() const;
    // In dialogue
    bool IsDialog() const;
    // Get character height
    float GetHeight() const;
    // Get character position
    void GetPosition(glm::vec3 &pos) const;
    // Get character position
    void GetGrassPosition(glm::vec3 &pos, glm::vec3 &gpos) const;
    // Set the flag of walking on the grass
    void SetGrassSound();
    // Get maximum character radius
    float GetRadius() const;
    // to attack
    void Attack(Character *enemy, FightAction type);
    // Block
    void Block();
    // Parry
    void Parry();
    // Rebound
    void Recoil();
    // Jump left
    void StrafeLeft();
    // Jump right
    void StrafeRight();
    // Hit; `breakKind`: the variant of a broken block (fgt_blockbreak)
    void Hit(FightAction type, storm::location::BlockBreak breakKind = storm::location::BlockBreak::front);
    // The stun icon's visibility over the bar, 0 when none (hit_stun.hpp)
    float StunIcon() const;
    // In the fight stance between two fight actions: the newer bars and marks follow the player's target only then.
    bool BetweenFightActions() const
    {
        return fgtCurType == fgt_none && !priorityAction.name;
    }
    // Shot
    void Fire();
    // Check if the gun is loaded
    bool IsGunLoad() const;
    // Death
    void Dead();
    // Entering the location
    void EntryToLocation();
    // Exit the location
    void ExitFromLocation();
    // May have already died
    bool IsDead() const;
    // bounce
    void StartJump();

    // Is there a weapon
    bool IsSetBlade() const;

    // Set transparency of character
    void SetCameraAlpha(float alpha);
    // The scripts' fade of the whole character towards alpha (0 hidden, 1 shown) over seconds (0: at once)
    void FadeVisual(float alpha, float seconds);
    // Block selection of idle animation
    void LockIdle(bool isLock);
    // Highlight character
    void Select();

    // Block character movement
    void LockMove(bool isLock);
    // Lock character rotation behind the camera
    void LockRotate(bool isLock);
    // Relative speed of camera rotation
    float CameraTurnSpeed() const;
    // Viewing from the eyes
    void LookFromEyes(bool isLook);

  public:
    // Reset state
    virtual void Reset();
    // Move the character to the desired position
    virtual void Move(float dltTime);
    // Carry out additional calculations
    virtual void Calculate(float dltTime){};
    // Update character position
    virtual void Update(float dltTime);

    // Action animation end event
    virtual void ActionEvent(const char *actionName, Animation *animation, int32_t index, int32_t eventID,
                             AnimationEvent event);
    virtual void ActionEvent(Animation *animation, int32_t playerIndex, const char *eventName);

    // The character attacks, analyze to whom to apply damage

    int32_t PlaySound(const char *soundName, bool isLoop = false, bool isCached = false);
    void PlayStep();
    virtual bool IsPlayer()
    {
        return false;
    }
    // Under one of Caribbean Legend's interaction sessions (a seat's script holds the character).
    [[nodiscard]] bool IsInInteractionSession() const;
    // GoToDirect: a straight walk to `to`, ending within `radius`, for the interaction session `token` (characters
    // the engine drives; others refuse). GoToDirectState: the walk of `token` (DirectStep).
    enum class DirectStep : uint32_t
    {
        none = 0,
        running = 1,
        arrived = 2,
        failed = 3,       // the session ended or another command took the character
        otherSession = 4, // the walk is another session's
    };
    virtual bool GoToDirect(uint32_t token, const glm::vec3 &to, float radius)
    {
        return false;
    }
    virtual DirectStep DirectStepState(uint32_t token) const
    {
        return DirectStep::none;
    }
    [[nodiscard]] bool IsInteractionSession(uint32_t token) const
    {
        return interaction_.IsSession(token);
    }

  protected:
    // Find a character for dialogue
    Character *FindDialogCharacter();
#ifdef STORM_TOUCH_UI
    entid_t androidDialogTarget = invalid_entity; // kept with hysteresis (FindDialogCharacter)
#endif

    int32_t startColCharacter;
    int32_t numColCharacter;
    bool isSlide;
    glm::vec3 slideDir;

  private:
    bool zLoadModel(MESSAGE &message);
    // Of a model of this character: with the skin it keeps for what it wears.
    ModelTextures WornTextures(const std::string &model) const;
    // Puts a skin ("": none) on the character standing there, or the one it keeps, and keeps it.
    bool RefreshSkin(const std::optional<std::string> &skin);
    bool zTeleport(MESSAGE &message, bool isAy);
    bool zTeleportL(MESSAGE &message);
    bool zAddDetector(MESSAGE &message);
    bool zDelDetector(MESSAGE &message);
    bool zActionPlay(MESSAGE &message);
    bool zEntry(MESSAGE &message);
    bool zSetBlade(MESSAGE &message);
    bool zSetGun(MESSAGE &message);
    bool zTurnByLoc(MESSAGE &message);
    bool zTurnByChr(MESSAGE &message);
    bool zTurnByPoint(MESSAGE &message);
    bool zDistByCharacter(MESSAGE &message, bool is2D);
    uint64_t zExMessage(MESSAGE &message);
    // Caribbean Legend's commands that a dead character refuses; nullopt: not one of them
    std::optional<uint64_t> zExMessageCaribbeanLegend(const std::string &msg, MESSAGE &message);
    // The interaction session commands (character_interaction_commands.cpp); nullopt: not one of them
    std::optional<uint64_t> zExMessageInteraction(const std::string &msg, MESSAGE &message);
    // A running position blend places the character this frame (true), instead of its fall and the floor.
    bool StepInteraction(float dltTime);
    // The frame's move from `start` (on the patch at `startNode`) against the location's props.
    void CollideWithProps(const glm::vec3 &start, int32_t startNode, PtcData &ptc);
    // BlendNextAction's blend for the change to `actionName` (a named action only), once.
    std::optional<storm::location::NextActionBlend> TakeNextActionBlend(const char *actionName);
    // The action just started waits at its first frame until the running position blend ends.
    void HoldActionUntilBlendEnd(Animation &animation);
    void StopForBlend();
    [[nodiscard]] bool IsMovementStopped() const;
    storm::location::InteractionState interaction_;
    uint64_t ProcessPositionMessage(int32_t messageID, MESSAGE &message);
    const ActionCharacter *ChooseSpecialAttack(Character *enemy, const char *type);
    // A shot that hit `victim` pushes it away as far as the scripts say
    void PushByShot(Character *victim);
    // The strike to play for the attack's own `action`: the special one when the attack chose it
    const ActionCharacter &AttackAction(const ActionCharacter &action) const
    {
        return specialAttack ? *specialAttack : action;
    }
    bool zPlaySound(MESSAGE &message);
    bool TestJump(glm::vec3 pos);
    bool BuildJump(glm::vec3 pos, float fAng);
    bool TraceWithObstacle(const glm::vec3 &src, const glm::vec3 &dst);
    void UpdateActionsData();
    void ReadDirectionalActions(ATTRIBUTES *actions);
    void UpdateDirectionalData(Animation *a);
    storm::location::Gait DirectionalGait(storm::location::MoveDir dir) const;
    ActionMove *DirectionalClip(storm::location::Gait &gait);
    bool StepStride();
    void PlayDirectionalClip();
    bool WalksStairs() const; // plays a stairs clip
    // The direction of a block held while walking (none: standing), and the clip of such a block.
    storm::location::MoveDir BlockDir() const;
    bool PlayBlockWalk(storm::location::MoveDir dir, bool axe, bool keepPhase);
    // The direction the character travels in: its stride's, or its walking block's.
    storm::location::MoveDir TravelDir() const;
    float DirectionalPace() const;
    void UpdateActionMoveData(ActionMove &am, Animation *a);
    void UpdateActionCharacterData(ActionCharacter &ac, Animation *a);
    void UpdateActionIdleData(ActionIdle &ai, Animation *a);
    void UpdateActionDeadData(ActionDead &ai, Animation *a);
    bool SetAction(const char *actionName, float tstart = 0.0f, float movespeed = 0.0f, float trnspeed = 0.0f,
                   bool forceStart = false);
    void UpdateAnimation();
    const char *FindIdleAnimation(float &tstart);
    const char *FindFightIdleAnimation(float &tstart);
    bool SetPriorityAction(const char *action);
    // Check another character for hit by us
    void CheckAttackHit(bool isGunBlade, bool blockBypass);
    // Refresh weapon state
    void UpdateWeapons();
    // Get direction towards the enemy to bounce on hit
    glm::vec3 GetEnemyDirForImpulse();

    bool PriorityActionIsJump() const;

  protected:
    // Find a character who was hit by a pistol kDist = 1..0
    Character *FindGunTarget(float &kDist, bool bOnlyEnemyTest = false, bool bAbortIfFriend = false);
    // Find characters "eeffffll"
    void FindNearCharacters(MESSAGE &message);
    // Check visibility
    bool CharactersVisibleTest(MESSAGE &message);

  public:
    // Checking the visibility of two characters
    bool VisibleTest(Character *chr);
    // Get postfix
    static const char *GetValueByPrefix(const char *str, const char *pref);

  protected:
    VSoundService *soundService;
    // Character sizes
    float radius, radiusNrm, radiusFgt;
    // Current and previous positions
    glm::vec3 curPos, oldPos, colMove, grsPos, impulse;
    float strafeMove;
    float seaY;

    int32_t currentNode; // Current node

    float speed;    // Current travel speed
    float turnspd;  // Turn speed
    Blender bspeed; // Linear Speed Blender
    Blender bturn;  // Turn Speed Blender
    float ay;       // Character direction
    float nay;      // Desired direction
    float turnDir;  // Direction of rotation + 1..0 ..- 1
    float vy;       // Falling speed
    float height;   // Character height

    float turnSpeed; // Turn speed in radians

    // Character parameters
    float chclass;        // Character class 0..1, defining behavior
    float fatigue;        // Fatigue 0..1
    float kSpd;           // Desired speed factor
    float kSpdCur;        // Current speed factor
    float kSpdDlt;        // Variation in speed for different characters
    bool isMove;          // Are we standing or moving
    bool isBack;          // Go back
    bool isRun;           // Is running mode set
    bool isRunDisable;    // Is running mode prohibited
    bool lockFightMode;   // Block combat mode
    bool isSwim;          // are swimming
    bool isJump;          // jump
    bool isJumpSnd;       // Gotta play the jump sound
    bool isEnableJump;    // Is jumping off allowed
    bool isUp;            // Displacement gradient direction
    bool isCollision;     // Collided with another character
    bool isTurnLock;      // Tutn lock
    bool lockMove;        // Forbid Move
    bool lockRotate;      // Prevent rotation
    bool isDialog;        // Character in dialogue
    bool isFightWOWps;    // Allow to switch to unarmed combat mode
    bool isActiveState;   // If true then character is active
    bool recoilLook;      // To trigger the teaser after rebound
    float swimChange;     // Mode change response time
    float isTurn;         // Turning around
    bool isNFHit;         // Out of combat mode
    float movecs;         // Cosine of the angle of inclination of the plane
    glm::vec3 floorNormal = glm::vec3(0.0f, 1.0f, 0.0f);
    const char *deadName; // Death action name
    int32_t jumpSound;    // The sound of clothing when jumping
    int32_t recoilSound;  // The sound of recoil

    float noBlendTime;

    // Set by the commands of Caribbean Legend's scripts; their defaults keep the behaviour of the other games
    bool overload = false;          // SetOverload: no running
    bool unpushable = false;        // MakeUnpushable: others do not push it
    bool ignoreCollision = false;   // IgnoreCollision: characters pass through it
    std::string heldSeat;           // the "sit" locator it holds (LandFacts::holdsSeats); empty: none
    bool ignoreCollisionBeforeSeat = false; // IgnoreCollision as it was before the seat was taken
    float mass = 1.0f;              // SetMass: its share of a push is the other's mass over both
    bool forcedStopMove = false;    // ForcedStopMove: stops at the next update
    bool forceBlend = false;        // forceBlend: the next change of actions blends
    float playbackDlt = 0.0f;       // SetPlaybackDlt: added to the speed of the action playing
    bool musketerByCommand = false; // SetMusketer
    bool isMusketSet = false;       // MSG_CHARACTER_SETMUS gave it a musket

    // Clip speeds from chr.anim_speed (character_anim_speed.cpp)
    float animSpeed = 1.0f;   // of the clip playing: every SetAction resets it, Update applies it with the pace
    float aimWalkPace = 1.0f; // anim_speed.aiming_walk: the aim walk's travel, read as the gun comes up
    float AnimSpeed(const char *key) const;
    float UserIdleAnimSpeed() const;
    bool SetIdleAction(const char *name, float tblend);
    float PriorityAnimSpeed() const;
    float MoveAnimSpeed() const;
    float FightAnimSpeed(FightAction action) const;

    // Fight mode (character_fight_mode.cpp)
    storm::location::FightMode fightMode = storm::location::FightMode::peace;
    storm::location::ModeClip modeClip = storm::location::ModeClip::none; // the priority action changing the mode
    storm::location::MoveDir modeClipDir = storm::location::MoveDir::none; // its travel on the move
    bool modeClipRun = false;
    bool toBlade = false;       // musket to blade under way: the blade is drawn when the musket is away
    bool toMusket = false;      // blade to musket under way
    bool musketActions = false; // the default actions carry the musket tag
    bool ChangeFightMode(storm::location::FightMode mode, bool given, bool playAni);
    void DrawOrSheatheBlade(bool draw, bool playAni);
    void DrawOrSheatheMusket(bool draw, bool playAni);
    bool PlayModeClip(storm::location::ModeClip clip);
    void FollowModeClip();
    bool LegsFollowInput() const;
    void ModeClipEvent(bool ended, Animation *animation);
    void FinishModeClip();
    bool ModeAnimationEvent(const char *eventName);
    void BladeTo(bool hand);
    void MusketTo(bool hand);
    void RebuildActions(bool musket, bool replay);
    int32_t PriorityMode() const;

    // Aiming and shooting (character_aiming.cpp, character_shooting.cpp)
    storm::location::AimMachine aim;
    storm::location::AimClip aimClip = storm::location::AimClip::none; // the priority action of the aim
    storm::location::MoveDir aimWalkDir = storm::location::MoveDir::none;
    bool aimHeld = false;        // the aim control, or an NPC's StartAiming
    bool aimShotPending = false; // the shot control, or an NPC's Shoot
    float aimTime = 0.0f;        // s the gun has been up
    std::optional<glm::vec3> aimPoint;
    std::string quickShotName; // the clip of the shot from the hip, when not the "shot" action
    struct PendingShot
    {
        bool aimed;
        float timer, aimTime;
    };
    std::optional<PendingShot> pendingShot; // waiting for the powder to catch
    bool ScriptsAllowFire() const;
    std::string AimActionName(storm::location::AimClip clip, storm::location::MoveDir dir) const;
    std::string AimHitName(bool second) const;
    bool CanStartAiming();
    void PlayAimClip(storm::location::AimClip clip);
    storm::location::MoveDir AimWalkDir() const;
    void UpdateAimWalk();
    void UpdateAiming(float dltTime);
    void AimClipEnded(Animation *animation);
    void DropAim();
    void ResetAim();
    bool IsShotAction(const char *name) const;
    // A clip's event that moves the pistol to the hand or back to the belt.
    bool MoveGun(const char *eventName);
    std::string FirearmItem() const;
    void StartShot(bool aimed, float aimTimeOfShot);
    void UpdatePendingShot(float dltTime);
    void AimedShot();
    void AimRay(glm::vec3 &src, glm::vec3 &dir);
    Character *TraceCharacter(const glm::vec3 &src, const glm::vec3 &dst, glm::vec3 &hit);
    static bool IsHeadShot(Character &target, const glm::vec3 &hit);
    bool IsFriendOf(const Character &other) const;
    void FireShot(bool aimed, float aimTimeOfShot);
    void QuickShot(const std::optional<glm::mat4> &muzzle);
    void FireShards(const glm::vec3 &src, const glm::vec3 &dir, float aimTimeOfShot,
                    const std::optional<glm::mat4> &muzzle);
    // The game's shot effects (shot_effects.hpp): the gun pan's puff when the shot starts, the muzzle flash (the
    // muzzle's frame, nothing without one) and a tracer from the muzzle toward a point.
    const storm::location::ShotProfile *ShotEffectsProfile();
    void PlayGunPan();
    std::optional<glm::mat4> ShotFlash();
    void ShotTracer(const std::optional<glm::mat4> &muzzle, const glm::vec3 &to);
    bool attackHitDone = false;     // the strike of the current attack has landed
    // Caribbean Legend's special strikes (fight_rules.hpp SpecialAttack), from the actions of the same names
    ActionCharacter attackBlockBypass[4], attackPowerBreak[4], attackPowerRound[4];
    int32_t numAttackBlockBypass = 0, numAttackPowerBreak = 0, numAttackPowerRound = 0;
    const ActionCharacter *specialAttack = nullptr; // the strike the attack being set plays instead of its own

    bool isLookFromEyes;

#ifdef STORM_TOUCH_UI
    // Player supplies only voluntary locomotion; NPCs and special animations
    // retain the original displacement. Reset by Player on every Move call.
    bool androidCameraRelative = false; // Touch explore camera yaw is independent of movement heading.
    bool androidMotion = false;
    // Retain a zero voluntary-motion override while native gait blending winds
    // down. Physical movement and scripted ownership explicitly release it.
    bool androidMotionStop = false;
    bool androidMotionApplied = false; // Observation only, for bounded DEBUG telemetry.
    glm::vec3 androidMotionDirection = glm::vec3(0.0f, 0.0f, 0.0f);
    float androidMotionSpeed = 0.0f;
    float androidMotionWalkSpeed = 0.0f;
#endif
    ActionMove *curMove; // Current move action
    storm::location::StrideClip curStrideClip; // what curMove is when the stride chose it

    ActionMove walk;           // Walking forward
    ActionMove backwalk;       // Walking back
    ActionMove run;            // Running forward
    ActionMove backrun;        // Running back
    ActionMove stsUp;          // Go up the stairs
    ActionMove stsDown;        // Go down the stairs
    ActionMove stsUpBack;      // Go up the stairs back
    ActionMove stsDownBack;    // Go down the stairs back
    ActionMove stsUpRun;       // Run up the stairs
    ActionMove stsDownRun;     // Run down the stairs
    ActionMove stsUpRunBack;   // Run up the stairs back
    ActionMove stsDownRunBack; // Run down the stairs back
    ActionMove swim;           // Swim
    ActionMove swimSprint;     // Swim at a sprint (the scripts' swim_sprint)
    ActionMove fall;           // Jumping off
    ActionMove fall_land;      // Jumping off, getting up on the ground
    ActionMove fall_water;     // Jumping, surfacing in water
    ActionMove jump;           // Jumping

    ActionIdle nfhit; // Reaction outside combat mode

    // Idle actions
    int32_t curIdleIndex;
    ActionIdle actionIdle[32];
    int32_t numActionIdles;
    ActionIdle actionFightIdle[32];
    int32_t numFightActionIdles;

    // Death
    ActionDead actionDead[8];
    int32_t numActionDead;
    ActionDead actionFightDead[8];
    int32_t numActionFightDead;

    ActionCharacter actionTurnL; // Left turn action
    ActionCharacter actionTurnR; // Right turn action
    ActionCharacter userIdle;    // Action set from outside

    // The fight
    // Normal movements
    ActionMove fightwalk;     // Walking forward in combat mode
    ActionMove fightbackwalk; // Walking back in combat mode
    ActionMove fightrun;      // Running forward in combat mode
    ActionMove fightbackrun;  // Running back in combat mode

    // Directional locomotion (locomotion.hpp), for a character whose scripts give it the directional actions
    // (actions.forward_walk): those actions by [fight][gait][direction], and the legs' state. Null otherwise: the
    // character walks by heading (walk, backwalk, run ...).
    struct DirectionalActions
    {
        ActionMove move[2][storm::location::kGaits][storm::location::kMoveDirs];
        ActionMove start[2][storm::location::kGaits][storm::location::kMoveDirs];
        ActionMove stop[storm::location::kGaits][storm::location::kMoveDirs][storm::location::kStopSteps];
        ActionMove stairs[2][storm::location::kStairsDirs][2]; // [fight][direction][up, down]
        ActionMove block[2][storm::location::kMoveDirs];        // [blade, axe][direction]: the block held walking
    };
    std::unique_ptr<DirectionalActions> directional;
    storm::location::MoveDir wantDir = storm::location::MoveDir::none;
    storm::location::StickStep stickStep; // the held stick's own angle within the direction the legs walk
    storm::location::Stride stride;
    bool sprinting = false; // granted by SetSprint
    // Attacks
    ActionCharacter attackFast[4];   // Rapid attacks
    int32_t numAttackFast;           // Number of quick attacks
    ActionCharacter attackForce[4];  // Power attacks
    int32_t numAttackForce;          // Number of power attacks
    ActionCharacter attackRound[4];  // Circular attack
    int32_t numAttackRound;          // Number of circular attacks
    ActionCharacter attackBreak[4];  // Providing attacks
    int32_t numAttackBreak;          // Number of piercing attacks
    ActionCharacter attackFeint[4];  // Feint
    ActionCharacter attackFeintC[4]; // Attacking continuation of the feint
    int32_t numAttackFeint;          // Number of feints
    ActionCharacter parry[4];        // Parry
    int32_t numParry;                // Number of parries
    // Remote attacks
    ActionCharacter shot; // Pistol shot
    // Reactions
    ActionCharacter hit[4];   // Character hit
    int32_t numHits;          // Number of hit options
    ActionCharacter hitFeint; // Reaction to feint
    ActionCharacter hitParry; // Parry reaction
    ActionCharacter hitRound; // Knockback reaction with a circular hit
    ActionCharacter hitFire;  // Shot reaction
    // Protection
    ActionCharacter block;             // Block
    ActionCharacter blockaxe;          // Block with an ax
    ActionCharacter blockhit;          // Hitting a character in a block
    ActionCharacter blockaxehit;       // Hitting a character in a block with an ax
    ActionCharacter blockbreak;        // Punching the block
    // The broken block as variants (actions.blockbreak, blockbreak_back, _bypass, _fire as groups of clips): when the
    // scripts give them, the clip follows the kind of the strike that broke the block
    ActionCharacter blockBreaks[storm::location::kBlockBreaks][4];
    int32_t numBlockBreaks[storm::location::kBlockBreaks] = {};
    // The grouped broken-block clips mark Caribbean Legend's fight model: hit reactions lock and stun, the player
    // aims where the camera looks.
    bool FightsByNewerModel() const
    {
        return numBlockBreaks[static_cast<size_t>(storm::location::BlockBreak::front)] > 0;
    }
    storm::location::HitStun hitStun;
    storm::location::ClipBag blockBreakBags[storm::location::kBlockBreaks];
    ActionCharacter recoil;            // Bounce back
    ActionCharacter strafe_l;          // Bounce to the left
    ActionCharacter strafe_r;          // Bounce to the right
    std::optional<int32_t> stunChance; // Is the stun allowed after the enemy's blow
    // Logical state
    FightAction fgtCurType;   // Current action type
    int32_t fgtCurIndex;      // Current Activity Index
    FightAction fgtSetType;   // Set action type
    int32_t fgtSetIndex;      // Set action index
    bool isParryState;        // Parry condition
    bool isFeintState;        // Parry condition
    bool isRecoilState;       // ability for dodging
    bool isFireState;         // fire state to improve npc logic
    bool isFired;             // Is a shot fired
    bool isLockIdleForCamera; //
    static constexpr float kRecoilDelay = 0.8f; // seconds between two backsteps
    float recoilWait;                           // Delay after jump
    float strafeWait;         // Delay after strafe
    float camRotWait;         // Current turn delay ratio
    float camRotMax;          // Maximum turning time
    float strafeAngle;        // Strafe angle
    float strafeVel;          // Strafe in place
    entid_t enemyAttack{};      // Who do we focus on during the attack

    // Table of the possibility of changing one action by another
    static uint8_t fightTbl[fgt_max][fgt_max];
    static const char *fightNamesTbl[fgt_max];

    // Action to be played
    ActionCharacter priorityAction;
    float priorityActionMoveSpd;
    float priorityActionRotSpd;
    bool isResetAutoAction;
    bool isSetPriorityAction;

    // Detectors
    Detector *detector[64];
    int32_t numDetectors;

    // The entities a character owns start empty: it erases them before making new ones, and an unset id would
    // erase whatever entity holds that id (a location's model, then null in its model array).
    // Character model
    entid_t mdl{};
    // Shadow
    // Saber
    entid_t blade{};
    bool isBladeSet;
    bool isGunSet;
    // The sea
    entid_t sea{};

    entid_t effects{};
    // Anchored sign model
    entid_t sign{};
    std::string signName;
    bool signShown = false; // the sign is in the realize layer
    std::string signTechniqueName;

    // Circles on the water
    entid_t waterrings{};
    float stepsRate;

    // If set, do not remove from supervisor
    bool isDeleted;

    // Character gender
    bool isMale;
    // Footstep sound
    bool soundStep;
    // The sound of rustling in the grass
    bool soundGrass;

    // Dynamic appearance and removal
    RTuner tuner;
    float liveValue; // >0 appears, <0 disappears, 0 does not change
    float visualFadeTarget = 1.0f; // FadeVisual: tuner.scriptAlpha moves to it by visualFadeRate per second
    float visualFadeRate = 0.0f;

    // Animation events
    EventListener eventListener;

    float ayStack[16];
    int32_t ayStackPointer;

    glm::vec3 jumpTrack[50];
    glm::vec3 osculationPoint;
    float jumpFallTime;
    float curJumpFallTime;
    int32_t jumpPoints;

    char *characterID; // Character ID

    int32_t m_nHandLightID;
    std::optional<glm::vec2> m_handLightPlace; // the light's height over the feet and its way ahead (none: in the hand)
    const char *m_pcHandLightLocator;
    glm::vec3 GetHandLightPos();

    bool CheckObstacle(float fx, float fz, float fzlen);
    int32_t GetRandomIndexByObstacle(ObstacleZone *pZone, int32_t num);

    Location *GetLocation();

    int32_t eventId = {};

    HeadLookState curHeadLookState;
    entid_t headLookChrTarget{};
    glm::vec3 headLookPointTarget;
    float curHeadAX;
    float curHeadAY;

    [[nodiscard]] bool CheckShotOnlyEnemyTest() const;

  public:
    bool isPlayerEnemy;
    float enemyBarsAlpha;

    // Information for groups
    struct GrpTarget
    {
        entid_t chr;   // Goal ID
        float time;    // Time to lose sight of the target
        float timemax; // Maximum target holding time
    };

    GrpTarget grpTargets[32]; // Goal list
    int32_t numTargets;       // Number of targets
    int32_t groupID;          // Group index for faster search
    char group[128];          // Current group name

  private:
    // The location the character is in
    entid_t loc_id;

    std::chrono::steady_clock::time_point blockStart{};
    // The newer fight model's raise of a block: a block taken up from another action counts against
    // strikes, and lets the character strike, only once its clip's blend time has passed; the time since it was taken
    // up goes to the scripts with every strike it meets.
    bool blockRaising = false;
    float blockRaised = 0.0f;     // s since the raise began
    float blockRaiseTime = 0.3f;  // s: the blend time of the block clip it raised with
    bool BlockStillRising() const
    {
        return blockRaising && blockRaised < blockRaiseTime;
    }
};

inline void Character::AlreadyDeleted()
{
    isDeleted = true;
}

// Find out direction
inline float Character::GetAY() const
{
    return ay;
}

// Get running mode
inline bool Character::IsRun() const
{
    return isRun && !isRunDisable && !overload;
}

// Are we sailing
inline bool Character::IsSwim() const
{
    return isSwim;
}

// Get the battle mode
inline bool Character::IsFight() const
{
    return fightMode != storm::location::FightMode::peace;
}

// In dialogue
inline bool Character::IsDialog() const
{
    return isDialog;
}

// Get character height
inline float Character::GetHeight() const
{
    return height;
}

// Get character position
inline void Character::GetPosition(glm::vec3 &pos) const
{
    pos = curPos;
    if (isSwim)
        pos.y = seaY;
}

// Get character position
inline void Character::GetGrassPosition(glm::vec3 &pos, glm::vec3 &gpos) const
{
    pos = curPos;
    gpos = grsPos;
}

// Set the flag of walking on the grass
inline void Character::SetGrassSound()
{
    soundGrass = true;
}

// Get maximum character radius
inline float Character::GetRadius() const
{
    return radius;
}

// Set transparency of character
inline void Character::SetCameraAlpha(float alpha)
{
    if (alpha < 0.0f)
        alpha = 0.0f;
    if (alpha > 1.0f)
        alpha = 1.0f;
    tuner.camAlpha = alpha;
}

// Are we moving
inline bool Character::IsMove() const
{
    return isMove;
}

// Block selection of idle animation
inline void Character::LockIdle(bool isLock)
{
    isLockIdleForCamera = isLock;
}

// Highlight character
inline void Character::Select()
{
    tuner.selected = 1.0f;
}

// Block character movement
inline void Character::LockMove(bool isLock)
{
    lockMove = isLock;
}

// Lock character rotation behind the camera
inline void Character::LockRotate(bool isLock)
{
    lockRotate = isLock;
}

// Relative speed of camera rotation
inline float Character::CameraTurnSpeed() const
{
    if (camRotWait <= 0.0f || camRotMax <= 0.0f)
        return 1.0f;
    auto k = camRotWait / camRotMax;
    if (k > 1.0f)
        k = 1.0f;
    return powf(1.0f - k, 1.8f);
}

// Viewing from the eyes
inline void Character::LookFromEyes(bool isLook)
{
    isLookFromEyes = isLook;
}

// May have already died
inline bool Character::IsDead() const
{
    return (liveValue < 0 || deadName);
}

// Is there a weapon
inline bool Character::IsSetBlade() const
{
    return isBladeSet | isFightWOWps;
}

inline bool Character::PriorityActionIsJump() const
{
    return (priorityAction.name &&
            (storm::iEquals(priorityAction.name, jump.name) || storm::iEquals(priorityAction.name, fall.name)));
}

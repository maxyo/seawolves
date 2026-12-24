#pragma once

#include <string>

#include "collide.h"
#include "renderer.h"
#include "model.h"
#include "ship_base.h"
#include "sea_base.h"
#include "sailors_way_points.h"
#include "shared/sea_ai/sea_people.h"
#include "shared/sea_ai/ship_guns.hpp"

class Animation;

// The most men on one deck
constexpr size_t kMaxCrew = 50;

enum ManMode
{
    MAN_JUMP,
    MAN_SWIM,
    MAN_OFF,
    MAN_WALK,
    MAN_RUN,
    MAN_STAY,
    MAN_CANNONRELOAD,
    MAN_TURNLEFT,
    MAN_TURNRIGHT,
    MAN_CLIMB_UP,
    MAN_CLIMB_DOWN,
    MAN_ACTION, // one clip at a rope or on the deck
    MAN_AT_GUN  // a gunner at his place
};

enum ManMoveTo
{
    MOVE_TO_POINT,
    MOVE_TO_CANNON,
    MOVE_TO_TOP,
    MOVE_TO_ACTION
};

enum class CrewRole
{
    Deckhand,
    Lookout, // stands in the crow's nest
    Gunner,  // keeps to one gun
    Leaving  // on his way to the hatch he came up from
};

// The clips the crew's animation has for work on deck ("RopeAnimations" and so on in its data); none: the crew only
// walks, climbs and reloads.
struct CrewClips
{
    std::vector<std::string> rope, nest, cannon, deck;
    bool gunCrew = false; // the clips of a gunner in battle ("GunCrew")

    explicit CrewClips(Animation &animation);
    CrewClips() = default;
};

struct ShipState
{
    uint32_t mode;
    bool dead;
    SEA_BASE *sea;
    CrewClips clips;
    ShipGuns guns; // of the player's ship, this frame

    ShipState()
        : sea(nullptr)
    {
        mode = SHIP_SAIL;
        dead = false;
    }
};

class ShipMan
{
  public:
    ShipMan(const ShipMan &other) = delete;
    ShipMan &operator=(const ShipMan &other) = delete;

    // Creates the sailor's model with its geometry and the "Lo_Man" animation; throws if either
    // cannot be loaded, so no ShipMan exists without an animated model.
    explicit ShipMan(const std::string &modelName);
    ~ShipMan();

    ShipMan(ShipMan &&other) noexcept;
    ShipMan & operator=(ShipMan &&other) noexcept;

    // Building a matrix taking into account the current state
    void SetPos(MODEL *ship, SHIP_BASE *ship_base, uint32_t &dltTime, ShipState &shipState);
    void FindNextPoint(SailorsPoints &sailorsPoints, ShipState &shipState);
    int FindRandomPoint(SailorsPoints &sailorsPoints, ShipState &shipState);
    int FindRandomPointWithoutType(const SailorsPoints &sailorsPoints) const;
    void ApplyTargetPoint(glm::vec3 pt, bool randomWalk);

    void UpdatePos(uint32_t &dltTime, SailorsPoints &sailorsPoints, ShipState &shipState);
    // Update animation and speed 
    void SetAnimation(uint32_t dltTime, ShipState &shipState, const SailorsPoints &sailorsPoints);

    bool MoveToPosition(uint32_t &dltTime, SailorsPoints &sailorsPoints, ShipState &shipState);
    bool RotateToAngle(uint32_t &dltTime, SailorsPoints &sailorsPoints);
    bool Stay(uint32_t &dltTime, SailorsPoints &sailorsPoints) const;
    bool Turn(uint32_t &dltTime, SailorsPoints &sailorsPoints);
    bool Swim(uint32_t &dltTime, SailorsPoints &sailorsPoints, ShipState &shipState);
    bool Jump(uint32_t &dltTime, SailorsPoints &sailorsPoints, ShipState &shipState);

    void NewAction(SailorsPoints &sailorsPoints, ShipState &shipState, uint32_t &dltTime);
    int GetNearestEmptyCannon(SailorsPoints &sailorsPoints) const;

    // sailors_duty.cpp
    void PutAt(SailorsPoints &sailorsPoints, int point);
    void BeLookout(SailorsPoints &sailorsPoints, int nest);
    // Free to be made a gunner: a deckhand on his feet and off the masts.
    [[nodiscard]] bool CanTakeGun(const SailorsPoints &sailorsPoints) const;
    // Sends the man to `point`; false and nothing changed if there is no way.
    bool SendTo(SailorsPoints &sailorsPoints, const ShipState &shipState, int point, CrewRole newRole);
    void WorkAtGun(SailorsPoints &sailorsPoints, const ShipState &shipState);
    // On his feet at his gun with no battle on: he can be spared.
    [[nodiscard]] bool CanLeaveGun() const;
    void LeaveGun(SailorsPoints &sailorsPoints, const ShipState &shipState);
    
    // The sailor's model, or nullptr once the engine has erased it. A model returned here always
    // has its animation: the constructor loads it and nothing else sends MSG_MODEL_LOAD_ANI to it.
    MODEL *Model() const;

    glm::vec3 pos{}, ang{}; // current position
    glm::vec3 ptTo{}, angTo{}, dir{};

    glm::vec3 spos{}; // Bypassing each other

    float dieTime{};
    bool inWater{};
    float jumpSpeedX{}, jumpSpeedY{};

    Path path; // Current path

    ManMode mode, lastMode; // Mode
    int newWayPoint{}, lastWayPoint{}, targetWayPoint{}, lastTargetPoint{};

    ManMoveTo moveTo{}; // Current point type

    float manSpeed;
    float rotSpeed;

    CrewRole role = CrewRole::Deckhand;
    bool fromHatch = false;
    bool gone = false; // he went below: to be removed

  private:
    enum class GunStage
    {
        Standing,
        SittingDown,
        Seated,
        Rising
    };
    enum class GunTask
    {
        None,
        Idle,
        Cover,
        Load
    };

    void ServeGun(const ShipGun &gun, int gunIndex);

    GunStage gunStage = GunStage::Standing;
    GunTask gunTask = GunTask::None;
    int gunClips = 0; // clips begun at the gun: the next one is another

    entid_t modelID{};
};

class ShipWalk
{
  public:
    void ReloadCannons(int bort);

    void CreateNewMan(SailorsPoints &sailorsPoints);

    // seaActive: the player is at sea; seen from the shore a ship shows a few men only
    bool Init(entid_t _shipID, int editorMode, const char *shipType, std::vector<std::string> &&shipManModels,
              bool seaActive);
    // Sends the lookout to the crow's nest and gunners to the guns.
    void PostCrew();
    // Asks sea_ai for the guns of the player's ship and mans them.
    void UpdateGuns(uint32_t dltTime);
    // Sends the nearest deckhand to a gun without a gunner; false if no gun wants one or no deckhand is free.
    bool ManGun();
    void ComeUpFromHatch();
    [[nodiscard]] bool WantsGunner(int point) const;
    // Whether `man` stands where the camera is.
    [[nodiscard]] bool IsAtCamera(const ShipMan &man, const glm::vec3 &camera) const;
    void CheckPosition(const uint32_t &dltTime);
    void SetMastBroken(int iMastIndex);
    void OnHullHit(const glm::vec3 &v);

    SHIP_BASE *ship;
    MODEL *shipModel;

    bool bHide;

    entid_t shipID;

    SailorsPoints sailorsPoints; // Points
    ShipState shipState;         // Ship state

    bool seaActive_ = false;
    float gunManningTime_ = 0.0f; // seconds since an empty gun was last looked for

    std::vector<ShipMan> shipMan;
    std::vector<std::string> shipManModels_ = { "Lowcharacters\\Lo_Man_1", "Lowcharacters\\Lo_Man_2",
                                          "Lowcharacters\\Lo_Man_3", "Lowcharacters\\Lo_Man_Kamzol_1",
                                          "Lowcharacters\\Lo_Man_Kamzol_2", "Lowcharacters\\Lo_Man_Kamzol_3" };
};

class Sailors : public Entity
{
  public:
    Sailors();

    bool Init() override;
    virtual void Realize(uint32_t dltTime);

    uint64_t ProcessMessage(MESSAGE &message) override;
    uint32_t AttributeChanged(ATTRIBUTES *attr) override;

    void ProcessStage(Stage stage, uint32_t delta) override
    {
        switch (stage)
        {
        case Stage::realize:
            Realize(delta);
            break;
        }
    }

    VRenderer *rs;
    std::vector<ShipWalk> shipWalk;
    bool editorMode;
    bool disabled;
    bool telescope_ = false; // the player looks along his gun or through the spyglass from the deck
};

#pragma once

#include "ai_target_lock.h"
#include "shared/sea_ai/script_defines.h"

#include <memory>

class AICannonAim;

class AIShip;

class AIShipCameraController
{
  private:
    ATTRIBUTES *pTargetAPointer;
    uint32_t dwTarget;
    float fDelta;
    int32_t iCrosshairTex;
    bool bCameraOutside = false;

    uint32_t Colors[RELATION_ALLIANCE + 1];
    std::unique_ptr<AICannonAim> aim_; // the broadside aim, once the scripts start the aiming camera
    bool fleetHintsHeld_ = false;      // FleetCommandHints as the scripts were last told (CannonAim_SetFleetHints)
    bool targetSwitch_ = false;        // CannonTargetSwitch pressed this frame
    AITargetLock lock_;                // the target picked in the outside camera
    void ReadAimControls();

    uint32_t dwSubTexturesX, dwSubTexturesY;

    AIShip *pOurAIShip = nullptr;
    ATTRIBUTES *pACrosshair;

    bool isCameraOutside() const
    {
        return bCameraOutside;
    };

  public:
    void Realize(float fDeltaTime);
    // The arc before the locked ship, drawn by SeaWaterMarks once the sea is drawn.
    void RealizeOverWater();
    void Execute(float fDeltaTime);

    bool Fire();
    // The outside camera's volley at the locked target; false when none is locked or no board bears on it.
    bool FireAtLock();
    bool HasLock() const
    {
        return lock_.Character() != nullptr;
    }
    // The character the player's cannons are on: the aimed one in the aiming camera, the locked one outside it.
    ATTRIBUTES *CannonTarget() const;
    bool Init();

    // AI_MESSAGE_FIRE_CAMERA_RESET: the broadside aim takes the board the scripts name (GetCurBort); _EXIT: it is left.
    void EnterAimingCamera();
    void LeaveAimingCamera();
    // Once the whole sea is read: a save made in the aiming camera goes on in it.
    void ResumeAimingCamera();

    AIShipCameraController(AIShip *);
    ~AIShipCameraController();

    // A new ship (the player's ships swapped) ends the broadside aim of the old one.
    void SetAIShip(AIShip *pShip);

    AIShip *GetAIShip() const
    {
        return pOurAIShip;
    }

    void Save(CSaveLoad *pSL) const;
    void Load(CSaveLoad *pSL);
};

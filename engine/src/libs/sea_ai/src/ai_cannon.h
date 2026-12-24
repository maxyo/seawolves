#pragma once

#include "ai_helper.h"
#include "shared/sea_ai/ship_guns.hpp"
#include "vai_objbase.h"

#include <string>

// Master class AICannon
// Contain functions and parameters for cannon
class AICannon
{
  private:
    AIAttributesHolder *pAHolder;
    entid_t eidParent;       // parent for cannon (ship, or fort entity)
    std::string sBoard;      // the ship's board, or the fort's cannon type key, the scripts know the cannon by
    int32_t iIndex;          // the cannon's index on its board
    bool bAutomatic;         // the shot in progress is aimed by the engine
    glm::vec3 vPos, vDir;      // Cannon position and direction(relative to parent)
    float fTime2Action;      // timeout before action(calculated in script)
    float fTotalTime2Action; // total timeout before action(calculated in script)(unchangeable)

    float fSpeedV0; // saved current ball speed
    glm::vec3 vEnemyPos;

    bool bEmpty;      // is empty cannon(no balls available)
    float fDamaged;   // is cannon damaged(if fDamaged >= 100.0f)
    bool bFired;      // is cannon begin fire process
    bool bReady2Fire; // is cannon ready to fire
    bool bRecharged;  // is cannon in recharge process
    bool bLoad;       // is cannon must be loaded in next frame
    bool bCanRecharge;

    float fMaxFireDistance;

    void RealFire(); // immediatelly fire!

  public:
    enum CANNONTYPE
    {
        CANNONTYPE_NORMAL = 0,
        CANNONTYPE_MORTAR,
        CANNONTYPE_FORCEDWORD = 0x7FFFFFFF
    };

    void SetType(CANNONTYPE Type)
    {
        CannonType = Type;
    };

    AICannon();
    virtual ~AICannon();

    void Init(AIAttributesHolder *_pAHolder, entid_t eid, GEOS::LABEL &lbl, std::string board, int32_t index);

    void Execute(float fDeltaTime);

    static float CalcMaxFireDistance(float fFireHeight, float fSpeedV0, float fAngle);

    entid_t GetParentEID() const
    {
        return eidParent;
    };
    VAI_OBJBASE *GetAIObjPointer() const;

    float CalcHeightFireAngle(float _fSpeedV0, const glm::vec3 &vOur, const glm::vec3 &vEnemy) const;
    // bAutomatic: the engine aimed the shot (the scripts scatter it), else the player did.
    bool Fire(float fSpeedV0, const glm::vec3 &vFirePos, bool bAutomatic);
    // The broadside aim: whether the cannon, charged and turned within 0.3 of its axis, can fire at `vFirePos`; and
    // the target of a player's shot still in its delay, which follows the cannon's crosshair ball until it fires.
    [[nodiscard]] bool CanAimAt(const glm::vec3 &vFirePos) const;
    void FollowAimedShot(const glm::vec3 &vFirePos)
    {
        if (bFired && !bAutomatic)
            vEnemyPos = vFirePos;
    }
    // The gun as the crew on deck sees it; its side is the board's to say.
    [[nodiscard]] ShipGun CrewView() const;
    // Position relative to the parent.
    [[nodiscard]] const glm::vec3 &GetLocalPos() const
    {
        return vPos;
    }
    void Load();
    void Unload();
    void Recharge();
    void QuickRecharge(bool bHaveEnoughBalls);
    // AI_MESSAGE_SET_CANNON_RECHARGE: a reloading cannon has `progress` (0..1) of its reload done.
    void SetRechargeProgress(float progress);

    float GetRechargePercent();

    void AddDamage(float _fDamage)
    {
        fDamaged += _fDamage;
    };

    void SetDamage(float _fDamage)
    {
        fDamaged = _fDamage;
    };

    float GetDamage() const
    {
        return fDamaged;
    };
    glm::vec3 GetPos() const;
    glm::vec3 GetDir() const;
    float GetDirY() const;

    float GetDistance(glm::vec3 &vPos) const
    {
        return sqrtf(storm::math::lengthSquared(vPos - GetPos()));
    };

    void SetMaxFireDistance(float fMaxFireDistance)
    {
        this->fMaxFireDistance = fMaxFireDistance;
    };

    void SetRechargeEnable(bool bRechargeEnable)
    {
        bCanRecharge = bRechargeEnable;
    }

    bool isLoad() const
    {
        return bLoad;
    }

    bool isEmpty() const
    {
        return bEmpty;
    }

    bool isReady2Fire() const
    {
        return (bReady2Fire & (!isDamaged()));
    } // CHECK-ME
    bool isDamaged() const
    {
        return fDamaged >= 1.0f;
    }

    bool isDisabled() const
    {
        return fDamaged >= 2.0f;
    }

    bool isFired() const
    {
        return bFired;
    }

    bool isRecharged() const
    {
        return bRecharged;
    }

    void Save(CSaveLoad *pSL) const;
    void Load(CSaveLoad *pSL, AIAttributesHolder *_pAHolder, entid_t eid, std::string board, int32_t index);

  private:
    CANNONTYPE CannonType;
};

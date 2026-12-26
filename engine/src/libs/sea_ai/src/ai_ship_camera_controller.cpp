#include "ai_fort.h"
#include "ai_cannon_aim.h"
#include "ai_ship.h"
#include "cannons_range_overlay.h"
#include "controls.h"
#include "player_cannon_target.hpp"
#include "storm/cosmetic_time.hpp"

AIShipCameraController::AIShipCameraController(AIShip *_pAIShip)
{
    dwTarget = RELATION_UNKNOWN;
    pTargetAPointer = nullptr;
    fDelta = 0.0f;
    iCrosshairTex = -1;
    pACrosshair = nullptr;
    SetAIShip(_pAIShip);
}

AIShipCameraController::~AIShipCameraController()
{
    if (iCrosshairTex >= 0)
        AIHelper::pRS->TextureRelease(iCrosshairTex);
}

bool AIShipCameraController::Init()
{
    pACrosshair = AIHelper::pASeaCameras->GetAttributeClass("Crosshair");
    Assert(pACrosshair);
    iCrosshairTex = AIHelper::pRS->TextureCreate(pACrosshair->GetAttribute("Texture"));
    dwSubTexturesX = pACrosshair->GetAttributeAsDword("SubTexX");
    dwSubTexturesY = pACrosshair->GetAttributeAsDword("SubTexY");
    auto *pAColors = pACrosshair->GetAttributeClass("colors");
    if (pAColors)
    {
        // The games name the colours one of two ways: Default/Enemy/... or Normal/TargetEnemy/...
        const bool target = pAColors->GetAttributeClass("TargetEnemy") != nullptr;
        Colors[RELATION_UNKNOWN] = pAColors->GetAttributeAsDword(target ? "Normal" : "default");
        Colors[RELATION_ENEMY] = pAColors->GetAttributeAsDword(target ? "TargetEnemy" : "enemy");
        Colors[RELATION_FRIEND] = pAColors->GetAttributeAsDword(target ? "TargetFriend" : "friend");
        Colors[RELATION_NEUTRAL] = pAColors->GetAttributeAsDword(target ? "TargetNeutral" : "neutral");
        // The games name no colour of their own for an ally.
        Colors[RELATION_ALLIANCE] = Colors[RELATION_FRIEND];
    }
    else
        core.Trace("AIShipCameraController:: Attributes Crosshair.Colors not found!");
    return true;
}

// The controls the scripts may veto (CannonAim_CanUseControl): CannonTargetSwitch as pressed, FleetCommandHints as held.
void AIShipCameraController::ReadAimControls()
{
    const auto allowed = [](const char *control) {
        VDATA *answer = core.Event("CannonAim_CanUseControl", "s", control);
        return answer && answer->GetInt() != 0;
    };
    CONTROL_STATE cs;
    core.Controls->GetControlState("CannonTargetSwitch", cs);
    targetSwitch_ = cs.state == CST_ACTIVATED && allowed("CannonTargetSwitch");
    if (targetSwitch_ && aim_ && !bCameraOutside)
        aim_->SwitchTarget();
    core.Controls->GetControlState("FleetCommandHints", cs);
    const bool held = (cs.state == CST_ACTIVE || cs.state == CST_ACTIVATED) && allowed("FleetCommandHints");
    if (held != fleetHintsHeld_)
    {
        fleetHintsHeld_ = held;
        core.Event("CannonAim_SetFleetHints", "l", held ? 1 : 0);
    }
}

void AIShipCameraController::Execute(float fDeltaTime)
{
    const bool wasOutside = bCameraOutside;
    bCameraOutside = pACrosshair->GetAttributeAsDword("OutsideCamera") != 0;
    targetSwitch_ = false;
    if (!GetAIShip()->isDead())
        ReadAimControls();
    // Coming out of the aiming camera starts without a lock; outside it CannonTargetSwitch takes or lets go one.
    if (bCameraOutside && !wasOutside)
        lock_.Clear();
    if (bCameraOutside && !GetAIShip()->isDead())
        lock_.Update(GetAIShip(), targetSwitch_);
    if (aim_)
    {
        if (bCameraOutside && !wasOutside)
            aim_->Leave();
        if (!bCameraOutside)
        {
            aim_->Execute(fDeltaTime);
            return;
        }
    }

    pTargetAPointer = nullptr;
    dwTarget = RELATION_UNKNOWN;
    auto vOurPos = GetAIShip()->GetPos();

    if (isCameraOutside())
    {
        fDelta = 0.0f;
    }
    else
    {
        uint32_t i, j, iMax;
        glm::mat4 m;

        AIHelper::pRS->GetTransform(D3DTS_VIEW, storm::math::d3dMatrix(m));
        storm::math::invertRigid(m);
        const auto vZ = storm::math::vz(m);

        auto bEnemy = false;
        if (GetAIShip()->GetCannonController()->isCanFire(vZ))
        {
            auto fBestDistance = 1e8f;
            auto vFirePos = GetAIShip()->GetCannonController()->GetFirePos(vZ);

            const auto vFireDir = storm::math::normalizeOrZero(vFirePos - vOurPos);
            const auto fFireDist = sqrtf(storm::math::lengthSquared(vFirePos - vOurPos));
            vFirePos.y = 0.0f;
            // check Ships
            for (i = 0; i < AIShip::AIShips.size(); i++)
                if (GetAIShip() != AIShip::AIShips[i])
                {
                    auto vFakeShipPos = AIShip::AIShips[i]->GetPos() + (storm::math::normalizeOrZero(AIShip::AIShips[i]->GetPos() - vOurPos)) *
                                                                           AIShip::AIShips[i]->GetBoxsize().z * 0.8f;
                    AIHelper::pRS->DrawSphere(vFakeShipPos, 2.0f, 0xFF00FF00);
                    const auto fDistance = storm::math::lengthXZ(vFakeShipPos - vFirePos);
                    if (fDistance <= 0.8f * AIShip::AIShips[i]->GetBoxsize().z)
                    {
                        if (fDistance > fBestDistance)
                            continue;
                        fBestDistance = fDistance;

                        pTargetAPointer = AIShip::AIShips[i]->GetACharacter();
                        dwTarget =
                            Helper.GetRelation(GetAIShip()->GetACharacter(), AIShip::AIShips[i]->GetACharacter());
                    }
                }

            // check Forts cannons
            if (AIFort::pAIFort)
                for (i = 0; i < AIFort::pAIFort->GetNumForts(); i++)
                {
                    auto *pF = AIFort::pAIFort->GetFort(i);
                    iMax = pF->GetAllCannonsNum(); // boal
                    for (j = 0; j < iMax; j++)
                    {
                        auto *const pC = pF->GetCannon(j);
                        if (pC->isDamaged())
                            continue;
                        const auto fDistance = pC->GetDistance(vOurPos);
                        if (fDistance > fFireDist)
                            continue;
                        if (fDistance > fBestDistance)
                            continue;
                        const auto fDot = glm::dot(vFireDir, storm::math::normalizeOrZero(pC->GetPos() - vOurPos));
                        if (fDot < 0.0f)
                            continue;

                        auto vFire2CannonPos = GetAIShip()->GetCannonController()->GetFirePos(vZ, fDistance);
                        const auto fRealDistance = storm::math::lengthSquared(vFire2CannonPos - pC->GetPos());
                        if (fRealDistance > SQR(8.0f))
                            continue;

                        pTargetAPointer = pF->GetACharacter();
                        dwTarget = Helper.GetRelation(GetAIShip()->GetACharacter(), pF->GetACharacter());
                    }
                }

            if (dwTarget != RELATION_UNKNOWN)
            {
                const auto fRealDeltaTime = storm::CosmeticDeltaSeconds(core.GetDeltaTime(), core.GetRDeltaTime());
                fDelta += fRealDeltaTime * 5.0f;
                while (fDelta > 2.0f)
                {
                    fDelta -= static_cast<float>(static_cast<int32_t>(fDelta / 2.0f) * 2);
                }
            }
        }
    }
}

bool AIShipCameraController::Fire()
{
    if (aim_ && !isCameraOutside())
        return aim_->Fire();
    glm::mat4 m;

    AIHelper::pRS->GetTransform(D3DTS_VIEW, storm::math::d3dMatrix(m));
    storm::math::invertRigid(m);
    const auto vZ = storm::math::vz(m);
    if (!GetAIShip()->GetCannonController()->isCanFire(vZ))
        return false;

    if (dwTarget != RELATION_UNKNOWN && pTargetAPointer)
    {
        auto *const pMainGroupCharacter = Helper.GetMainCharacter(pTargetAPointer);
        core.Event(SHIP_FIRE_ACTION, "aal", pTargetAPointer, pMainGroupCharacter,
                   Helper.GetScriptRelationSafe(GetAIShip()->GetACharacter(), pTargetAPointer));
    }

    return GetAIShip()->GetCannonController()->Fire(storm::math::pos(m), vZ);
}

bool AIShipCameraController::FireAtLock()
{
    return lock_.Fire(GetAIShip());
}

ATTRIBUTES *AIShipCameraController::CannonTarget() const
{
    if (!bCameraOutside)
        return aim_ ? aim_->Target() : nullptr;
    return lock_.Character();
}

void AIShipCameraController::SetAIShip(AIShip *pShip)
{
    if (pShip != pOurAIShip)
    {
        if (aim_)
            LeaveAimingCamera();
        aim_.reset();
        lock_.Clear();
    }
    pOurAIShip = pShip;
}

void AIShipCameraController::EnterAimingCamera()
{
    if (!aim_)
        aim_ = std::make_unique<AICannonAim>(GetAIShip(), pACrosshair);
    aim_->Enter();
    if (SHIP_BASE *ship = GetAIShip()->GetShipBasePointer())
        ship->SetAimingView(true);
}

void AIShipCameraController::ResumeAimingCamera()
{
    // Without a FIRE_CAMERA the scripts' camera inside the ship is the deck's, which its own state restores.
    if (isCameraOutside() || !core.GetEntityPointer(core.GetEntityId("FIRE_CAMERA")))
        return;
    if (!aim_)
        aim_ = std::make_unique<AICannonAim>(GetAIShip(), pACrosshair);
    if (!aim_->Resume())
        return;
    if (SHIP_BASE *ship = GetAIShip()->GetShipBasePointer())
        ship->SetAimingView(true);
}

void AIShipCameraController::LeaveAimingCamera()
{
    if (!aim_)
        return;
    aim_->Leave();
    if (SHIP_BASE *ship = GetAIShip()->GetShipBasePointer())
        ship->SetAimingView(false);
}

void AIShipCameraController::RealizeOverWater()
{
    if (!isCameraOutside())
        return;
    if (AIShip *target = lock_.Ship(GetAIShip()))
        storm::sea_ai::DrawTargetArc(*GetAIShip(), *target);
}

void AIShipCameraController::Realize(float fDeltaTime)
{
    if (isCameraOutside())
        return;
    if (aim_)
    {
        aim_->Realize();
        return;
    }

    glm::mat4 m;
    RS_RECT rCam;

    const auto mOldView = m;
    AIHelper::pRS->GetTransform(D3DTS_VIEW, storm::math::d3dMatrix(mOldView));
    m = mOldView;
    storm::math::invertRigid(m);
    const auto vZ = storm::math::vz(m);
    if (!GetAIShip()->GetCannonController()->isCanFire(vZ))
        return;

    m = glm::mat4(1.0f);
    AIHelper::pRS->SetTransform(D3DTS_VIEW, storm::math::d3dMatrix(m));

    rCam.dwColor = Colors[dwTarget];


    rCam.fAngle = 0.0f;
    const auto fSizeMultiply = 0.9f + (0.2f * ((fDelta > 1.0f) ? fDelta : (2.0f - fDelta)));
    rCam.fSize = fSizeMultiply * pACrosshair->GetAttributeAsFloat("Size");
    rCam.vPos = storm::math::transformPoint(m, glm::vec3(0.0f, 0.0f, 1.0f));
    rCam.dwSubTexture = 0;

    AIHelper::pRS->TextureSet(0, iCrosshairTex);
    AIHelper::pRS->DrawRects(&rCam, 1, pACrosshair->GetAttribute("Technique"), dwSubTexturesX, dwSubTexturesY);

    AIHelper::pRS->SetTransform(D3DTS_VIEW, storm::math::d3dMatrix(mOldView));
}

void AIShipCameraController::Save(CSaveLoad *pSL) const
{
    pSL->SaveDword(dwTarget);
    pSL->SaveFloat(fDelta);
    pSL->SaveDword(bCameraOutside);
}

void AIShipCameraController::Load(CSaveLoad *pSL)
{
    Init();

    dwTarget = pSL->LoadDword();
    fDelta = pSL->LoadFloat();
    bCameraOutside = pSL->LoadDword() != 0;

    pACrosshair->SetAttributeUseDword("OutsideCamera", bCameraOutside);
}

ATTRIBUTES *storm::sea_ai::PlayerCannonTarget()
{
    for (auto *ship : AIShip::AIShips)
        if (ship->isMainCharacter() && !ship->isDead() && ship->GetCameraController())
            return ship->GetCameraController()->CannonTarget();
    return nullptr;
}

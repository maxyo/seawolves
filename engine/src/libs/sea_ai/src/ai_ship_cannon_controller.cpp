#include <array>
#include <thread>

#include "ai_balls.h"
#include "ai_ship.h"
#include "cannons_range_overlay.h"
#include "fire_side.hpp"
#include <platform/android_haptics.hpp>
#include "math_inlines.h"
#include "sea_script_protocol.hpp"

#include <spdlog/spdlog.h>

storm::sea_ai::CannonsRange AIShipCannonController::cannonsRange;
float AIShipCannonController::fMaxCannonDamageDistance = 1.0f;
float AIShipCannonController::fMaxCannonDamageRadiusPoint = 1.0f;

AIShipCannonController::AIShipCannonController(AIShip *_pShip) : bReload(false), bNotEnoughBalls(false)
{
    SetAIShip(_pShip);
}

bool AIShipCannonController::Fire2Position(AISHIP_BORT &bort, const glm::vec3 &vFirePos, float fFireHeight)
{
    const auto bEnoughBalls = isHaveEnoughBallsForBort(bort);
    if (!bEnoughBalls)
        bNotEnoughBalls = true;
    if (!bort.isCharged() || bort.aCannons.empty() || bort.isBortDamaged())
        return false;

    auto vTempFirePos = vFirePos + glm::vec3(0.0f, fFireHeight, 0.0f);

    MESSAGE event;
    auto *pVData = core.Event(SHIP_GET_BORT_FIRE_DELTA, "afff", GetAIShip()->GetACharacter(), vTempFirePos.x,
                              vTempFirePos.y, vTempFirePos.z);
    const auto fRadius = pVData->GetFloat();
    const auto fAng = FRAND(PIm2);
    vTempFirePos += glm::vec3(fRadius * sinf(fAng), 0.0f, fRadius * cosf(fAng));
    const auto vTempFireDir = storm::math::normalizeOrZero(vTempFirePos - pOurAIShip->GetPos());
    storm::sea_ai::ResetBortFire(event, storm::sea_ai::seaScriptProtocol(), GetIndex(GetAIShip()->GetACharacter()),
                                 GetAIShip()->GetShipEID(), bort.sName, vTempFirePos, vTempFireDir);
    core.Event(SHIP_BORT_FIRE, event);

    for (auto &cannon : bort.aCannons)
    {
        if (!cannon.isDamaged())
        {
            cannon.SetRechargeEnable(bEnoughBalls);

            if (debugDrawToggle)
            {
                debugFirePositions.emplace_back(vTempFirePos, ARGB(0xFF, 0xFF, 0xFF, 0x00), float{});
            }

            cannon.Fire(bort.fSpeedV0, vTempFirePos, true);
        }
    }
    bort.ClearCharge(); // FIX-ME
    if (GetAIShip()->isMainCharacter())
        storm::android::haptic(storm::android::Haptic::Broadside); // «Вибрация»: the player's side fired

    return true;
}

AIShipCannonController::AISHIP_BORT *AIShipCannonController::FindBort(std::string_view name)
{
    const auto it = std::find_if(aShipBorts.begin(), aShipBorts.end(),
                                 [&](const AISHIP_BORT &bort) { return storm::iEquals(bort.sName, name); });
    return it == aShipBorts.end() ? nullptr : &*it;
}

bool AIShipCannonController::FireVolley(AISHIP_BORT &bort, std::span<const glm::vec3> targets)
{
    const auto bEnoughBalls = isHaveEnoughBallsForBort(bort);
    if (!bEnoughBalls)
        bNotEnoughBalls = true;
    if (!bort.isCharged() || bort.aCannons.empty() || bort.isBortDamaged() || targets.size() != bort.aCannons.size())
        return false;
    // All or nothing: every intact cannon must be able to fire at its own ball.
    for (size_t i = 0; i < bort.aCannons.size(); i++)
        if (!bort.aCannons[i].isDamaged() && !bort.aCannons[i].CanAimAt(targets[i]))
            return false;

    // the player's own aim: no scattering by the scripts
    MESSAGE event;
    storm::sea_ai::ResetAimedBortFire(event, GetIndex(GetAIShip()->GetACharacter()), GetAIShip()->GetShipEID(),
                                      bort.sName);
    core.Event(SHIP_BORT_FIRE, event);
    for (size_t i = 0; i < bort.aCannons.size(); i++)
    {
        auto &cannon = bort.aCannons[i];
        if (cannon.isDamaged())
            continue;
        cannon.SetRechargeEnable(bEnoughBalls);
        cannon.Fire(bort.fSpeedV0, targets[i], false);
    }
    bort.ClearCharge();
    storm::android::haptic(storm::android::Haptic::Broadside); // «Вибрация»: the player's side fired
    return true;
}

bool AIShipCannonController::Fire(const glm::vec3 &vFireCamPos, const glm::vec3 &vFireDir)
{
    glm::vec3 vAim;
    const uint32_t dwBort = GetCameraFireBort(vFireDir, vAim);
    if (dwBort == INVALID_BORT_INDEX)
        return false;
    FireAlong(aShipBorts[dwBort], vFireCamPos, vAim);
    return true;
}

bool AIShipCannonController::FireAlong(AISHIP_BORT &bort, const glm::vec3 &vFireCamPos, const glm::vec3 &vAim)
{
    const auto vOurPos = GetAIShip()->GetPos();
    const auto fSpeedV0 = GetSpeedV0(bort);

    const auto vTempDir = storm::math::normalizeOrZero(glm::vec3(vAim.x, 0.0f, vAim.z));
    float fAngle = acosf(Clamp(glm::dot(vTempDir, vAim)));
    if (vAim.y < 0)
        fAngle = -fAngle;

    const float fMaxDist = AICannon::CalcMaxFireDistance(bort.fOurBortFireHeight + vOurPos.y, fSpeedV0, fAngle);
    glm::vec3 vFirePos = vFireCamPos + fMaxDist * vAim;
    vFirePos.y = 0.0f;

    Fire2Position(bort, vFirePos, 0.0f);
    return true;
}

bool AIShipCannonController::Fire(const glm::vec3 &vFirePos)
{
    auto bortIt = GetFirstFireBort(vFirePos);
    while (IsValid(bortIt))
    {
        Fire2Position(*bortIt, vFirePos, -1.0f);
        bortIt = GetNextFireBort(bortIt, vFirePos);
    }
    return true;
}

bool AIShipCannonController::Fire(AIShip *pEnemy)
{
    Assert(pEnemy);
    Assert(AIBalls::pAIBalls);

    // The aim height and the mean fire delay are those of the board that faces the enemy now (the callers checked
    // isCanFire(pEnemy), so there is one).
    const auto aimBortIt = GetFirstFireBort(pEnemy->GetPos());
    Assert(IsValid(aimBortIt));
    const auto &protocol = storm::sea_ai::seaScriptProtocol();
    const float fDistance = GetAIShip()->GetDistance(*pEnemy);
    MESSAGE event;

    // The scripts either answer the aim height (CannGFHeight) or only scale the spread of shots around the height
    // the enemy ship's model gives for the loaded ball type (CannGFHeightDisp); the event they handle says which.
    std::optional<SHIP_BASE::CannonAimHeight> aim;
    float fDispersion = 0.0f;
    float fFireHeight = 0.0f;
    event.Reset("af", GetAIShip()->GetACharacter(), fDistance);
    if (VDATA *pDispersion = core.Event(CANNON_GET_FIRE_HEIGHT_DISPERSION, event))
    {
        fDispersion = pDispersion->GetFloat();
        aim = EnemyAimHeight(*pEnemy);
        if (!aim)
            return false;
        fFireHeight = aim->height;
    }
    else
    {
        storm::sea_ai::ResetCannonFireHeight(event, protocol, GetAIShip()->GetACharacter(),
                                             pEnemy->GetACharacter(), aimBortIt->sName);
        VDATA *pVData = core.Event(CANNON_GET_FIRE_HEIGHT, event);
        Assert(pVData);
        fFireHeight = pVData->GetFloat();
    }

    storm::sea_ai::ResetCannonFireTime(event, protocol, GetAIShip()->GetACharacter(), aimBortIt->sName, false, -1);
    VDATA *pVData = core.Event(CANNON_GET_FIRE_TIME, event);
    Assert(pVData);
    const float fFireTime = pVData->GetFloat();

    const float fSpeedV0 = GetSpeedV0(*aimBortIt);
    const float fRealSpeedV0 = fSpeedV0 * AIBalls::pAIBalls->GetMultiplier();
    const float fSpeedZ = pEnemy->GetShipBasePointer()->GetCurrentSpeed();
    const float fAng = pEnemy->GetShipBasePointer()->GetAng().y;

    const auto vEnemyPos = pEnemy->GetPos();

    // rough estimation
    auto vFirePos = fSpeedZ * (fDistance / fRealSpeedV0 + fFireTime) * glm::vec3(sinf(fAng), 0.0f, cosf(fAng)) + vEnemyPos;

    auto bortIt = GetFirstFireBort(vFirePos);
    while (IsValid(bortIt))
    {
        const auto &cannons = bortIt->aCannons;
        if (!cannons.empty())
        {
            const auto &midCannon = cannons[cannons.size() / 2];
            // every board's shot draws its own height around the aim
            const float fBortFireHeight = aim ? DrawAimHeight(*aim, fDispersion) : fFireHeight;
            const auto vTargetEnemyPos = vEnemyPos + glm::vec3{0.0f, fBortFireHeight, 0.0f};

            // calc average real speed
            const float fRealAng = midCannon.CalcHeightFireAngle(fSpeedV0, storm::math::normalizeOrZero(vTargetEnemyPos - midCannon.GetPos()), vTargetEnemyPos);
            const float fSpeedV = fRealSpeedV0 * cosf(fRealAng);

            // calc precise pos
            TOUCH_PARAMS touchParamsNew;
            pEnemy->GetShipBasePointer()->TouchMove(static_cast<uint32_t>((fDistance / fSpeedV + fFireTime) * 1000.0f),
                                                    nullptr, &touchParamsNew);
            vFirePos = touchParamsNew.vPos;

            if (debugDrawToggle)
            {
                debugFirePositions.emplace_back(vEnemyPos, ARGB(0xFF, 0xFF, 0x00, 0x00), float{});
                debugFirePositions.emplace_back(vFirePos + glm::vec3{0.0f, fBortFireHeight, 0.0f},
                                                ARGB(0xFF, 0x00, 0xFF, 0x00), float{});
            }

            Fire2Position(*bortIt, vFirePos, fBortFireHeight);
            bortIt = GetNextFireBort(bortIt, vFirePos);
        }
    }
    return true;
}

std::optional<SHIP_BASE::CannonAimHeight> AIShipCannonController::EnemyAimHeight(AIShip &enemy) const
{
    const ATTRIBUTES *pACharge =
        GetAIShip()->GetACharacter()->FindAClass(GetAIShip()->GetACharacter(), "Ship.Cannons.Charge.Type");
    const std::string *ballType =
        pACharge ? AIBalls::pAIBalls->FindBallTypeName(pACharge->GetAttributeAsDword()) : nullptr;
    const auto aim = ballType ? enemy.GetShipBasePointer()->GetCannonAimHeight(*ballType) : std::nullopt;
    if (!aim)
        spdlog::error("sea_ai: no aim height for the ball type {} the character {} loaded (Ship.Cannons.Charge.Type "
                      "{}): its ship holds fire",
                      ballType ? *ballType : std::string("(none)"),
                      to_string(GetAIShip()->GetACharacter()->GetAttribute("id")),
                      pACharge ? std::to_string(pACharge->GetAttributeAsDword()) : std::string("(none)"));
    return aim;
}

float AIShipCannonController::DrawAimHeight(const SHIP_BASE::CannonAimHeight &aim, float dispersion)
{
    const float t = std::clamp(0.5f + 0.25f * aimHeightDeviation_(aimHeightRandom_), 0.0f, 1.0f);
    return std::clamp(std::abs((t - 0.5f) * aim.spread * dispersion + aim.height), 0.5f, 100.0f);
}

void AIShipCannonController::Execute(float fDeltaTime)
{
    UpdateParameters();

    const glm::vec3 vOurPos = GetAIShip()->GetPos();

    if (bReload)
    {
        bNotEnoughBalls = false;

        for (auto &bort : aShipBorts)
        {
            const bool bEnoughBalls = isHaveEnoughBallsForBort(bort);
            if (!bEnoughBalls)
                bNotEnoughBalls = true;
            for (auto &aCannon : bort.aCannons)
            {
                AICannon *pC = &aCannon;
                if (pC->isDamaged())
                    continue;
                pC->SetRechargeEnable(bEnoughBalls);
                pC->Recharge();
            }
        }
        bReload = false;
    }

    if (GetAIShip()->isMainCharacter())
    {
        bNotEnoughBalls = false;
        for (auto &bort : aShipBorts)
        {
            if (isHaveEnoughBallsForBort(bort))
                continue;
            bNotEnoughBalls = true;
            break;
        }
        core.Event(SHIP_NOT_ENOUGH_BALLS, "l", bNotEnoughBalls);
    }

    for (auto &bort : aShipBorts)
    {
        if (!bort.aCannons.empty())
        {
            // set maximum MaxFireDistance for all cannons
            const float fMaxBortFireDistance =
                AICannon::CalcMaxFireDistance(bort.fOurBortFireHeight + vOurPos.y, GetSpeedV0(bort), bort.fFireAngMax);
            for (auto &aCannon : bort.aCannons)
            {
                aCannon.SetMaxFireDistance(fMaxBortFireDistance);
            }

            int32_t dwReadyCannonsAfter = 0, dwReadyCannonsBefore = 0;

            bort.fChargePercent = 0.0f;
            for (uint32_t j = 0; j < bort.aCannons.size(); j++)
            {
                AICannon *pC = &bort.aCannons[j];

                if (!(pC->isFired() || pC->isRecharged() || pC->isDamaged() || pC->isEmpty()))
                    dwReadyCannonsBefore++;

                if (pC->isDamaged())
                    continue;

                pC->Execute(fDeltaTime);
                bort.fChargePercent += pC->GetRechargePercent();

                if (!(pC->isFired() || pC->isRecharged() || pC->isDamaged() || pC->isEmpty()))
                    dwReadyCannonsAfter++;
            }
            // prevent division by zero (mitrocosta)
            const auto intactCannons = GetBortIntactCannonsNum(bort);
            if (intactCannons > 0)
            {
                bort.fChargePercent /= intactCannons;
            }
            else
            {
                bort.fChargePercent = .0f;
            }

            if (dwReadyCannonsBefore != dwReadyCannonsAfter && dwReadyCannonsAfter == GetBortIntactCannonsNum(bort))
            // aShipBorts[i].fChargePercent >= 0.999f)
            {
                core.Event(SHIP_BORT_RELOADED, "as", GetAIShip()->GetACharacter(), bort.sName.c_str());
            }

            // update borts parameters for script
            {
                ATTRIBUTES *pAPlayer = GetAIShip()->GetACharacter();
                ATTRIBUTES *pABorts = pAPlayer->FindAClass(pAPlayer, "Ship.Cannons.Borts");
                Assert(pABorts);
                pABorts->SetAttribute(bort.sName.c_str(), "");
                ATTRIBUTES *pACurBort = pABorts->FindAClass(pABorts, bort.sName.c_str());
                Assert(pACurBort);

                pACurBort->SetAttributeUseFloat("MaxFireDistance", bort.fMaxFireDistance);
                pACurBort->SetAttributeUseFloat("ChargeRatio", bort.fChargePercent);
                pACurBort->SetAttributeUseFloat("DamageRatio",
                                                1.0f - (static_cast<float>(GetBortIntactCannonsNum(bort)) +
                                                        static_cast<float>(GetBortDisabledCannonsNum(bort))) /
                                                static_cast<float>(bort.aCannons.size()));
                //        pACurBort->SetAttributeUseFloat("DamageRatio",
                //                                        1.0f - static_cast<float>(GetBortIntactCannonsNum(i)) /
                //                                        static_cast<float>(pBort
            }
        }
    }
}

// return (fire distance) angle
float AIShipCannonController::GetBortHeightAngle(const AISHIP_BORT &bort) const
{
    glm::mat4 m;
    storm::math::copy3x3(*&m, *GetAIShip()->GetMatrix());

    glm::vec3 v;
    v.y = 0.0f;
    v.x = sinf(bort.fFireDir);
    v.z = cosf(bort.fFireDir);

    return atan2f((storm::math::transformPoint(m, v)).y, 1.0f);
}

float AIShipCannonController::GetFireDistance(bool bMaxFireDistance) const
{
    float fDistance = (bMaxFireDistance) ? 0.0f : 1e10f;

    const glm::vec3 vOurPos = GetAIShip()->GetPos();

    for (const auto &bort : aShipBorts)
    {
        if (!bort.aCannons.empty())
        {
            const float fMaxFireDistance =
                AICannon::CalcMaxFireDistance(bort.fOurBortFireHeight + vOurPos.y, GetSpeedV0(bort),
                                              GetBortHeightAngle(bort) + bort.fFireAngMax);
            if (bMaxFireDistance && fDistance < fMaxFireDistance)
                fDistance = fMaxFireDistance;
            if (!bMaxFireDistance && fDistance > fMaxFireDistance)
                fDistance = fMaxFireDistance;
        }
    }
    return fDistance;
}

bool AIShipCannonController::UpdateParameters()
{
    const glm::vec3 vOurPos = GetAIShip()->GetPos();
    const glm::vec3 vZ = storm::math::normalizeOrZero(storm::math::vz(*GetAIShip()->GetMatrix()));

    // updates borts parameters
    const auto &protocol = storm::sea_ai::seaScriptProtocol();
    for (auto &bort : aShipBorts)
    {
        if (!bort.aCannons.empty())
        {
            const auto ballistics = storm::sea_ai::ReadBoardBallistics(GetAIShip()->GetACharacter(), bort.sName);
            // Until a row takes the cannons' limits, the board keeps the ship type's it was made with.
            const auto angles =
                storm::sea_ai::SelectBoardAngles(protocol, {bort.fFireAngMin, bort.fFireAngMax}, ballistics);
            bort.fFireAngMin = angles.fireAngMin;
            bort.fFireAngMax = angles.fireAngMax;
            const float fSpeedV0 = ballistics.speedV0;
            bort.fSpeedV0 = fSpeedV0;
            bort.fMaxFireDistance = AICannon::CalcMaxFireDistance(bort.fOurBortFireHeight + vOurPos.y, fSpeedV0, GetBortHeightAngle(
                                                                           bort) + bort.fFireAngMax);
            const float fDir = bort.fFireDir;
            float fZone = bort.fFireZone;

            auto v = glm::vec3(sinf(fDir), 0.0f, cosf(fDir));
            RotateAroundY(v.x, v.z, vZ.z, vZ.x);
            bort.vDirection = v;

        }
    }
    return true;
}

glm::vec3 AIShipCannonController::GetBortDirection(const AISHIP_BORT &bort) const
{
    const float fDir = bort.fFireDir;
    auto v = glm::vec3(sinf(fDir), 0.0f, cosf(fDir));
    const glm::vec3 vZ = storm::math::normalizeOrZero(storm::math::vz(*GetAIShip()->GetMatrix())); // FIX-ME?
    RotateAroundY(v.x, v.z, vZ.z, vZ.x);
    return v;
}

glm::vec3 AIShipCannonController::GetFirePos(const glm::vec3 &vFireDir, float fDistance)
{
    const glm::vec3 vOurPos = GetAIShip()->GetPos();

    glm::vec3 vAim;
    const uint32_t dwBort = GetCameraFireBort(vFireDir, vAim);
    if (dwBort == INVALID_BORT_INDEX)
    {
        return {1e5f, 0.0f, 1e5f};
    }
    const float fSpeedV0 = GetSpeedV0(aShipBorts[dwBort]);

    const glm::vec3 vTempDir = storm::math::normalizeOrZero(glm::vec3(vAim.x, 0.0f, vAim.z));
    float fAngle = acosf(Clamp(glm::dot(vTempDir, vAim)));
    if (vAim.y < 0)
        fAngle = -fAngle;

    const float fMaxDist =
        AICannon::CalcMaxFireDistance(aShipBorts[dwBort].fOurBortFireHeight + vOurPos.y, fSpeedV0, fAngle);
    if (fDistance > fMaxDist)
        fDistance = fMaxDist;

    const float t = fDistance / (fSpeedV0 * cosf(fAngle));
    const float y = fSpeedV0 * t * sinf(fAngle) - AIHelper::fGravity * SQR(t) / 2.0f;

    const glm::vec3 vPos = vOurPos + fDistance * vTempDir + glm::vec3(0.0f, y, 0.0f);

    return vPos;
}

glm::vec3 AIShipCannonController::GetFirePos(const glm::vec3 &vFireDir)
{
    const glm::vec3 vOurPos = GetAIShip()->GetPos();

    glm::vec3 vAim;
    const uint32_t dwBort = GetCameraFireBort(vFireDir, vAim);
    if (dwBort == INVALID_BORT_INDEX)
    {
        return {1e5f, 0.0f, 1e5f};
    }
    const float fSpeedV0 = GetSpeedV0(aShipBorts[dwBort]);

    const glm::vec3 vTempDir = storm::math::normalizeOrZero(glm::vec3(vAim.x, 0.0f, vAim.z));
    float fAngle = acosf(Clamp(glm::dot(vTempDir, vAim)));
    if (vAim.y < 0)
        fAngle = -fAngle;

    const float fMaxDist =
        AICannon::CalcMaxFireDistance(aShipBorts[dwBort].fOurBortFireHeight + vOurPos.y, fSpeedV0, fAngle);

    return vOurPos + fMaxDist * vAim;
}

uint32_t AIShipCannonController::GetCameraFireBort(const glm::vec3 &vCamDir, glm::vec3 &vAim) const
{
    const auto side = [this](int i) -> std::optional<storm::fire_side::Side> {
        const auto &bort = aShipBorts[i];
        // A side fires with its intact guns (isBortDamaged's count is only refreshed on loading).
        if (GetBortIntactCannonsNum(bort) == 0)
            return std::nullopt;
        return storm::fire_side::Side{atan2f(bort.vDirection.x, bort.vDirection.z), bort.fFireZone};
    };
    const float fLook = atan2f(vCamDir.x, vCamDir.z);
    const int iBort = storm::fire_side::nearest(fLook, static_cast<int>(aShipBorts.size()), side);
    if (iBort < 0)
        return INVALID_BORT_INDEX;
    // The view's azimuth clamped into the zone; the elevation is the view's own.
    const glm::vec3 vView = storm::math::normalizeOrZero(vCamDir);
    const float fHorizontal = sqrtf(SQR(vView.x) + SQR(vView.z));
    const float fAim = storm::fire_side::clampInto(fLook, *side(iBort));
    vAim = glm::vec3(fHorizontal * sinf(fAim), vView.y, fHorizontal * cosf(fAim));
    return static_cast<uint32_t>(iBort);
}

bool AIShipCannonController::isCanFire(const glm::vec3 &vCamDir) const
{
    glm::vec3 vAim;
    const uint32_t dwBort = GetCameraFireBort(vCamDir, vAim);
    if (dwBort == INVALID_BORT_INDEX)
        return false;
    const auto &bort = aShipBorts[dwBort];

    // check fire height angle
    glm::vec3 v1 = bort.vDirection;
    v1 = storm::math::normalizeOrZero(glm::vec3(v1.x, vCamDir.y, v1.z));
    glm::vec3 v2 = storm::math::normalizeOrZero(glm::vec3(v1.x, sinf(GetBortHeightAngle(bort)), v1.z));
    const float fSub = v2.y - v1.y;
    const float fAng = acosf(Clamp(glm::dot(v1, v2)));
    if (fSub > 0.0f && fAng > fabsf(bort.fFireAngMin))
        return false;
    if (fSub < 0.0f && fAng > fabsf(bort.fFireAngMax))
        return false;
    return true;
}

bool AIShipCannonController::isCanFireBort(const AISHIP_BORT &bort, const glm::vec3 &vFirePos,
                                           float *pfZapasDistance) const
{
    if (bort.aCannons.empty())
        return false;
    if (bort.isBortDamaged())
        return false;

    glm::vec3 vFireDir = (vFirePos - pOurAIShip->GetPos());
    vFireDir = storm::math::normalizeOrZero(glm::vec3(vFireDir.x, 0.0f, vFireDir.z));
    const float fFireDist = sqrtf(storm::math::lengthSquared(vFirePos - pOurAIShip->GetPos()));

    // check distance limit
    if (fFireDist > bort.fMaxFireDistance)
        return false;

    const float fY0 = glm::dot(vFireDir, bort.vDirection);
    if (fY0 <= bort.fCosFireZone)
        return false;

    if (pfZapasDistance)
        *pfZapasDistance = bort.fMaxFireDistance - fFireDist;

    return true;
}

auto AIShipCannonController::GetBestFireBortOnlyDistance(glm::vec3 vFirePos, float fZapasDistance)
    -> decltype(aShipBorts)::iterator
{
    const float fFireDist = sqrtf(storm::math::lengthSquared(vFirePos - pOurAIShip->GetPos()));
    auto bestBortIt = std::end(aShipBorts);
    const glm::vec3 vOurPos = GetAIShip()->GetPos();
    const auto vOurDir = glm::vec3(sinf(GetAIShip()->GetAng().y), 0.0f, cosf(GetAIShip()->GetAng().y));
    float fBestAng = 1e8f;
    for (auto bort = std::begin(aShipBorts); bort != std::end(aShipBorts); ++bort)
    {
        if (!bort->aCannons.empty())
        {
            if (!bort->isCharged() || bort->isBortDamaged())
                continue;

            const float fSpeedV0 = GetSpeedV0(*bort);
            const float fMaxFireDistance = AICannon::CalcMaxFireDistance(bort->fOurBortFireHeight + vOurPos.y, fSpeedV0,
                                                                         GetBortHeightAngle(*bort) + bort->fFireAngMax);
            if (fFireDist > fMaxFireDistance)
                continue;
            if (fMaxFireDistance - fFireDist < fZapasDistance)
                continue;

            glm::vec3 vBortDir = GetBortDirection(*bort);
            const float fAng = acosf(Clamp(glm::dot(vOurDir, vBortDir)));
            if (fAng < fBestAng)
            {
                fBestAng = fAng;
                bestBortIt = bort;
            }
        }
    }
    return bestBortIt;
}

auto AIShipCannonController::GetFirstFireBort(const glm::vec3 &vFirePos, float *pfZapasDistance)
    -> decltype(aShipBorts)::iterator
{
    for (auto it = std::begin(aShipBorts); it != std::end(aShipBorts); ++it)
    {
        if (!it->aCannons.empty() && isCanFireBort(*it, vFirePos, pfZapasDistance) && !it->isBortDamaged())
            return it;
    }

    return std::end(aShipBorts);
}

auto AIShipCannonController::GetNextFireBort(const decltype(aShipBorts)::iterator bortIt, const glm::vec3 &vFirePos,
                                             float *pfZapasDistance)
    -> decltype(aShipBorts)::iterator
{
    if (bortIt != std::end(aShipBorts))
    {
        for (auto it = bortIt + 1; it != std::end(aShipBorts); ++it)
        {
            if (!it->aCannons.empty() && isCanFireBort(*it, vFirePos, pfZapasDistance) && !it->isBortDamaged())
                return it;
        }
    }
    return std::end(aShipBorts);
}

bool AIShipCannonController::IsValid(const decltype(aShipBorts)::const_iterator bortIt) const
{
    return bortIt != std::cend(aShipBorts);
}

bool AIShipCannonController::isCanFirePos(const glm::vec3 &vFirePos)
{
    return IsValid(GetFirstFireBort(vFirePos));
}

bool AIShipCannonController::isCanFire(AIShip *pEnemy)
{
    Assert(pEnemy);
    return IsValid(GetFirstFireBort(pEnemy->GetPos()));
}

float AIShipCannonController::GetSpeedV0(const AISHIP_BORT &bort) const
{
    return storm::sea_ai::ReadBoardBallistics(GetAIShip()->GetACharacter(), bort.sName).speedV0;
}

void AIShipCannonController::BoardBase(const AISHIP_BORT &bort, glm::vec3 &origin, float &halfWidth) const
{
    const glm::vec2 across(bort.vDirection.z, -bort.vDirection.x);
    float lo = 1e9f, hi = -1e9f;
    glm::vec3 pLo{}, pHi{};
    for (const auto &cannon : bort.aCannons)
    {
        const glm::vec3 p = cannon.GetPos();
        const float s = p.x * across.x + p.z * across.y;
        if (s < lo)
            lo = s, pLo = p;
        if (s > hi)
            hi = s, pHi = p;
    }
    origin = bort.aCannons.empty() ? GetAIShip()->GetPos() : (pLo + pHi) * 0.5f;
    halfWidth = bort.aCannons.empty() ? 0.0f : (hi - lo) * 0.5f;
}

void AIShipCannonController::RealizeOverWater(float fDeltaTime)
{
    if (cannonsRange.Shown())
    {
        fCannonsRangeTime += fDeltaTime;
        storm::sea_ai::DrawCannonSectors(*this, fCannonsRangeTime);
    }
    else
        fCannonsRangeTime = 0.0f;
}

void AIShipCannonController::Realize(float fDeltaTime)
{
    using namespace std::chrono_literals;

    if (core.Controls->GetDebugAsyncKeyState('H') < 0)
    {
        debugDrawToggle = !debugDrawToggle;
        std::this_thread::sleep_for(100ms);
    }

    if (!debugDrawToggle)
    {
        return;
    }

    for (auto it = debugFirePositions.begin(); it != debugFirePositions.end();)
    {
        constexpr auto kDebugFadeTime = 3.0f;
        if (auto &[pos, color, dt] = *it; dt <= kDebugFadeTime)
        {
            dt += fDeltaTime;

            glm::vec3 cPos;
            glm::vec3 cAng;
            float cFov;
            AIHelper::pRS->GetCamera(cPos, cAng, cFov);

            const auto dist = glm::length(pos - cPos);

            float radius = 0.3f;
            if (dist > 1.0f)
            {
                radius *= sqrtf(dist);
            }
            AIHelper::pRS->DrawSphere(pos, radius, color);
            ++it;
        }
        else
        {
            it = debugFirePositions.erase(it);
        }
    }

    static std::vector<RS_LINE> Lines;
    Lines.clear();

    for (const auto &bort : aShipBorts)
    {
        for (const auto &cannon : bort.aCannons)
        {
            if (!cannon.isDamaged())
            {
                constexpr auto red = ARGB(0xFF, 0xDC, 0x14, 0x3C);
                constexpr auto green = ARGB(0xFF, 0x7C, 0xFC, 0x00);

                const auto &&vPos = cannon.GetPos();
                Lines.emplace_back(RS_LINE{vPos, red});
                Lines.emplace_back(RS_LINE{vPos + 5.0f * cannon.GetDir(), red});
                Lines.emplace_back(RS_LINE{vPos, green});
                Lines.emplace_back(RS_LINE{vPos + glm::vec3{0.0f, cannon.GetDirY(), 0.0f}, green});
            }
        }
    }

    if (!Lines.empty())
    {
        AIHelper::pRS->SetTransform(D3DTS_WORLD, storm::math::d3dMatrix(glm::mat4()));
        AIHelper::pRS->DrawLines(Lines.data(), Lines.size() / 2, "Line");
    }

    if (GetAIShip()->isMainCharacter())
    {
        std::string buf;
        for (const auto &bort : aShipBorts)
        {
            buf += fmt::format("{:.3f} ", GetBortHeightAngle(bort));
        }
        AIHelper::pRS->Print(200, 20, buf.c_str());
    }

    struct tr_vertex
    {
        glm::vec3 vPos;
        uint32_t dwColor;
    };

    static std::vector<tr_vertex> Verts;
    Verts.clear();

    glm::mat4 m;
    storm::math::copy3x3(m, *GetAIShip()->GetMatrix());
    const glm::vec3 vZ = storm::math::normalizeOrZero(storm::math::vz(m));
    const glm::vec3 vPosTemp = GetAIShip()->GetPos();
    for (const auto &bort : aShipBorts)
    {
        if (!bort.aCannons.empty())
        {
            // calc fire range
            float fDist = SQR(GetSpeedV0(bort)) / AIHelper::fGravity;
            fDist *= sinf(2.0f * (GetBortHeightAngle(bort) + bort.fFireAngMax));
            // draw baba
            const float fDir = bort.fFireDir;
            const float fRastr = bort.fFireZone;
            const float fDA = PId2 / 36.0f;
            for (float fAng = fDir - fRastr / 2.0f; fAng < fDir + fRastr / 2.0f; fAng += fDA)
            {
                glm::vec3 v[3]{};
                const float R = fDist;
                v[0].x = vPosTemp.x;
                v[0].z = vPosTemp.z;

                v[1].x = R * sinf(fAng);
                v[1].z = R * cosf(fAng);
                RotateAroundY(v[1].x, v[1].z, vZ.z, vZ.x);
                v[1] += v[0];

                v[2].x = R * sinf(fAng + fDA);
                v[2].z = R * cosf(fAng + fDA);
                RotateAroundY(v[2].x, v[2].z, vZ.z, vZ.x);
                v[2] += v[0];

                constexpr auto color = ARGB(0x0F, 0x90, 0xEE, 0x90);
                Verts.emplace_back(tr_vertex{v[0], color});
                Verts.emplace_back(tr_vertex{v[1], color});
                Verts.emplace_back(tr_vertex{v[2], color});
            }
        }
    }

    if (!Verts.empty())
    {
        AIHelper::pRS->SetTransform(D3DTS_WORLD, storm::math::d3dMatrix(glm::mat4()));
        AIHelper::pRS->DrawPrimitiveUP(D3DPT_TRIANGLELIST, D3DFVF_XYZ | D3DFVF_DIFFUSE, Verts.size() / 3, &Verts[0],
                                       sizeof(tr_vertex), "ShipCannonAngles");
    }
}

bool AIShipCannonController::Init(ATTRIBUTES *_pAShip)
{
    pAShip = _pAShip;

    ATTRIBUTES *pACharacter = GetAIShip()->GetACharacter();
    ATTRIBUTES *pABorts = pACharacter->FindAClass(pACharacter, "Ship.Cannons.Borts");
    Assert(pABorts);

    // init borts from ShipsTypes attributes
    ATTRIBUTES *pAP = pAShip->FindAClass(pAShip, "Cannons.Borts");
    if (!pAP)
        return false;
    uint32_t dwIdx = 0;
    while (true)
    {
        ATTRIBUTES *pBortAttribute = pAP->GetAttributeClass(dwIdx);
        if (!pBortAttribute)
            break;

        aShipBorts.emplace_back();
        AISHIP_BORT &bort = aShipBorts.back();
        bort.sName = pBortAttribute->GetThisName();
        bort.fFireZone =
            storm::sea_ai::BoardFireZone(storm::sea_ai::seaScriptProtocol(), pBortAttribute->GetAttributeAsFloat("FireZone"));
        bort.fFireAngMin = pBortAttribute->GetAttributeAsFloat("FireAngMin");
        bort.fFireAngMax = pBortAttribute->GetAttributeAsFloat("FireAngMax");
        bort.fFireDir = pBortAttribute->GetAttributeAsFloat("FireDir");
        bort.dwNumDamagedCannons = 0;

        bort.fCosFireZone = cosf(bort.fFireZone / 2.0f);
        dwIdx++;

        // create damages
        char buf[512];
        sprintf_s(buf, "%s.damages", bort.sName.c_str());
        pABorts->CreateSubAClass(pABorts, buf);
    }

    return ScanShipForCannons();
}

bool AIShipCannonController::ScanShipForCannons()
{

    ATTRIBUTES *pACharacter = GetAIShip()->GetACharacter();
    ATTRIBUTES *pABorts = pACharacter->FindAClass(pACharacter, "Ship.Cannons.Borts");
    Assert(pABorts);
    MODEL *pModel = GetAIShip()->GetModel();
    Assert(pModel);

    // search and add cannons
    uint32_t dwIdx = 0;
    NODE *pNode;
    while ((pNode = pModel->GetNode(dwIdx)))
    {
        GEOS::INFO info;
        pNode->geo->GetInfo(info);
        for (size_t i = 0; i < static_cast<uint32_t>(info.nlabels); i++)
        {
            GEOS::LABEL label;
            pNode->geo->GetLabel(i, label);
            for (auto &bort : aShipBorts)
                if (storm::iEquals(bort.sName, label.group_name))
                {
                    bort.aCannons.emplace_back();
                    AICannon *pCannon = &bort.aCannons.back();
                    const glm::mat4 m;
                    memcpy(storm::math::d3dMatrix(m), label.m, sizeof(m));
                    bort.fOurBortFireHeight += storm::math::pos(m).y;
                    pCannon->Init(GetAIShip(), GetAIShip()->GetShipEID(), label, bort.sName,
                                  static_cast<int32_t>(bort.aCannons.size() - 1));

                    char buf[512];
                    sprintf_s(buf, "%s.damages", label.group_name);
                    ATTRIBUTES *pADamages = pABorts->FindAClass(pABorts, buf);
                    sprintf_s(buf, "c%zd", bort.aCannons.size() - 1);
                    const float fDamage = pADamages->GetAttributeAsFloat(buf, 0.0f);
                    pADamages->SetAttributeUseFloat(buf, fDamage);
                    pCannon->SetDamage(fDamage);
                    if (pCannon->isDamaged())
                        bort.dwNumDamagedCannons++;

                    break;
                }
        }
        dwIdx++;
    }

    // calculate medium fire point for this ship
    for (auto &bort : aShipBorts)
    {
        if (!bort.aCannons.empty())
        {
            bort.fOurBortFireHeight /= static_cast<float>(bort.aCannons.size());

            const bool bHaveEnoughBalls = isHaveEnoughBallsForBort(bort);
            if (!bHaveEnoughBalls)
                bNotEnoughBalls = true;

            for (auto &aCannon : bort.aCannons)
                aCannon.QuickRecharge(bHaveEnoughBalls);
        }
    }

    // TEST !!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!1
    // TEST !!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!1
    return true;
}

uint32_t AIShipCannonController::GetCannonsNum() const
{
    uint32_t dwCannonsNum = 0;
    for (const auto &bort : aShipBorts)
        dwCannonsNum += GetBortIntactCannonsNum(bort);
    return dwCannonsNum;
}

void AIShipCannonController::ListGuns(ShipGuns &guns) const
{
    constexpr std::array<std::pair<std::string_view, ShipGun::Side>, 4> sides{{{"cannonl", ShipGun::Side::Left},
                                                                               {"cannonr", ShipGun::Side::Right},
                                                                               {"cannonf", ShipGun::Side::Front},
                                                                               {"cannonb", ShipGun::Side::Back}}};
    guns.clear();
    for (const auto &bort : aShipBorts)
    {
        const auto side =
            std::ranges::find_if(sides, [&](const auto &known) { return storm::iEquals(bort.sName, known.first); });
        if (side == sides.end())
            continue; // a board the crew has no places for
        for (const auto &cannon : bort.aCannons)
        {
            guns.push_back(cannon.CrewView());
            guns.back().side = side->second;
        }
    }
}

uint32_t AIShipCannonController::GetBortIntactCannonsNum(const AISHIP_BORT& bort) const
{
    uint32_t dwCannons = 0;
    for (const auto &aCannon : bort.aCannons)
        if (!aCannon.isDamaged())
            dwCannons++;
    return dwCannons;
}

// ugeen : need for correct ship cannons random
uint32_t AIShipCannonController::GetBortDisabledCannonsNum(const AISHIP_BORT &bort) const
{
    uint32_t dwCannons = 0;
    for (const auto &aCannon : bort.aCannons)
        if (aCannon.isDisabled())
            dwCannons++;
    return dwCannons;
}

bool AIShipCannonController::isHaveEnoughBallsForBort(const AISHIP_BORT &bort) const
{
    VDATA *pvData = core.Event(SHIP_GET_CURRENT_BALLS_NUM, "a", GetAIShip()->GetACharacter());
    Assert(pvData);
    if (static_cast<int32_t>(GetBortIntactCannonsNum(bort)) > pvData->GetInt())
        return false;
    return true;
}

void AIShipCannonController::Unload()
{
    for (auto &bort : aShipBorts)
    {
        for (auto &aCannon : bort.aCannons)
        {
            AICannon *pC = &aCannon;
            if (!pC->isDamaged())
                pC->Unload();
        }
    }
}

void AIShipCannonController::Reload()
{
    Unload();
    bReload = true;
}

void AIShipCannonController::CheckCannonsBoom(float fTmpCannonDamage, const glm::vec3 &vPnt)
{
    char str[512];

    ATTRIBUTES *pACharacter = GetAIShip()->GetACharacter();
    ATTRIBUTES *pABorts = pACharacter->FindAClass(pACharacter, "Ship.Cannons.Borts");
    Assert(pABorts);

    for (auto &bort : aShipBorts)
    {
        sprintf_s(str, "%s.damages", bort.sName.c_str());
        ATTRIBUTES *pADamages = pABorts->FindAClass(pABorts, str);
        Assert(pADamages);
        ATTRIBUTES *pACurBort = pABorts->FindAClass(pABorts, bort.sName.c_str());
        Assert(pACurBort);

        for (uint32_t j = 0; j < bort.aCannons.size(); j++)
        {
            AICannon *pC = &bort.aCannons[j];
            if (pC->isDamaged())
                continue;
            glm::vec3 vCPos = pC->GetPos() - pC->GetDir() * fMaxCannonDamageRadiusPoint;
            const float fDistance = sqrtf(storm::math::lengthSquared(vPnt - vCPos));

            if (fDistance > fMaxCannonDamageDistance)
                continue;
            MESSAGE event;
            storm::sea_ai::ResetCannonDamage(event, storm::sea_ai::seaScriptProtocol(), GetAIShip()->GetACharacter(),
                                             fTmpCannonDamage, pC->GetDamage(), fDistance, vPnt, bort.sName);
            VDATA *pVData = core.Event(CANNON_DAMAGE, event);

            sprintf_s(str, "c%d", j);

            pC->SetDamage(pVData->GetFloat());
            pADamages->SetAttributeUseFloat(str, pC->GetDamage());
            if (pC->isDamaged())
            {
                pACurBort->SetAttributeUseFloat("DamageRatio",
                                                1.0f - (static_cast<float>(GetBortIntactCannonsNum(bort)) +
                                                        static_cast<float>(GetBortDisabledCannonsNum(bort))) /
                                                           static_cast<float>(bort.aCannons.size()));
                // pACurBort->SetAttributeUseFloat("DamageRatio",
                //                                1.0f - static_cast<float>(GetBortIntactCannonsNum(i)) /
                //                                static_cast<float>(pBort
            }
        }
    }
}

// boal 08.08.06 method of recalculating guns on the ship -->
void AIShipCannonController::ResearchCannons()
{
    char str[512];

    ATTRIBUTES *pACharacter = GetAIShip()->GetACharacter();
    ATTRIBUTES *pABorts = pACharacter->FindAClass(pACharacter, "Ship.Cannons.Borts");
    Assert(pABorts);

    for (auto &aShipBort : aShipBorts)
    {
        AISHIP_BORT *pBort = &aShipBort;

        sprintf_s(str, "%s.damages", aShipBort.sName.c_str());
        ATTRIBUTES *pADamages = pABorts->FindAClass(pABorts, str);
        Assert(pADamages);
        ATTRIBUTES *pACurBort = pABorts->FindAClass(pABorts, aShipBort.sName.c_str());
        Assert(pACurBort);
        aShipBort.dwNumDamagedCannons = 0; // not used anywhere, maybe a rudiment?

        for (uint32_t j = 0; j < aShipBort.aCannons.size(); j++)
        {
            AICannon *pC = &aShipBort.aCannons[j];
            sprintf_s(str, "c%d", j);
            const float fDamage = pADamages->GetAttributeAsFloat(str, 0.0f);
            pC->SetDamage(fDamage);
            pADamages->SetAttributeUseFloat(str, pC->GetDamage());
            if (pC->isDamaged())
            {
                aShipBort.dwNumDamagedCannons++;
                pACurBort->SetAttributeUseFloat("DamageRatio",
                                                1.0f - static_cast<float>(GetBortIntactCannonsNum(aShipBort)) /
                                                                          static_cast<float>(aShipBort.aCannons.size()));
            }
        }
    }
}

// boal 08.08.06 method of recalculation of guns on the ship <--

void AIShipCannonController::SetBortRecharge(const std::string &board, float progress)
{
    for (auto &bort : aShipBorts)
        if (storm::iEquals(bort.sName, board))
            for (auto &cannon : bort.aCannons)
                cannon.SetRechargeProgress(progress);
}

void AIShipCannonController::Save(CSaveLoad *pSL)
{
    pSL->SaveDword(bReload);
    pSL->SaveDword(bNotEnoughBalls);
    pSL->SaveDword({}); // TODO: $core-state-legacy

    pSL->SaveDword(aShipBorts.size());
    for (auto &B : aShipBorts)
    {
        pSL->SaveString(B.sName);
        pSL->SaveFloat(B.fFireZone);
        pSL->SaveFloat(B.fFireAngMin);
        pSL->SaveFloat(B.fFireAngMax);
        pSL->SaveFloat(B.fFireDir);
        pSL->SaveFloat(B.fOurBortFireHeight);
        pSL->SaveFloat(B.fChargePercent);
        pSL->SaveFloat(B.fCosFireZone);

        pSL->SaveDword(B.dwNumDamagedCannons);
        pSL->SaveFloat(B.fSpeedV0);
        pSL->SaveFloat(B.fMaxFireDistance);
        pSL->SaveVector(B.vDirection);

        pSL->SaveDword(B.aCannons.size());
        for (auto &aCannon : B.aCannons) 
        {
            aCannon.Save(pSL);
        }
    }
}

void AIShipCannonController::Load(CSaveLoad *pSL)
{
    bReload = pSL->LoadDword() != 0;
    bNotEnoughBalls = pSL->LoadDword() != 0;
    pSL->LoadDword(); // TODO: $core-state-legacy

    const uint32_t dwNum = pSL->LoadCount();
    for (uint32_t i = 0; i < dwNum; i++)
    {
        aShipBorts.emplace_back();
        AISHIP_BORT &B = aShipBorts.back();

        B.sName = pSL->LoadString();
        B.fFireZone = pSL->LoadFloat();
        B.fFireAngMin = pSL->LoadFloat();
        B.fFireAngMax = pSL->LoadFloat();
        B.fFireDir = pSL->LoadFloat();
        B.fOurBortFireHeight = pSL->LoadFloat();
        B.fChargePercent = pSL->LoadFloat();
        B.fCosFireZone = pSL->LoadFloat();

        B.dwNumDamagedCannons = pSL->LoadDword();
        B.fSpeedV0 = pSL->LoadFloat();
        B.fMaxFireDistance = pSL->LoadFloat();
        B.vDirection = pSL->LoadVector();

        const uint32_t dwNumCannons = pSL->LoadCount();
        for (uint32_t j = 0; j < dwNumCannons; j++)
        {
            B.aCannons.emplace_back();
            B.aCannons.back().Load(pSL, GetAIShip(), GetAIShip()->GetShipEID(), B.sName, static_cast<int32_t>(j));
        }
    }
}

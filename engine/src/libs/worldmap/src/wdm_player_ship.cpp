//    Spirenkov Maxim, 2001
//    Sea Dogs II
//    WdmPlayerShip
//

#include "wdm_player_ship.h"

#include <algorithm>
#include <cmath>

#include "core.h"
#include "math_inlines.h"
#include "string_compare.hpp"

#include "shared/events.h"
#include "wdm_enemy_ship.h"
#include "wdm_islands.h"
#include "wdm_storm.h"
#include "world_map.h"

// Construction, destruction

namespace
{
bool GameDefinesControl(const char *name)
{
    USER_CONTROL control{};
    for (int32_t i = 0, n = core.Controls->GetControlsNum(); i < n; i++)
        if (core.Controls->GetControlDesc(i, control) && control.name && storm::iEquals(control.name, name))
            return true;
    return false;
}
} // namespace

const WdmPlayerShip::SailControls &WdmPlayerShip::ChooseSailControls()
{
    static const SailControls worldMapSet{{"WMapShipSailUp", "WMapShipSailUp1"},
                                          {"WMapShipSailDown", "WMapShipSailDown1"},
                                          {"WMapShipTurnLeft", "WMapShipTurnLeft1"},
                                          {"WMapShipTurnRight", "WMapShipTurnRight1"}};
    static const SailControls seaSet{
        {"Ship_SailUp", "Ship_SailUp1"}, {"Ship_SailDown", "Ship_SailDown1"},
        {"Ship_TurnLeft", "Ship_TurnLeft1"}, {"Ship_TurnRight", "Ship_TurnRight1"}};
    return GameDefinesControl(worldMapSet.up[0]) ? worldMapSet : seaSet;
}

WdmPlayerShip::WdmPlayerShip() : controls(ChooseSailControls()), hasStick(GameDefinesControl("StickX"))
{
    wdmObjects->playerShip = this;
    playerMaxSpeed = 1.0f;
    actionRadius = 16.0f;
    stormEventTime = 0.0f;
    goForward = false;

    drawCircle = true;
}

WdmPlayerShip::~WdmPlayerShip()
{
    wdmObjects->playerShip = nullptr;
}

void WdmPlayerShip::PushOutFromIsland()
{
    // If not in the island, then don't push out
    if (!wdmObjects->islands->CollisionTest(mtx, modelL05, modelW05, false))
    {
        return;
    }
    // spiral around the point
    auto ang = 0.0f, angStep = PI * 0.1f;
    const auto areaRad =
        0.1f * 0.707f *
        sqrtf(wdmObjects->worldSizeX * wdmObjects->worldSizeX + wdmObjects->worldSizeZ * wdmObjects->worldSizeZ);
    const auto x = storm::math::pos(mtx).x;
    const auto z = storm::math::pos(mtx).z;
    for (auto r = 0.0f; r < areaRad; r += modelRadius * 0.2f, ang += angStep)
    {
        if (ang > 2.0f * PI)
            ang -= 2.0f * PI;
        const auto _x = x + r * sinf(ang);
        const auto _z = z + r * cosf(ang);
        glm::mat4 m = storm::math::eulerMatrix(0.0f, ay, 0.0f, _x, 0.0f, _z);
        if (!wdmObjects->islands->CollisionTest(m, modelL05, modelW05, false))
        {
            Teleport(_x, _z, ay);
            return;
        }
    }
    // Didn't work out, try to randomly move
    for (int32_t i = 0; i < 256; i++)
    {
        const auto _x = x + areaRad * rand() * 1.0f / RAND_MAX;
        const auto _z = z + areaRad * rand() * 1.0f / RAND_MAX;
        glm::mat4 m = storm::math::eulerMatrix(0.0f, ay, 0.0f, _x, 0.0f, _z);
        if (!wdmObjects->islands->CollisionTest(m, modelL05, modelW05, false))
        {
            Teleport(_x, _z, ay);
            return;
        }
    }
}

void WdmPlayerShip::SetActionRadius(float radius)
{
    if (radius < 0.0f)
        radius = 0.0f;
    actionRadius = radius;
}

// Calculations
void WdmPlayerShip::Update(float dltTime)
{
    ApplyPlayerMaxSpeed();
    WdmShip::Update(dltTime);
    Move(dltTime);
    // Test getting into our encounter area
    if (stormEventTime > 0.0f)
        stormEventTime -= dltTime;
    if (wdmObjects->isPause)
        return;
    // Storm
    auto i = TestInStorm();
    if (i >= 0)
    {
        if (stormEventTime <= 0.0f)
        {
            stormEventTime = 0.5f;
            core.Event("WorldMap_PlayerInStorm", "fffl", storm::math::pos(mtx).x, storm::math::pos(mtx).z, ay, i);
        }
    }
    wdmObjects->playarInStorm = (i == -2);
    // The ships
    wdmObjects->enableSkipEnemy = false;
    for (i = 0; i < wdmObjects->ships.size(); i++)
    {
        // skip unnecessary
        auto *const es = static_cast<WdmEnemyShip *>(wdmObjects->ships[i]);
        if (static_cast<WdmShip *>(es) == this || !es->isLive || es->killMe)
        {
            if (wdmObjects->enemyShip == es)
            {
                es->isEntryPlayer = false;
                wdmObjects->enemyShip = nullptr;
            }
            continue;
        }
        // Distance to the ship
        const auto r = storm::math::lengthSquared(storm::math::pos(es->mtx) - storm::math::pos(mtx));
        // Determine the testing radius
        if (es->isEnemy)
        {
            if (r < actionRadius * actionRadius * 6.0f)
            {
                if (r < actionRadius * actionRadius)
                {
                    // Caught up
                    wdmObjects->ships[i]->isSelect = true;
                    if (es->attack)
                        es->attack->isSelect = true;
                    core.Event("WorldMap_ShipEncounter", "fffl", storm::math::pos(mtx).x, storm::math::pos(mtx).z, ay, i);
                }
                else
                {
                    if (!es->isEntryPlayer || (wdmObjects->enemyShip && !wdmObjects->enemyShip->isEnemy))
                    {
                        wdmObjects->enemyShip = es;
                        es->isEntryPlayer = true;
                    }
                    if (wdmObjects->enemyShip && r < actionRadius * actionRadius * 4.0f)
                    {
                        wdmObjects->enableSkipEnemy = static_cast<WdmEnemyShip *>(wdmObjects->ships[i])->canSkip;
                    }
                }
            }
            else
            {
                if (wdmObjects->enemyShip == es)
                {
                    es->isEntryPlayer = false;
                    wdmObjects->enemyShip = nullptr;
                    wdmObjects->enableSkipEnemy = false;
                }
            }
        }
        else
        {
            if (!wdmObjects->enemyShip || !wdmObjects->enemyShip->isEnemy)
            {
                if (r < actionRadius * actionRadius)
                {
                    if (wdmObjects->enemyShip != es)
                    {
                        es->isEntryPlayer = true;
                        wdmObjects->enemyShip = es;
                    }
                }
                else
                {
                    if (wdmObjects->enemyShip == es)
                    {
                        es->isEntryPlayer = false;
                        wdmObjects->enemyShip = nullptr;
                    }
                }
            }
        }
    }
    if (wdmObjects->wm && wdmObjects->wm->AttributesPointer)
    {
        wdmObjects->wm->AttributesPointer->SetAttributeUseFloat("playerShipX", storm::math::pos(mtx).x);
        wdmObjects->wm->AttributesPointer->SetAttributeUseFloat("playerShipZ", storm::math::pos(mtx).z);
        wdmObjects->wm->AttributesPointer->SetAttributeUseFloat("playerShipAY", ay);
    }

    const int32_t nOldIslandVal = wdmObjects->wm->AttributesPointer->GetAttributeAsDword("encounter_island", 0);
    const int32_t nOldEncounterType = wdmObjects->wm->AttributesPointer->GetAttributeAsDword("encounter_type", 0);
    // note hitting the island
    if (wdmObjects->curIsland)
    {
        wdmObjects->wm->AttributesPointer->SetAttributeUseDword("encounter_island", 1);
    }
    else
    {
        wdmObjects->wm->AttributesPointer->SetAttributeUseDword("encounter_island", 0);
    }
    // mark hitting the encounter
    if (wdmObjects->enemyShip)
    {
        switch (wdmObjects->enemyShip->shipType)
        {
        case wdmest_unknow:
            wdmObjects->wm->AttributesPointer->SetAttributeUseDword("encounter_type", WORLDMAP_ENCOUNTER_TYPE_UNKNOWN);
            break;
        case wdmest_merchant:
            wdmObjects->wm->AttributesPointer->SetAttributeUseDword("encounter_type", WORLDMAP_ENCOUNTER_TYPE_MERCHANT);
            break;
        case wdmest_warring:
            wdmObjects->wm->AttributesPointer->SetAttributeUseDword("encounter_type", WORLDMAP_ENCOUNTER_TYPE_WARRING);
            break;
        case wdmest_follow:
            wdmObjects->wm->AttributesPointer->SetAttributeUseDword("encounter_type", WORLDMAP_ENCOUNTER_TYPE_FOLLOW);
            break;
        default:
            wdmObjects->wm->AttributesPointer->SetAttributeUseDword("encounter_type", WORLDMAP_ENCOUNTER_TYPE_INVALID);
        }
    }
    else
    {
        // mark hitting the storm
        if (wdmObjects->playarInStorm)
        {
            wdmObjects->wm->AttributesPointer->SetAttributeUseDword("encounter_type", WORLDMAP_ENCOUNTER_TYPE_STORM);
        }
        else
        {
            wdmObjects->wm->AttributesPointer->SetAttributeUseDword("encounter_type", WORLDMAP_ENCOUNTER_TYPE_INVALID);
        }
    }
    if (nOldIslandVal != wdmObjects->wm->AttributesPointer->GetAttributeAsDword("encounter_island", 0) ||
        nOldEncounterType != wdmObjects->wm->AttributesPointer->GetAttributeAsDword("encounter_type", 0))
        core.Event("WM_UpdateCurrentAction");
}

void WdmPlayerShip::LRender(VRenderer *rs)
{
    WdmShip::LRender(rs);
    if (wdmObjects->isDebug)
    {
        glm::mat4 mtx = storm::math::eulerMatrix(glm::vec3(0.0f), storm::math::pos(mtx));
        wdmObjects->DrawCircle(mtx, actionRadius, 0x4f0000ff);
    }
}

bool WdmPlayerShip::ExitFromMap()
{
    // looking for selected
    int32_t found = -1;
    for (int32_t i = 0; i < wdmObjects->ships.size(); i++)
    {
        wdmObjects->ships[i]->isSelect = false;
        if (wdmObjects->ships[i] == this)
            continue;
        if (!wdmObjects->ships[i]->isLive)
            continue;
        if (wdmObjects->ships[i]->killMe)
            continue;
        if (wdmObjects->ships[i] == wdmObjects->enemyShip)
        {
            found = i;
            wdmObjects->ships[i]->isSelect = true;
            wdmObjects->enemyShip->isSelect = true;
        }
    }
    if (found < 0)
        return false;
    if (wdmObjects->enemyShip->attack)
        wdmObjects->enemyShip->attack->isSelect = true;
    core.Event("WorldMap_ShipEncounter", "fffl", storm::math::pos(mtx).x, storm::math::pos(mtx).z, ay, found);
    return true;
}

int32_t WdmPlayerShip::TestInStorm() const
{
    auto inStormZone = false;
    auto isTornado = false;
    for (int32_t i = 0; i < wdmObjects->storms.size(); i++)
    {
        if (wdmObjects->storms[i]->killMe)
            continue;
        if (wdmObjects->storms[i]->CheckIntersection(storm::math::pos(mtx).x, storm::math::pos(mtx).z, actionRadius))
        {
            wdmObjects->wm->AttributesPointer->SetAttribute("playerInStorm", "1");
            if (wdmObjects->storms[i]->isTornado)
            {
                wdmObjects->wm->AttributesPointer->SetAttribute("stormWhithTornado", "1");
            }
            else
            {
                wdmObjects->wm->AttributesPointer->SetAttribute("stormWhithTornado", "0");
            }
            wdmObjects->wm->AttributesPointer->SetAttribute("stormId", wdmObjects->storms[i]->GetId());
            return i;
        }
        float x, z;
        wdmObjects->storms[i]->GetPosition(x, z);
        const auto d = (storm::math::pos(mtx).x - x) * (storm::math::pos(mtx).x - x) + (storm::math::pos(mtx).z - z) * (storm::math::pos(mtx).z - z);
        if (d < wdmObjects->stormZone * wdmObjects->stormZone)
        {
            if (wdmObjects->storms[i]->IsActive())
            {
                inStormZone = true;
                if (wdmObjects->storms[i]->isTornado)
                {
                    isTornado = true;
                }
            }
        }
    }
    if (inStormZone)
    {
        wdmObjects->wm->AttributesPointer->SetAttribute("playerInStorm", "1");
        if (isTornado)
        {
            wdmObjects->wm->AttributesPointer->SetAttribute("stormWhithTornado", "1");
        }
        else
        {
            wdmObjects->wm->AttributesPointer->SetAttribute("stormWhithTornado", "0");
        }
        wdmObjects->wm->AttributesPointer->SetAttribute("stormId", "");
        return -2;
    }
    wdmObjects->wm->AttributesPointer->SetAttribute("playerInStorm", "0");
    wdmObjects->wm->AttributesPointer->SetAttribute("stormWhithTornado", "0");
    return -1;
}

// A game's speed bonus for the player's ship (kPlayerMaxSpeed): it raises both the top speed and how fast
// the ship gathers it.
void WdmPlayerShip::ApplyPlayerMaxSpeed()
{
    const auto *attributes = wdmObjects->wm ? wdmObjects->wm->AttributesPointer : nullptr;
    const float k = std::max(attributes ? attributes->GetAttributeAsFloat("kPlayerMaxSpeed", playerMaxSpeed)
                                        : playerMaxSpeed,
                             0.0f);
    if (k != playerMaxSpeed)
    {
        playerMaxSpeed = k;
        SetMaxSpeed(k);
    }
}

// A pad stick steers the ship to the stick's direction and raises the sails when pushed past half way.
bool WdmPlayerShip::SteerByStick(float dltTime)
{
    if (!hasStick)
        return false;
    CONTROL_STATE x, y;
    core.Controls->GetControlState("StickX", x);
    core.Controls->GetControlState("StickY", y);
    const float push = x.fValue * x.fValue + y.fValue * y.fValue;
    if (push <= 0.2f * 0.2f)
        return false;
    if (push > 0.5f * 0.5f)
        goForward = true;
    const auto wrap = [](float a) {
        if (a > PI)
            a -= 2.0f * PI;
        if (a < -PI)
            a += 2.0f * PI;
        return a;
    };
    const float turn = wrap(std::atan2(x.fValue, y.fValue) - wrap(ay));
    if (std::fabs(turn) >= 0.01f)
        turnspd += (turn > 0.0f ? 1.0f : -1.0f) * WDM_SHIP_INER_ST * WDM_SHIP_TSPEED * dltTime;
    return true;
}

// Move the ship
void WdmPlayerShip::Move(float dltTime)
{
    CONTROL_STATE cs;
    const auto pressed = [&cs](const char *const(&names)[2]) {
        for (const char *name : names)
        {
            core.Controls->GetControlState(name, cs);
            if (cs.state == CST_ACTIVE || cs.state == CST_ACTIVATED)
                return true;
        }
        return false;
    };
    // Back: from the frame it is pressed, as forward is (a touch push shorter than a frame is
    // activated in one frame and released in the next, android_held_controls.hpp)
    auto isBack = false;
    if (!SteerByStick(dltTime))
    {
        if (pressed(controls.up))
            goForward = true;
        isBack = pressed(controls.down);
        // Turns: as hard as the control is pulled (a key all the way, the touch helm by its
        // deflection, android_held_controls.hpp); the turn speed settles proportionally to it.
        const auto turn = [&cs](const char *const(&names)[2]) {
            float pull = 0.0f;
            for (const char *name : names)
            {
                core.Controls->GetControlState(name, cs);
                if (cs.state == CST_ACTIVE)
                    pull = std::max(pull, std::clamp(std::fabs(cs.fValue), 0.0f, 1.0f));
            }
            return pull;
        };
        turnspd -= WDM_SHIP_INER_ST * WDM_SHIP_TSPEED * dltTime * turn(controls.left);
        turnspd += WDM_SHIP_INER_ST * WDM_SHIP_TSPEED * dltTime * turn(controls.right);
    }
    const float accel = WDM_SHIP_INER_ST * WDM_SHIP_MAX_SPEED * dltTime * 0.5f * playerMaxSpeed;
    if (goForward)
        speed += accel;
    if (isBack)
    {
        goForward = false;
        speed -= accel;
        if (speed < 0.0f)
        {
            speed = 0.0f;
        }
    }
    core.Event("WM_Event_ChangePlayerSailState", "l", static_cast<int32_t>(goForward));
}

void WdmPlayerShip::Collide()
{
    goForward = false;
}

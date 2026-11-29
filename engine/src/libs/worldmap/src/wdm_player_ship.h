//    Spirenkov Maxim, 2001
//    Sea Dogs II
//    WdmPlayerShip
//

#pragma once

#include "wdm_ship.h"

class WdmPlayerShip : public WdmShip
{
    // Construction, destruction
  public:
    WdmPlayerShip();
    ~WdmPlayerShip() override;

    void PushOutFromIsland();

    void SetActionRadius(float radius);

    // Calculations
    void Update(float dltTime) override;
    void LRender(VRenderer *rs) override;

    // Check when exiting the map
    bool ExitFromMap();
    // Checking for a ship in a storm
    int32_t TestInStorm() const;

    float GetAy() const;

    bool canSkip;

  protected:
    // Move the ship
    virtual void Move(float dltTime);

    void Collide() override;

    // Encapsulation
  private:
    // The map's sail and helm controls: the WMapShip* set of the older games, or the sea set
    // (Ship_*) of a game whose scripts define no WMapShip* controls.
    struct SailControls
    {
        const char *up[2], *down[2], *left[2], *right[2];
    };
    static const SailControls &ChooseSailControls();
    void ApplyPlayerMaxSpeed();
    bool SteerByStick(float dltTime);

    // The ring of the area an encounter is met in (WMapDrawCircle held): it fades in and out at half its opacity a
    // second and, while a chaser is inside, turns red over a second and pulses between 0.3 and 1.
    void UpdateCircle(float dltTime);
    void DrawCircle(VRenderer *rs);
    float circleAlpha = 0.0f, circleRed = 0.0f;
    bool circleRising = true, chaserInside = false;
    int32_t circleTexture = -1;

    const SailControls &controls;
    bool hasStick;
    bool goForward;
    float actionRadius;
    float stormEventTime;
    float playerMaxSpeed;
};

inline float WdmPlayerShip::GetAy() const
{
    return ay;
}

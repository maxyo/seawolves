#pragma once

#include "storm_glm.h"

#include <cstdint>

class AIShip;
class ATTRIBUTES;

// The cannon target the player picks in the outside camera with CannonTargetSwitch: a ship, or one cannon of a fort.
// The volley of the outside camera goes at it while it lives.
class AITargetLock
{
  public:
    void Clear();
    // `toggle` (CannonTargetSwitch) lets a held lock go, or takes the target nearest the screen centre within 1200 m.
    // A target that died or left the sea is let go.
    void Update(AIShip *own, bool toggle);

    // The locked character (a ship's captain or a fort), nullptr when none.
    ATTRIBUTES *Character() const;
    // The locked ship, nullptr when none or the lock is on a fort.
    AIShip *Ship(const AIShip *own) const;
    // Fires every board of `own` that bears on the target; raises SHIP_FIRE_ACTION when one fired.
    bool Fire(AIShip *own) const;

  private:
    bool Resolve(const AIShip *own, AIShip *&ship, glm::vec3 &cannon) const;
    void TakeNearestToScreenCentre(AIShip *own);

    ATTRIBUTES *ship_ = nullptr; // the locked ship's character
    int32_t fort_ = -1;          // or the locked fort's index and its cannon
    uint32_t cannon_ = 0;
};

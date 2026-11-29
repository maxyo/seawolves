#pragma once

// The charge panel of scripts that describe one in BattleInterface.ammo (Caribbean Legend): a row of the four
// shot types, powder, weapons, planks and sailcloth and, in its middle, the main battery's cannon. The scripts'
// GetCurrentCharge answers which picture of its texture's grid each icon shows (-1: not shown); the counts and the
// key caps beside them are the scripts' own text fields. The cannons' charge ring around the cannon is the
// navigator's (BATTLE_NAVIGATOR), centred where the panel says.

#include "bi_defines.h"

#include <array>

class ATTRIBUTES;
class VDATA;

class BIAmmoPanel
{
  public:
    BIAmmoPanel(VRenderer *rs, ATTRIBUTES *ammo);
    ~BIAmmoPanel();
    BIAmmoPanel(const BIAmmoPanel &) = delete;
    BIAmmoPanel &operator=(const BIAmmoPanel &) = delete;

    // GetCurrentCharge's answer: one picture per icon in the order of the icons.
    void SetPictures(VDATA &answer);
    void Draw() const;

  private:
    struct Icon
    {
        int32_t texture = -1;
        POINT grid{1, 1};
        POINT pos{0, 0}; // centre
        POINT size{32, 32};
        int32_t picture = -1;
    };

    VRenderer *rs_;
    std::array<Icon, 9> icons_;
};

// Caribbean Legend's fight model: after a hit reaction a character takes no new one for 1.5 s (the reaction lock);
// a shot or a broken block stuns it for 1.5 s, and a stunned character takes no hit reaction at all. Characters
// whose scripts give them the grouped broken-block clips fight by that model; the others never consult this.
#pragma once

#include <algorithm>
#include <cstdint>

namespace storm::location
{

// The hits a character takes, numbered as Character::FightAction (and as Caribbean Legend numbers them).
enum class HitKind : int32_t
{
    attack = 8,
    feint = 9,
    parry = 10,
    round = 11,
    fire = 12,
    blockBreak = 15,
};

struct HitStun
{
    static constexpr float kTime = 1.5f;
    float lock = 0.0f; // after a hit reaction
    float stun = 0.0f; // after a shot or a broken block

    // Whether a hit of `kind` (a FightAction number) plays its reaction; starts the timer it sets. `blocking`: the
    // character stands in its block.
    bool Take(int32_t kind, bool blocking)
    {
        switch (static_cast<HitKind>(kind))
        {
        case HitKind::feint:
        case HitKind::parry:
            return true;
        case HitKind::fire:
            return Stun();
        case HitKind::blockBreak:
            return blocking ? Stun() : Lock();
        case HitKind::attack:
        case HitKind::round:
            return blocking || Lock();
        default:
            return Lock();
        }
    }

    void Update(float dt)
    {
        lock = std::max(lock - dt, 0.0f);
        stun = std::max(stun - dt, 0.0f);
    }

    // The stun icon's visibility over the bar: the running timer's share of its time.
    float Icon() const
    {
        return (stun > 0.0f ? stun : lock) / kTime;
    }

  private:
    bool Lock()
    {
        if (lock > 0.0f || stun > 0.0f)
            return false;
        lock = kTime;
        return true;
    }
    bool Stun()
    {
        if (stun > 0.0f)
            return false;
        stun = kTime;
        return true;
    }
};

} // namespace storm::location

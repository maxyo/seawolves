// The aiming of a firearm (Caribbean Legend): a held aim raises the gun, a shot is fired from the aim, a hit
// flinches it, letting go lowers it. The pure state machine; Character plays the clips it asks for.
#pragma once

#include <cstdint>
#include <string_view>

namespace storm::location
{

// Named as the scripts' GetAimingStep answers them.
enum class AimStep : uint8_t
{
    none,
    start,
    aiming,
    shot,
    hit,
    end,
};

constexpr std::string_view aimStepName(AimStep step)
{
    constexpr std::string_view names[] = {"none", "start", "aiming", "shot", "hit", "end"};
    return names[static_cast<size_t>(step)];
}

// The clip a transition plays. `hold`: the aim itself, standing or walking. `quickShot`: the aim was let go
// before the gun was up, so it fires from the hip instead.
enum class AimClip : uint8_t
{
    none,
    start,
    hold,
    shot,
    hit,
    end,
    quickShot,
};

// A hit flinches the aim at most this often (s).
inline constexpr float kAimHitCooldown = 1.5f;

class AimMachine
{
  public:
    AimStep step() const
    {
        return step_;
    }
    // The scripts' IsAimingMode: the gun is up.
    bool isAiming() const
    {
        return step_ == AimStep::aiming || step_ == AimStep::shot;
    }

    // The aim control this frame. `canStart`: the character may raise the gun now (a fight, a loaded gun, no other
    // clip, on its feet).
    AimClip input(bool held, bool shotPressed, bool canStart)
    {
        switch (step_)
        {
        case AimStep::none:
            if (held && canStart)
            {
                quickShot_ = false;
                step_ = AimStep::start;
                return AimClip::start;
            }
            break;
        case AimStep::start:
            if (!held)
                quickShot_ = true;
            break;
        case AimStep::aiming:
            if (shotPressed)
            {
                step_ = AimStep::shot;
                return AimClip::shot;
            }
            if (!held)
                return lower();
            break;
        case AimStep::hit:
            if (!held)
                released_ = true;
            break;
        case AimStep::shot:
        case AimStep::end:
            break;
        }
        return AimClip::none;
    }

    // The clip of the current step played to its end. `canAim`: the gun may stay up (loaded, still in a fight).
    AimClip clipEnded(bool canAim)
    {
        switch (step_)
        {
        case AimStep::start:
            if (quickShot_)
            {
                quickShot_ = false;
                step_ = AimStep::none;
                return AimClip::quickShot;
            }
            return raise();
        case AimStep::shot:
            return canAim ? raise() : lower();
        case AimStep::hit:
            if (released_)
            {
                released_ = false;
                return lower();
            }
            return raise();
        case AimStep::end:
            step_ = AimStep::none;
            return AimClip::none;
        case AimStep::aiming:
            return AimClip::hold; // a round of it: the aim goes on
        case AimStep::none:
            break;
        }
        return AimClip::none;
    }

    // Shot or struck while the gun is up: a flinch, unless one was less than kAimHitCooldown ago.
    AimClip struck()
    {
        if (step_ != AimStep::aiming || hitCooldown_ > 0.0f)
            return AimClip::none;
        hitCooldown_ = kAimHitCooldown;
        step_ = AimStep::hit;
        return AimClip::hit;
    }

    // Falling, or the fight ending: the gun goes down.
    AimClip interrupt()
    {
        return step_ == AimStep::aiming ? lower() : AimClip::none;
    }

    // Another action took over: no aim at all.
    void reset()
    {
        step_ = AimStep::none;
        quickShot_ = released_ = false;
    }

    void update(float dltTime)
    {
        if (hitCooldown_ > 0.0f)
            hitCooldown_ -= dltTime;
    }

  private:
    AimClip raise()
    {
        step_ = AimStep::aiming;
        return AimClip::hold;
    }
    AimClip lower()
    {
        step_ = AimStep::end;
        return AimClip::end;
    }

    AimStep step_ = AimStep::none;
    bool quickShot_ = false; // let go during the start
    bool released_ = false;  // let go during a flinch
    float hitCooldown_ = 0.0f;
};

} // namespace storm::location

// The fight's choices that do not depend on the engine's types: the strike a combat scheme asks for, the variants of a
// broken block and the order their clips play in. Shared by Player (keys), FightRules and Character.
#pragma once

#include <cstddef>
#include <cstdint>

namespace storm::location
{

// What one frame of attack keys asks for.
enum class Strike : uint8_t
{
    none,
    parry,
    force,
    fast,
    round,
    breakAttack,
};

// The classic scheme (the scripts' ChrAttackBase, ChrAltAttackBase, ChrAttackBreakBase and the modifier
// ChrAttackChoseBase; the controls of the other scheme answer to no key): a held key strikes, the modifier turns
// the attack into a parry and the alternative attack into a round one; break with the modifier is nothing.
constexpr Strike classicStrike(bool attack, bool altAttack, bool breakAttack, bool modifier)
{
    if (attack)
        return modifier ? Strike::parry : Strike::force;
    if (altAttack)
        return modifier ? Strike::round : Strike::fast;
    if (breakAttack && !modifier)
        return Strike::breakAttack;
    return Strike::none;
}

// The variants of a broken block, in the order of the scripts' actions blockbreak, blockbreak_back,
// blockbreak_bypass, blockbreak_fire (a1..a3 each).
enum class BlockBreak : uint8_t
{
    front,  // a break attack into the block
    back,   // any strike from outside the block's angle
    bypass, // a block bypass strike into the block
    fire,   // a shot into the block
};
inline constexpr size_t kBlockBreaks = 4;
inline constexpr size_t kBlockBreakClips = 3;

// A bag of clip indices played without repeats until all were played, then refilled.
struct ClipBag
{
    uint8_t left = 0; // bit i: clip i not yet played since the last refill

    // `count` clips (1..8), `roll` a random number; the index to play.
    int take(int count, uint32_t roll)
    {
        const uint8_t all = static_cast<uint8_t>((1u << count) - 1u);
        left &= all;
        if (left == 0)
            left = all;
        int remaining = 0;
        for (int i = 0; i < count; i++)
            remaining += (left >> i) & 1;
        int pick = static_cast<int>(roll % static_cast<uint32_t>(remaining));
        for (int i = 0; i < count; i++)
            if (((left >> i) & 1) && pick-- == 0)
            {
                left = static_cast<uint8_t>(left & ~(1u << i));
                return i;
            }
        return 0;
    }
};

} // namespace storm::location

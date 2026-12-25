#pragma once

#include <cstddef>
#include <vector>

// The storage of a processor's particles: a fixed number of slots, taken and given back in constant time.
template <class DATA> class ParticleSlots
{
    std::vector<DATA> slots_;
    std::vector<DATA *> free_;

  public:
    explicit ParticleSlots(size_t count) : slots_(count)
    {
        free_.reserve(count);
        for (size_t n = count; n > 0; n--)
            free_.push_back(&slots_[n - 1]);
    }

    // nullptr when every slot is taken
    DATA *Take()
    {
        if (free_.empty())
            return nullptr;
        auto *const slot = free_.back();
        free_.pop_back();
        return slot;
    }

    void Return(DATA *slot)
    {
        free_.push_back(slot);
    }
};

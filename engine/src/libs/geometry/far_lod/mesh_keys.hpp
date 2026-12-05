// Positions and edges of a model's triangles as hash keys, by the positions' exact bits: objects and clusters that
// meet share vertices or copies of them with the same coordinates.
#pragma once

#include "fnv_hash.hpp"

#include <storm_glm.h>

#include <cstdint>
#include <cstring>
#include <utility>

namespace storm::geometry
{

struct PositionKey
{
    uint32_t bits[3];
    bool operator==(const PositionKey &other) const
    {
        return std::memcmp(bits, other.bits, sizeof(bits)) == 0;
    }
};
struct PositionHash
{
    size_t operator()(const PositionKey &key) const
    {
        uint64_t h = storm::hash::kFnvOffset;
        for (const uint32_t b : key.bits)
            h = storm::hash::fnvRound(h, b);
        return h;
    }
};
inline PositionKey key(const glm::vec3 &p)
{
    PositionKey k;
    std::memcpy(k.bits, &p, sizeof(k.bits));
    return k;
}

// An edge by its corners' positions, the smaller first.
struct EdgeKey
{
    PositionKey a, b;
    bool operator==(const EdgeKey &other) const
    {
        return a == other.a && b == other.b;
    }
};
struct EdgeHash
{
    size_t operator()(const EdgeKey &e) const
    {
        return storm::hash::fnvRound(PositionHash()(e.a), PositionHash()(e.b));
    }
};
inline EdgeKey edgeKey(PositionKey a, PositionKey b)
{
    if (std::memcmp(a.bits, b.bits, sizeof(a.bits)) > 0)
        std::swap(a, b);
    return {a, b};
}

} // namespace storm::geometry

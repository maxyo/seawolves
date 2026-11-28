#pragma once

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <array>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace storm::location
{

// The props a location placed (object containers), as world-space collision triangles, and a character's vertical
// cylinder moved against them as Caribbean Legend's engine does: only the part of a prop between the feet (plus a
// step) and the head blocks, tested on the ground plane.
using PropTriangle = std::array<glm::vec3, 3>;

struct PropHit
{
    bool hit = false;
    float t = 1.0f;     // share of the move done at the contact
    glm::vec2 normal{}; // on the ground plane (x, z), away from the prop
};

class PropCollision
{
  public:
    // A prop part lower than this above the feet is stepped over (a plank, the floor under the prop).
    static constexpr float kStep = 0.025f;
    // The head clears a part this much below the cylinder's top.
    static constexpr float kHeadClearance = 0.005f;
    // A move stops this far before a contact, so the next frame starts outside it.
    static constexpr float kSkin = 0.001f;

    // One list of triangles per prop.
    void Build(const std::vector<std::vector<PropTriangle>> &props);
    bool Empty() const
    {
        return triangles_.empty();
    }
    size_t Triangles() const
    {
        return triangles_.size();
    }

    // The first contact of a cylinder (feet at the positions) moved from `from` to `to`. A prop the cylinder's axis
    // starts inside does not hold it.
    PropHit Sweep(const glm::vec3 &from, const glm::vec3 &to, float radius, float height) const;
    // Where the cylinder ends when it slides along what it meets; `hit` tells whether anything stopped it.
    glm::vec3 MoveAndSlide(const glm::vec3 &from, const glm::vec3 &to, float radius, float height, bool &hit) const;

  private:
    std::vector<PropTriangle> triangles_;
    std::vector<uint32_t> propOf_;
    std::unordered_map<uint64_t, std::vector<uint32_t>> cells_; // ground-plane cell -> triangles over it
};

} // namespace storm::location

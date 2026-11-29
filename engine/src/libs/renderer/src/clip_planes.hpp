#pragma once

// The user clip planes a caller gives in world coordinates (SetClipPlane), as the device needs them: the renderer
// draws relative to the camera (the world matrices carry minus the camera's position, the view no translation), so a
// plane goes to the device moved by the same offset, again whenever that offset changes. Free of the engine:
// tests/clip_planes runs it as it is.

#include <storm_glm.h>

#include <array>
#include <cstdint>

namespace storm::render
{
class ClipPlanes
{
  public:
    static constexpr uint32_t kCount = 6; // D3D9's user clip planes

    // A plane a x + b y + c z + d >= 0 of the world; false for an index the device has no plane for.
    bool Set(uint32_t index, const float *plane)
    {
        if (index >= kCount)
            return false;
        planes_[index] = glm::vec4(plane[0], plane[1], plane[2], plane[3]);
        set_ |= 1u << index;
        return true;
    }

    bool IsSet(uint32_t index) const
    {
        return index < kCount && (set_ >> index & 1u) != 0;
    }

    // The plane for points moved by `offset` (a world point p is drawn at p + offset).
    glm::vec4 Moved(uint32_t index, const glm::vec3 &offset) const
    {
        const glm::vec4 &plane = planes_[index];
        return {plane.x, plane.y, plane.z, plane.w - glm::dot(glm::vec3(plane), offset)};
    }

  private:
    std::array<glm::vec4, kCount> planes_{};
    uint32_t set_ = 0;
};
} // namespace storm::render

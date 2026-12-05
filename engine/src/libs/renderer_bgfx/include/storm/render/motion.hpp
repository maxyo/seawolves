// What the game's traversal tells the renderer about motion (game thread only), for the temporal anti-aliasing's
// motion vectors. Design: renderer_bgfx/fx/README.md, "Temporal anti-aliasing".
#pragma once

#include <storm_glm.h>

#include <array>
#include <cstdint>
#include <optional>

namespace storm::render
{

// The renderer's frame, counted by the frames it presents: what MotionHistory keeps a matrix with.
uint32_t MotionFrame();

// While one lives, the draws that follow had the world matrix `world` in the previous frame (the game's absolute world,
// in the D3DTS_WORLD layout, glm's storage read as D3D's): their motion vectors carry their own motion, not the
// camera's alone. Null: they did not move, or no previous frame is known (the draws are new); they are drawn with the
// camera's motion. Nested scopes restore the outer one.
class PreviousWorld
{
  public:
    explicit PreviousWorld(const glm::mat4 *world);
    ~PreviousWorld();
    PreviousWorld(const PreviousWorld &) = delete;
    PreviousWorld &operator=(const PreviousWorld &) = delete;

  private:
    std::optional<std::array<double, 16>> previous_; // the outer scope's
};

// A world matrix its owner (a model node, a ship's rigging) follows across frames: Track() at each draw gives the
// matrix of the frame before when the owner was drawn then with another one, else null. Both are the game's absolute
// world: the device's world matrix is camera-relative (Lighting::world_origin) and changes with every camera step, so
// a still owner is told by its own matrix, not by the draw's.
class MotionHistory
{
  public:
    const glm::mat4 *Track(const glm::mat4 &world)
    {
        const uint32_t frame = MotionFrame();
        if (frame != frame_)
        {
            previous_ = current_;
            previous_frame_ = frame_;
            frame_ = frame;
        }
        current_ = world;
        return previous_frame_ + 1 == frame && previous_ != world ? &previous_ : nullptr;
    }

  private:
    glm::mat4 current_{}, previous_{};
    uint32_t frame_ = UINT32_MAX, previous_frame_ = UINT32_MAX - 1;
};

} // namespace storm::render

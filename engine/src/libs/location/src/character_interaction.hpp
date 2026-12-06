// Caribbean Legend's interaction sessions on a character (MSG_CHARACTER_EX_MSG commands BeginInteractionSession,
// InteractionTransition, IsInteractionTransitionLocked, EndInteractionSession), its height lock (LockHeight,
// UnlockHeight) and the search of a free spot near a point (FindFreePositionNear). The dynamic objects' seat scripts
// put a character into a session while it sits, and hold its height on the seat. The position blends (BlendToPosition,
// BlendAnimationToPosition, PositionBlendState, CancelPositionBlend) carry it onto the seat and off it, and
// BlendNextAction sets the blend of the action that follows.
#pragma once

#include "storm_glm.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

namespace storm::location
{

// PositionBlendState's answers (Caribbean Legend's characters.c constants).
enum class BlendState : uint32_t
{
    unknown = 0,
    running = 1,
    completed = 2,
    cancelled = 3,
    superseded = 4,
};

struct BlendPose
{
    glm::vec3 position{};
    float yaw = 0.0f;
};

// A character carried from one pose to another along a smoothstep: over a time (Start), or over the normalized time of
// a clip between two points of it (StartAligned).
class PositionBlend
{
  public:
    // The blend's id (never 0), or 0 for a value not finite or a duration not above 0.
    uint32_t Start(const BlendPose &from, const BlendPose &to, float duration);
    // The blend's id, or 0 unless 0 <= alignStart < alignEnd <= 1 and all values are finite.
    uint32_t StartAligned(const BlendPose &from, const BlendPose &to, float alignStart, float alignEnd);
    [[nodiscard]] BlendState State(uint32_t id) const;
    // Id 0 cancels any running blend.
    void Cancel(uint32_t id);
    [[nodiscard]] bool Running() const;
    [[nodiscard]] bool Aligned() const;
    [[nodiscard]] uint32_t Id() const;
    // The timed blend after `seconds` more; at its end the target, and the blend is completed.
    BlendPose Advance(float seconds);
    // The aligned blend at the clip's normalized time `phase`; at 1 the target, and the blend is completed.
    BlendPose AlignTo(float phase);

  private:
    BlendPose Pose(float t) const;

    uint32_t id_ = 0;
    BlendState state_ = BlendState::unknown;
    bool aligned_ = false;
    BlendPose from_;
    BlendPose to_;
    float turn_ = 0.0f; // the shortest turn from from_.yaw to to_.yaw
    float duration_ = 0.0f;
    float elapsed_ = 0.0f;
    float alignStart_ = 0.0f;
    float alignEnd_ = 1.0f;
};

// BlendNextAction: the blend time of the next action change, and whether that action holds at its start until the
// running position blend ends.
struct NextActionBlend
{
    float seconds = 0.0f;
    bool holdUntilBlendEnd = false;
};

class InteractionState
{
  public:
    // A new session's token (never 0), or 0 while a session is active.
    uint32_t Begin();
    // Locks or unlocks the session's transition; false unless `token` is the active session's.
    bool Transition(uint32_t token, bool active);
    [[nodiscard]] bool TransitionLocked() const;
    // Ends the session; false unless `token` is the active session's.
    bool End(uint32_t token);
    [[nodiscard]] bool SessionActive() const;
    [[nodiscard]] bool IsSession(uint32_t token) const
    {
        return token != 0 && token == session_;
    }

    // Holds the character at `height` until unlocked: a new lock's token (never 0); 0 for a height not finite.
    uint32_t LockHeight(float height);
    // Lock 0 or the current lock's token unlocks; another token leaves the lock.
    void UnlockHeight(uint32_t token);
    [[nodiscard]] std::optional<float> HeldHeight() const;

    PositionBlend blend;
    // False for a time not finite or below 0.
    bool SetNextActionBlend(float seconds, bool holdUntilBlendEnd);
    // The blend for the action change now happening, once.
    std::optional<NextActionBlend> TakeNextActionBlend();
    // The blend whose end lets a held action play (0: none).
    uint32_t heldUntilBlend = 0;
    // The clip of an aligned blend, and whether it has played yet.
    std::string alignedClip;
    bool alignedClipSeen = false;

  private:
    std::optional<NextActionBlend> nextAction_;
    uint32_t sessionCounter_ = 0;
    uint32_t session_ = 0; // the active session's token, 0 without one
    bool transitionLocked_ = false;
    uint32_t heightCounter_ = 0;
    uint32_t heightLock_ = 0;
    float height_ = 0.0f;
};

// The first free spot around `center`: the centre itself, then rings 0.25 apart up to `radius`, each ring starting in
// the direction of `towards` (the character) and going round. `isFree` tests one spot and may move it onto the floor.
// Nothing when no spot is free or `radius` is not in [0, 3].
std::optional<glm::vec3> FindFreePositionNear(const glm::vec3 &center, float radius, const glm::vec3 &towards,
                                              const std::function<bool(glm::vec3 &)> &isFree);

} // namespace storm::location

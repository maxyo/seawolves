#include "character_interaction.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace storm::location
{

namespace
{
// Tokens are positive script ints, never 0 (0 is "no session" / "any lock" to the scripts).
uint32_t NextToken(uint32_t &counter)
{
    counter = (counter + 1) & 0x7fffffffu;
    if (counter == 0)
        counter = 1;
    return counter;
}
} // namespace

uint32_t InteractionState::Begin()
{
    if (session_ != 0)
        return 0;
    session_ = NextToken(sessionCounter_);
    transitionLocked_ = false;
    return session_;
}

bool InteractionState::Transition(uint32_t token, bool active)
{
    if (token == 0 || token != session_)
        return false;
    transitionLocked_ = active;
    return true;
}

bool InteractionState::TransitionLocked() const
{
    return session_ != 0 && transitionLocked_;
}

bool InteractionState::End(uint32_t token)
{
    if (token == 0 || token != session_)
        return false;
    session_ = 0;
    transitionLocked_ = false;
    return true;
}

bool InteractionState::SessionActive() const
{
    return session_ != 0;
}

uint32_t InteractionState::LockHeight(float height)
{
    if (!std::isfinite(height))
        return 0;
    heightLock_ = NextToken(heightCounter_);
    height_ = height;
    return heightLock_;
}

void InteractionState::UnlockHeight(uint32_t token)
{
    if (token == 0 || token == heightLock_)
        heightLock_ = 0;
}

std::optional<float> InteractionState::HeldHeight() const
{
    return heightLock_ != 0 ? std::optional(height_) : std::nullopt;
}

bool InteractionState::SetNextActionBlend(float seconds, bool holdUntilBlendEnd)
{
    if (!std::isfinite(seconds) || seconds < 0.0f)
        return false;
    nextAction_ = NextActionBlend{seconds, holdUntilBlendEnd};
    return true;
}

std::optional<NextActionBlend> InteractionState::TakeNextActionBlend()
{
    return std::exchange(nextAction_, std::nullopt);
}

namespace
{
bool Finite(const BlendPose &pose)
{
    return std::isfinite(pose.position.x) && std::isfinite(pose.position.y) && std::isfinite(pose.position.z) &&
           std::isfinite(pose.yaw);
}
} // namespace

uint32_t PositionBlend::Start(const BlendPose &from, const BlendPose &to, float duration)
{
    if (!Finite(from) || !Finite(to) || !std::isfinite(duration) || duration <= 0.0f)
        return 0;
    id_ = id_ % 0x7fffffffu + 1;
    state_ = BlendState::running;
    aligned_ = false;
    from_ = from;
    to_ = to;
    turn_ = std::remainder(to.yaw - from.yaw, 2.0f * std::numbers::pi_v<float>);
    duration_ = duration;
    elapsed_ = 0.0f;
    return id_;
}

uint32_t PositionBlend::StartAligned(const BlendPose &from, const BlendPose &to, float alignStart, float alignEnd)
{
    if (!std::isfinite(alignStart) || !std::isfinite(alignEnd) || alignStart < 0.0f || alignStart >= alignEnd ||
        alignEnd > 1.0f)
        return 0;
    // Caribbean Legend starts the aligned blend as a timed one of a placeholder second; the clip's time drives it.
    const uint32_t id = Start(from, to, 1.0f);
    if (id == 0)
        return 0;
    aligned_ = true;
    alignStart_ = alignStart;
    alignEnd_ = alignEnd;
    return id;
}

BlendState PositionBlend::State(uint32_t id) const
{
    if (id == 0 || id_ == 0)
        return BlendState::unknown;
    return id == id_ ? state_ : BlendState::superseded;
}

void PositionBlend::Cancel(uint32_t id)
{
    if (state_ == BlendState::running && (id == 0 || id == id_))
        state_ = BlendState::cancelled;
}

bool PositionBlend::Running() const
{
    return state_ == BlendState::running;
}

bool PositionBlend::Aligned() const
{
    return aligned_;
}

uint32_t PositionBlend::Id() const
{
    return id_;
}

BlendPose PositionBlend::Pose(float t) const
{
    const float s = t * t * (3.0f - 2.0f * t);
    return {from_.position + (to_.position - from_.position) * s, from_.yaw + turn_ * s};
}

BlendPose PositionBlend::Advance(float seconds)
{
    elapsed_ = std::min(elapsed_ + std::max(seconds, 0.0f), duration_);
    if (elapsed_ >= duration_)
    {
        state_ = BlendState::completed;
        return to_;
    }
    return Pose(elapsed_ / duration_);
}

BlendPose PositionBlend::AlignTo(float phase)
{
    if (phase >= 1.0f)
    {
        state_ = BlendState::completed;
        return to_;
    }
    return Pose(std::clamp((phase - alignStart_) / (alignEnd_ - alignStart_), 0.0f, 1.0f));
}

std::optional<glm::vec3> FindFreePositionNear(const glm::vec3 &center, float radius, const glm::vec3 &towards,
                                              const std::function<bool(glm::vec3 &)> &isFree)
{
    if (!std::isfinite(radius) || radius < 0.0f || radius > 3.0f)
        return std::nullopt;
    glm::vec3 spot = center;
    if (isFree(spot))
        return spot;
    constexpr float kRingStep = 0.25f;
    const float start = std::atan2(towards.x - center.x, towards.z - center.z);
    for (float ring = kRingStep; ring <= radius + 1e-4f; ring += kRingStep)
    {
        // About one sample per 0.25 of the ring's length, at least 8 (Caribbean Legend's 8*pi*r).
        const int samples = std::max(8, static_cast<int>(std::ceil(8.0f * std::numbers::pi_v<float> * ring)));
        for (int n = 0; n < samples; ++n)
        {
            const float angle = start + 2.0f * std::numbers::pi_v<float> * static_cast<float>(n) / samples;
            spot = center + glm::vec3(std::sin(angle) * ring, 0.0f, std::cos(angle) * ring);
            if (isFree(spot))
                return spot;
        }
    }
    return std::nullopt;
}

} // namespace storm::location

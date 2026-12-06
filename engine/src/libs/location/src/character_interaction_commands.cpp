// The character commands of Caribbean Legend's interaction sessions (character_interaction.hpp).
#include "character.h"
#include "land_protocol.hpp"
#include "location.h"

#include "animation.h"

#include "core.h"
#include "string_compare.hpp"
#include "v_s_stack.h"

#include <cmath>
#include <string_view>

namespace
{
// A spot's floor may be this far above or below it (Caribbean Legend's patch projection).
constexpr float kFloorTolerance = 0.25f;
} // namespace

bool Character::IsInInteractionSession() const
{
    return interaction_.SessionActive();
}

bool Character::StepInteraction(float dltTime)
{
    using storm::location::BlendState;
    auto &blend = interaction_.blend;
    MODEL *model = Model();
    Animation *animation = model ? model->GetAnimation() : nullptr;
    if (interaction_.heldUntilBlend != 0 && blend.State(interaction_.heldUntilBlend) != BlendState::running)
    {
        interaction_.heldUntilBlend = 0;
        if (animation)
            animation->Player(0).Play();
    }
    if (!blend.Running())
        return false;
    storm::location::BlendPose pose;
    if (!blend.Aligned())
        pose = blend.Advance(dltTime);
    else
    {
        // The clip drives the blend from the frame it plays (the priority action starts it in UpdateAnimation); any
        // other action before its end cancels the blend.
        ActionPlayer *player = animation ? &animation->Player(0) : nullptr;
        const char *playing = player ? player->GetAction() : nullptr;
        if (playing && storm::iEquals(playing, interaction_.alignedClip))
        {
            interaction_.alignedClipSeen = true;
            pose = blend.AlignTo(player->IsPlaying() ? player->GetPosition() : 1.0f);
        }
        else if (!interaction_.alignedClipSeen && priorityAction.name &&
                 storm::iEquals(priorityAction.name, interaction_.alignedClip))
            pose = blend.AlignTo(0.0f);
        else
        {
            blend.Cancel(blend.Id());
            return false;
        }
    }
    curPos = oldPos = pose.position;
    ay = nay = pose.yaw;
    vy = 0.0f;
    if (Location *location = GetLocation())
    {
        float floor;
        currentNode = location->GetPtcData().FindNode(curPos, floor);
    }
    return true;
}

// A blend carries the character: its own movement stops (Caribbean Legend resets the locomotion state).
void Character::StopForBlend()
{
    StartMove(storm::location::MoveIntent{});
    stride.reset();
}

bool Character::IsMovementStopped() const
{
    return !isMove && wantDir == storm::location::MoveDir::none &&
           stride.phase == storm::location::StridePhase::still && !interaction_.blend.Running();
}

std::optional<storm::location::NextActionBlend> Character::TakeNextActionBlend(const char *actionName)
{
    if (!actionName || !actionName[0])
        return std::nullopt;
    return interaction_.TakeNextActionBlend();
}

void Character::HoldActionUntilBlendEnd(Animation &animation)
{
    if (!interaction_.blend.Running())
        return;
    animation.Player(0).SetPosition(0.0f);
    animation.Player(0).Pause();
    interaction_.heldUntilBlend = interaction_.blend.Id();
}

std::optional<uint64_t> Character::zExMessageInteraction(const std::string &msg, MESSAGE &message)
{
    using storm::iEquals;
    // The commands that place the character need its model (Caribbean Legend refuses them without one).
    const bool hasModel = Model() != nullptr;
    if (iEquals(msg, "BeginInteractionSession"))
    {
        message.AttributePointer(); // the script's session record: the engine keeps nothing of it
        message.Long();             // whether it is the player's: nothing of the engine depends on it
        return hasModel ? interaction_.Begin() : 0;
    }
    if (iEquals(msg, "InteractionTransition"))
    {
        const auto token = static_cast<uint32_t>(message.Long());
        return interaction_.Transition(token, message.Long() != 0) ? 1 : 0;
    }
    if (iEquals(msg, "IsInteractionTransitionLocked"))
        return interaction_.TransitionLocked() ? 1 : 0;
    if (iEquals(msg, "EndInteractionSession"))
        return interaction_.End(static_cast<uint32_t>(message.Long())) ? 1 : 0;
    if (iEquals(msg, "GoToDirect"))
    {
        const auto token = static_cast<uint32_t>(message.Long());
        glm::vec3 to;
        to.x = message.Float();
        to.y = message.Float();
        to.z = message.Float();
        const float radius = message.Float();
        return hasModel && GoToDirect(token, to, radius) ? 1 : 0;
    }
    if (iEquals(msg, "GoToDirectState"))
        return static_cast<uint64_t>(DirectStepState(static_cast<uint32_t>(message.Long())));
    if (iEquals(msg, "LockHeight"))
    {
        const float height = message.Float();
        return hasModel ? interaction_.LockHeight(height) : 0;
    }
    if (iEquals(msg, "UnlockHeight"))
    {
        interaction_.UnlockHeight(static_cast<uint32_t>(message.Long()));
        return 1;
    }
    if (iEquals(msg, "FindFreePositionNear"))
    {
        glm::vec3 center;
        center.x = message.Float();
        center.y = message.Float();
        center.z = message.Float();
        const float searchRadius = message.Float();
        VDATA *outX = message.ScriptVariablePointer();
        VDATA *outY = message.ScriptVariablePointer();
        VDATA *outZ = message.ScriptVariablePointer();
        const bool ignoreCharacters = message.Long() != 0;
        Location *location = GetLocation();
        if (!hasModel || location == nullptr || !outX || !outY || !outZ)
            return 0;
        PtcData &patch = location->GetPtcData();
        // On the floor within the tolerance, the floor also under the character's half radius around the spot, and
        // (unless ignored) no other character there.
        const auto onFloor = [&](glm::vec3 &spot) {
            float floor;
            if (patch.FindNode(spot, floor) < 0 || std::fabs(floor - spot.y) > kFloorTolerance)
                return false;
            spot.y = floor;
            return true;
        };
        const float clearance = radius * 0.5f;
        const auto isFree = [&](glm::vec3 &spot) {
            if (!onFloor(spot))
                return false;
            for (const glm::vec3 offset : {glm::vec3(clearance, 0, 0), glm::vec3(-clearance, 0, 0),
                                           glm::vec3(0, 0, clearance), glm::vec3(0, 0, -clearance)})
            {
                glm::vec3 edge = spot + offset;
                if (!onFloor(edge))
                    return false;
            }
            return ignoreCharacters || location->supervisor.CheckPosition(spot.x, spot.y, spot.z, this);
        };
        const auto found = storm::location::FindFreePositionNear(center, searchRadius, curPos, isFree);
        if (!found)
            return 0;
        outX->Set(found->x);
        outY->Set(found->y);
        outZ->Set(found->z);
        return 1;
    }
    if (iEquals(msg, "BlendToPosition"))
    {
        storm::location::BlendPose to;
        to.position.x = message.Float();
        to.position.y = message.Float();
        to.position.z = message.Float();
        to.yaw = message.Float();
        const float duration = message.Float();
        if (!hasModel)
            return 0;
        const uint32_t id = interaction_.blend.Start({curPos, ay}, to, duration);
        if (id != 0)
            StopForBlend();
        return id;
    }
    if (iEquals(msg, "BlendAnimationToPosition"))
    {
        const std::string clip = message.String();
        storm::location::BlendPose to;
        to.position.x = message.Float();
        to.position.y = message.Float();
        to.position.z = message.Float();
        to.yaw = message.Float();
        const float blendIn = message.Float();
        const float alignStart = message.Float();
        const float alignEnd = message.Float();
        if (!hasModel || clip.empty() || !std::isfinite(blendIn) || blendIn < 0.0f)
            return 0;
        const uint32_t id = interaction_.blend.StartAligned({curPos, ay}, to, alignStart, alignEnd);
        if (id == 0)
            return 0;
        // The clip plays as a priority action: nothing of the character's own state machine replaces it before its end.
        if (!SetPriorityAction(clip.c_str()))
        {
            interaction_.blend.Cancel(id);
            return 0;
        }
        priorityAction.tblend = blendIn;
        interaction_.alignedClip = clip;
        interaction_.alignedClipSeen = false;
        StopForBlend();
        return id;
    }
    if (iEquals(msg, "PositionBlendState"))
        return static_cast<uint32_t>(interaction_.blend.State(static_cast<uint32_t>(message.Long())));
    if (iEquals(msg, "CancelPositionBlend"))
    {
        interaction_.blend.Cancel(static_cast<uint32_t>(message.Long()));
        return 1;
    }
    if (iEquals(msg, "BlendNextAction"))
    {
        const float seconds = message.Float();
        return interaction_.SetNextActionBlend(seconds, message.Long() != 0) ? 1 : 0;
    }
    if (iEquals(msg, "IsMovementStopped"))
        return IsMovementStopped() ? 1 : 0;
    return std::nullopt;
}

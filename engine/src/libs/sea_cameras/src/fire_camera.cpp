#include "fire_camera.h"

#include "math_inlines.h"
#include "shared/messages.h"
#include "string_compare.hpp"

#include <spdlog/spdlog.h>

namespace view = storm::sea_cameras;

bool FIRE_CAMERA::Init()
{
    renderer_ = static_cast<VRenderer *>(core.GetService("renderer"));
    return renderer_ != nullptr;
}

uint64_t FIRE_CAMERA::ProcessMessage(MESSAGE &message)
{
    switch (message.Long())
    {
    case MSG_FIRE_CAMERA_SET_AIM_PITCH:
        followAim_ = message.Long() != 0;
        aimAx_ = message.Float();
        return 1;
    case MSG_FIRE_CAMERA_SET_CAMERA_AY_LIMITS:
        minAy_ = message.Float();
        maxAy_ = message.Float();
        return 0;
    case MSG_FIRE_CAMERA_GET_CAMERA_POS_AND_ANG: {
        auto *pos = reinterpret_cast<glm::vec3 *>(message.Pointer());
        auto *ang = reinterpret_cast<glm::vec3 *>(message.Pointer());
        if (!pos || !ang || !placed_ || !FindShip())
            return 0;
        const glm::mat4 &ship = *GetAIObj()->GetMatrix();
        *pos = storm::math::transformPoint(ship, eye_);
        const glm::vec3 forward = storm::math::vz(ship);
        *ang = glm::vec3(ax_, atan2f(forward.x, forward.z) + ay_, 0.0f);
        return 0;
    }
    // The camera never follows a locked target by itself: the sea AI aims, the camera looks along.
    case MSG_FIRE_CAMERA_GET_TARGET_LOCK:
        return 0;
    case MSG_FIRE_CAMERA_GET_FOCUS_STATE:
        return isOn() && isActive() ? 1 : 0;
    case MSG_FIRE_CAMERA_SET_RETICLE:
        reticle_ = message.Long() != 0;
        reticlePoint_.x = message.Float();
        reticlePoint_.y = message.Float();
        reticlePoint_.z = message.Float();
        return 1;
    case MSG_FIRE_CAMERA_SET_TARGET:
        return 1;
    default:
        return 0;
    }
}

void FIRE_CAMERA::SetPlace(const std::string &locator, float shipAy, ATTRIBUTES *seaCameras)
{
    locator_ = locator;
    seaCameras_ = seaCameras;
    ay_ = view::WrapTurn(view::WrapAngle(shipAy));
    minAy_ = view::kDefaultMinAy;
    maxAy_ = view::kDefaultMaxAy;
    limitBypass_ = followSuspended_ = followAim_ = reticle_ = false;
    aimAx_ = 0.0f;
    placed_ = false;
}

// The locator's place on the ship.
bool FIRE_CAMERA::Place()
{
    MODEL *model = GetAIObj()->GetModel();
    for (uint32_t n = 0; NODE *node = model->GetNode(n); n++)
    {
        GEOS::INFO info;
        node->geo->GetInfo(info);
        for (int32_t i = 0; i < info.nlabels; i++)
        {
            GEOS::LABEL label;
            node->geo->GetLabel(i, label);
            if (!storm::iEquals(label.name, locator_))
                continue;
            glm::mat4 m;
            memcpy(storm::math::d3dMatrix(m), label.m, sizeof(m));
            eye_ = storm::math::pos(m);
            ax_ = 0.0f;
            placed_ = true;
            return true;
        }
    }
    spdlog::error("aiming camera: the ship of {} has no locator '{}'", to_string(pACharacter->GetAttribute("id")),
                  locator_);
    locator_.clear();
    return false;
}

bool FIRE_CAMERA::LocalAngles(const glm::vec3 &world, float &ay, float &ax) const
{
    glm::mat4 inv = *GetAIObj()->GetMatrix();
    storm::math::invertRigid(inv);
    const glm::vec3 l = storm::math::transformPoint(inv, world) - eye_;
    const float hz = sqrtf(l.x * l.x + l.z * l.z);
    if (hz <= 0.01f)
        return false;
    ay = atan2f(l.x, l.z);
    ax = -atan2f(l.y, hz);
    return true;
}

void FIRE_CAMERA::Execute(uint32_t delta)
{
    if (!isOn() || !isActive() || locator_.empty())
        return;
    // The character may have gone over to another ship, which has the locator at a place of its own.
    const entid_t model = GetEID();
    if (!FindShip())
        return;
    if (GetEID() != model)
        placed_ = false;
    if (!placed_ && !Place())
        return;

    ATTRIBUTES *a = AttributesPointer;
    const float seconds = std::max(static_cast<float>(delta) * 0.001f, 0.0f);
    SetPerspective(a->GetAttributeAsFloat("Perspective"));
    ATTRIBUTES *crosshair = seaCameras_ ? seaCameras_->GetAttributeClass("Crosshair") : nullptr;
    const bool spyglass = crosshair && crosshair->GetAttributeAsDword("TelescopeActive", 0) != 0;
    const float minAx = a->GetAttributeAsFloat("MinAngleX"), maxAx = a->GetAttributeAsFloat("MaxAngleX");

    CONTROL_STATE cs;
    if (!spyglass)
    {
        core.Controls->GetControlState("FireCamera_Turn_V", cs);
        if (std::abs(cs.fValue) > 1e-5f)
            followSuspended_ = false;
        core.Controls->GetControlState("FireCamera_Turn_H", cs);
        ay_ += 2.0f * a->GetAttributeAsFloat("SensivityAzimuthAngle") * cs.fValue *
               a->GetAttributeAsFloat("MouseSensitivity", 1.0f) * a->GetAttributeAsFloat("MouseSpeedAy", 1.0f);
        float aimAy, aimAx;
        if (reticle_ && !followAim_ && !followSuspended_ && LocalAngles(reticlePoint_, aimAy, aimAx))
            ax_ = std::clamp(view::FollowPitch(ax_, aimAx, GetPerspective(), seconds), minAx, maxAx);
    }
    else if (reticle_)
    {
        // the spyglass looks straight at the aim, wherever the limits are
        float aimAy, aimAx;
        if (LocalAngles(reticlePoint_, aimAy, aimAx))
        {
            ay_ = aimAy;
            ax_ = aimAx;
        }
        limitBypass_ = followSuspended_ = true;
    }
    ay_ = view::WrapTurn(ay_);
    if (!spyglass)
    {
        if (view::WithinAy(ay_, minAy_, maxAy_))
            limitBypass_ = false;
        if (!limitBypass_)
            ay_ = view::LimitAy(ay_, minAy_, maxAy_);
    }

    // The view's direction through the ship's rocking; RockingX of it reaches the elevation, RockingZ of the roll.
    const glm::mat4 &ship = *GetAIObj()->GetMatrix();
    glm::mat4 rotation = ship;
    rotation[3] = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
    const glm::vec3 local(sinf(ay_) * cosf(ax_), -sinf(ax_), cosf(ay_) * cosf(ax_));
    const glm::vec3 world = storm::math::transformPoint(rotation, local);
    const float worldAy = atan2f(world.x, world.z);
    const float worldAx = -atan2f(world.y, sqrtf(world.x * world.x + world.z * world.z));
    float ax;
    if (spyglass || followSuspended_)
        ax = worldAx;
    else if (!followAim_)
        ax = (1.0f - a->GetAttributeAsFloat("RockingX")) * (ax_ - worldAx) + worldAx;
    else
        ax = aimAx_;
    const glm::vec3 right = storm::math::vx(ship);
    const float roll = asinf(std::clamp(right.y, -1.0f, 1.0f)) * a->GetAttributeAsFloat("RockingZ");
    renderer_->SetCamera(storm::math::transformPoint(ship, eye_), glm::vec3(ax, worldAy, roll), GetPerspective());
}

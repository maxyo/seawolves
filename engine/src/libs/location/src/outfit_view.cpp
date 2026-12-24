// The camera of the outfit screen (MSG_CAMERA_OUTFIT_MODEL): the shown character turns while a key is held, and once
// the screen gives the camera control (its attribute cameraControl) the wheel brings the camera to the closer shot of
// the script (SkinsCamera.closeShot) and back, and the mouse swings it a little to either side.
#include "location_camera.h"

#include "character.h"
#include "core.h"
#include "math_inlines.h"
#include "shared/messages.h"
#include "v_data.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr float kTurnSpeed = 1.8f;     // radians per second
constexpr float kLongestFrame = 0.05f; // seconds: a slow frame does not spin it
constexpr float kSwing = 0.5236f;      // radians to either side
constexpr float kSwingPerPixel = 0.0006f;

CONTROL_STATE Control(const char *name)
{
    CONTROL_STATE state{};
    core.Controls->GetControlState(name, state);
    return state;
}

float Held(const char *control)
{
    const auto state = Control(control).state;
    return state == CST_ACTIVE || state == CST_ACTIVATED ? 1.0f : 0.0f;
}

// `path` in the script's object `name`.
const ATTRIBUTES *ScriptAttribute(const char *name, const char *path)
{
    auto *const object = static_cast<VDATA *>(core.GetScriptVariable(name));
    ATTRIBUTES *const attributes = object ? object->GetAClass() : nullptr;
    return attributes ? attributes->FindAClass(attributes, path) : nullptr;
}

std::optional<glm::vec3> Point(const char *path)
{
    const ATTRIBUTES *const point = ScriptAttribute("SkinsCamera", path);
    if (!point)
        return std::nullopt;
    return glm::vec3(point->GetAttributeAsFloat("x"), point->GetAttributeAsFloat("y"), point->GetAttributeAsFloat("z"));
}

float Yaw(const glm::mat4 &place)
{
    const glm::vec3 ahead = storm::math::vz(place);
    return std::atan2(ahead.x, ahead.z);
}

void SetYaw(glm::mat4 &place, float yaw)
{
    const glm::vec3 position = storm::math::pos(place);
    place = storm::math::eulerMatrix(0.0f, yaw, 0.0f, position.x, position.y, position.z);
}
} // namespace

bool LocationCamera::SetOutfitModel(entid_t shown)
{
    Entity *const entity = core.GetEntityPointer(shown);
    if (!entity)
        return false;
    // The next character stands as the player has turned the one before it.
    auto *const next = dynamic_cast<MODEL *>(entity);
    if (auto *const last = dynamic_cast<MODEL *>(core.GetEntityPointer(outfit_.model)); next && last)
        SetYaw(next->mtx, Yaw(last->mtx));
    outfit_.model = shown;
    return true;
}

void LocationCamera::ViewOutfit()
{
    Entity *const shown = core.GetEntityPointer(outfit_.model);
    if (!shown)
        return;
    const float seconds = std::min(core.GetRDeltaTime() * 0.001f, kLongestFrame);
    if (const float turn = (Held("XI_OutfitRotateRight") - Held("XI_OutfitRotateLeft")) * kTurnSpeed * seconds;
        turn != 0.0f)
    {
        if (auto *const model = dynamic_cast<MODEL *>(shown))
            SetYaw(model->mtx, Yaw(model->mtx) + turn);
        else if (auto *const hero = dynamic_cast<Character *>(shown))
            hero->Face(hero->GetAY() + turn);
    }

    const ATTRIBUTES *const control = ScriptAttribute("GameInterface", "cameraControl");
    if (!control || control->GetAttributeAsDword() == 0 || wmode != cwm_topos || !forcedPos)
        return;
    if (!outfit_.shot)
        outfit_.shot = {fromLook, pos};
    const bool nearer = Control("XI_CameraZoomIn").state == CST_ACTIVATED;
    const bool farther = Control("XI_CameraZoomOut").state == CST_ACTIVATED;
    if (nearer != farther)
        outfit_.close = nearer;
    outfit_.swing = std::clamp(outfit_.swing + Control("XI_CameraTurnH").fValue * kSwingPerPixel, -kSwing, kSwing);

    auto [from, to] = *outfit_.shot;
    if (outfit_.close)
        if (const auto position = Point("closeShot.position"), target = Point("closeShot.target"); position && target)
        {
            from = *position;
            to = *target;
        }
    const glm::vec3 arm = from - to;
    const float s = std::sin(outfit_.swing), c = std::cos(outfit_.swing);
    fromLook = to + glm::vec3(arm.x * c + arm.z * s, arm.y, arm.z * c - arm.x * s);
    pos = to;
}

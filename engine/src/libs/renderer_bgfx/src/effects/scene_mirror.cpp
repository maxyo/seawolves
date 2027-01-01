#include "scene_mirror.hpp"

#include "effects/effects.hpp"
#include "../shim/device.hpp"
#include "../shim/shim.hpp"
#include "storm/render/log.hpp"
#include "storm/render/mirror_camera.hpp"

#include <algorithm>

namespace storm::effects
{
std::optional<render::EffectsSeaMirror> SceneMirror::request(shim::Device &device, float level, float widen)
{
    const uint32_t frame = shim::Context::instance().submitted_frames();
    requested_ = frame;
    level_ = level;
    widen_ = widen;
    if (!ready(device))
        return std::nullopt;
    return frame_;
}

bool SceneMirror::ready(shim::Device &device)
{
    const uint32_t frame = shim::Context::instance().submitted_frames();
    if (opened_ == frame)
        return ready_;
    if (copy_.failed() || requested_ == UINT32_MAX || frame - requested_ > 1)
        return false;
    opened_ = frame;
    ready_ = open(device);
    return ready_;
}

bool SceneMirror::open(shim::Device &device)
{
    const shim::TexStore &scene = *device.back_color->store;
    const uint16_t width = static_cast<uint16_t>(std::max<uint32_t>(scene.width / 2, 1));
    const uint16_t height = static_cast<uint16_t>(std::max<uint32_t>(scene.height / 2, 1));
    if (!copy_.make(width, height))
    {
        render::Log().error("effects: the scene mirror's {}x{} target cannot be made: the water reflects the "
                            "reflection layers' mirror",
                            width, height);
        return false;
    }
    if (!copy_.open(device, "fx sea mirror", 0x00000000))
        return false;

    // The camera of the scene's draws (the device's world is camera-relative: Lighting::world_origin).
    const glm::mat4 sceneView = SceneMatrix(device.s.view.m);
    const glm::mat4 projection = SceneMatrix(device.s.proj.m);
    const glm::mat4 inverseView = glm::inverse(sceneView);
    device_level_ = level_ - Host::instance().lighting().world_origin().y;
    const render::MirrorCamera camera =
        render::MirrorOf(glm::vec3(inverseView[3]), glm::normalize(glm::vec3(inverseView[2])),
                         glm::normalize(glm::vec3(inverseView[1])), device_level_, projection, widen_);
    const glm::mat4 oblique = render::WaterNear(camera, camera.projection, device_level_);
    copy_.look(glm::dmat4(oblique) * glm::dmat4(camera.view), {0.0f, 0.0f});
    frame_.texture = copy_.colour().idx;
    frame_.depth = copy_.depth().idx;
    frame_.rows = render::ClipRows(oblique, camera.view); // its depth is the oblique projection's
    frame_.margin = camera.margin;
    return true;
}

void SceneMirror::shutdown()
{
    copy_.shutdown();
    requested_ = opened_ = UINT32_MAX;
    ready_ = false;
}

} // namespace storm::effects

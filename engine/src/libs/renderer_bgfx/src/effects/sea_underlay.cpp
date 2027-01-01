#include "sea_underlay.hpp"

#include "effects/effects.hpp"
#include "../shim/device.hpp"
#include "../shim/shim.hpp"
#include "storm/render/log.hpp"
#include "storm/render/mirror_camera.hpp"

#include <cmath>

namespace storm::effects
{
namespace
{
// The camera stands at least this far over the lid (metres): its near plane is laid on it.
constexpr float kAbove = 0.1f;
// The camera moved this far (metres) since the lid was laid: another place.
constexpr float kMoved = 2.0f;
} // namespace

void SeaUnderlay::request(const render::EffectsSeaFrame &frame)
{
    requested_ = shim::Context::instance().submitted_frames();
    laid_ = frame.lid;
    highest_ = frame.crest;
    eye_ = frame.camera;
    look_ = frame.look;
}

bool SeaUnderlay::wanted() const
{
    return requested_ != UINT32_MAX && shim::Context::instance().submitted_frames() - requested_ <= 1 &&
           !copy_.failed();
}

bool SeaUnderlay::ready(shim::Device &device, fx::PostChain &post, const Cover &cover)
{
    const uint32_t frame = shim::Context::instance().submitted_frames();
    if (opened_ == frame)
        return open_ && !finished_;
    if (!wanted())
        return false;
    opened_ = frame;
    finished_ = false;
    open_ = open(device, post, cover);
    return open_;
}

bool SeaUnderlay::finish(shim::Device &device, fx::PostChain &post, const Cover &cover)
{
    ready(device, post, cover);
    const bool holds = opened_ == shim::Context::instance().submitted_frames() && open_;
    finished_ = true;
    return holds;
}

bool SeaUnderlay::make(shim::Device &device)
{
    // Per pixel of the scene: the floor's pebbles seen through the edge are a few pixels each.
    const shim::TexStore &scene = *device.rt->store;
    if (copy_.make(static_cast<uint16_t>(scene.width), static_cast<uint16_t>(scene.height)))
        return true;
    render::Log().error("effects: the {}x{} target for the scene under the sea cannot be made: the water is blended "
                        "over the picture",
                        scene.width, scene.height);
    return false;
}

bool SeaUnderlay::open(shim::Device &device, fx::PostChain &post, const Cover &cover)
{
    const glm::mat4 view = SceneMatrix(device.s.view.m), projection = SceneMatrix(device.s.proj.m);
    if (!laid_)
        return false;
    const glm::vec3 origin = Host::instance().lighting().world_origin();
    const glm::mat4 camera = glm::inverse(view);
    const glm::vec3 eye = glm::vec3(camera[3]) + origin;
    lid_ = *laid_;
    const auto of_device = [&](const glm::vec4 &p) {
        return glm::vec4(glm::vec3(p), p.w + glm::dot(glm::vec3(p), origin));
    };
    crest_ = eye.y > highest_ + kAbove ? glm::vec4(0.0f, -1.0f, 0.0f, highest_) : lid_;
    device_lid_ = of_device(lid_);
    device_crest_ = of_device(crest_);
    if (glm::distance(eye, eye_) > kMoved ||
        glm::dot(glm::normalize(glm::vec3(camera[2])), look_) < std::cos(render::EffectsSeaFrame::kLidTurn) ||
        under(eye, -kAbove))
        return false;
    // The view that fills the depth the cover reads comes first: a view reads what the ones opened before it drew.
    const bool covered = cover.open();
    if (!make(device) || !copy_.open(device, "fx sea underlay", device.scene_clear_rgba))
        return false;
    // Everything over the lid is before the near plane. Where the view looks over it altogether, no water is seen
    // either: what the copies then hold does not matter.
    const glm::mat4 oblique = render::ObliqueNear(view, projection, device_lid_);
    copy_.look(glm::dmat4(oblique) * glm::dmat4(view), Host::instance().temporal().jitter(device));
    if (post.HasSmallSky())
    {
        device.schedule.read(copy_.view(), post.SmallSky().idx);
        post.Copy(copy_.view(), post.SmallSky());
    }
    if (covered)
        cover.lay(copy_.view(), {device_lid_, device_crest_});
    return true;
}

bool SeaUnderlay::device_under(const D3DMATRIX &w, const glm::vec3 &centre, const glm::vec3 &half) const
{
    const auto reaches = [&](const glm::vec4 &plane) {
        float over = glm::dot(glm::vec3(w.m[3][0], w.m[3][1], w.m[3][2]), glm::vec3(plane)) + plane.w;
        for (int axis = 0; axis < 3; ++axis)
        {
            const float lean = glm::dot(glm::vec3(w.m[axis][0], w.m[axis][1], w.m[axis][2]), glm::vec3(plane));
            over += lean * centre[axis] + std::fabs(lean) * half[axis];
        }
        return over >= 0.0f;
    };
    return reaches(device_lid_) && reaches(device_crest_);
}

bool SeaUnderlay::capture(shim::Device &device, fx::PostChain &post)
{
    if (!make(device))
        return false;
    shim::TexStore &scene = *device.rt->store;
    scene.sync();
    const bgfx::ViewId view =
        device.effects_target_view("fx sea scene", {copy_.colour().idx, copy_.depth().idx}, {scene.handle.idx});
    bgfx::setViewName(view, "fx sea scene");
    bgfx::setViewFrameBuffer(view, copy_.target());
    bgfx::setViewRect(view, 0, 0, copy_.width(), copy_.height());
    bgfx::setViewClear(view, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x00000000, 1.0f, 0); // nothing of it is loaded
    return post.Copy(view, scene.handle);
}

void SeaUnderlay::shutdown()
{
    copy_.shutdown();
    requested_ = opened_ = UINT32_MAX;
    open_ = finished_ = false;
}

} // namespace storm::effects

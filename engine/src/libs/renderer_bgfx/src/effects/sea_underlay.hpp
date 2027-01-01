// What the water look mixes with the water (Settings::sea_scene_colour): the scene behind the sea. Drawn on its own
// ahead of the scene from the scene's draws that reach under the waves, cut off over them, so the sea reads nothing
// the scene's pass is still drawing; copied from the scene where that cannot be (capture). Design:
// renderer_bgfx/README.md, "Under the sea".
#pragma once

#include "scene_copy.hpp"
#include "storm/render/effects.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>

namespace storm::fx
{
class PostChain;
}

namespace storm::effects
{

class SeaUnderlay
{
  public:
    // The sea is drawn into the scene this frame, under `frame`'s lid: this frame's and the next one's draws may go
    // into the underlay.
    void request(const render::EffectsSeaFrame &frame);
    // The sea asked for it in this frame or the last.
    bool wanted() const;
    // The lid's cover (Host::sea_underlay_cover): where something over the waves hides everything below, nothing is
    // drawn. `open` opens the view of the depth it is made from (false: no cover); `lay` draws it in the underlay's
    // view: outside one of `under`'s planes of the device's world.
    struct Cover
    {
        std::function<bool()> open;
        std::function<void(bgfx::ViewId view, const std::array<glm::vec4, 2> &under)> lay;
    };
    // Whether this frame's scene draws go in: its view is opened at the first such draw, over the sky (`post`'s small
    // one, else the scene's clear colour) and under `cover`. Not with the camera among the waves, or turned or moved
    // away from where the lid was laid: nothing can be cut off there.
    bool ready(shim::Device &device, fx::PostChain &post, const Cover &cover);
    // At a sea draw into the scene: whether the underlay holds what lies behind it. What is drawn after the first one
    // lies over the water: no later draw goes in.
    bool finish(shim::Device &device, fx::PostChain &post, const Cover &cover);
    // The scene's colour so far instead, read from its target: the scene's pass is cut (a store and a reload of every
    // sample on a tile GPU). False: no view or target.
    bool capture(shim::Device &device, fx::PostChain &post);

    const SceneCopy &copy() const
    {
        return copy_;
    }
    // Whether a sphere in the absolute world (a model node's bounds) reaches under the lid and the crests, or a box
    // under the world matrix `w` of the device's camera-relative one (a draw's vertices).
    bool under(const glm::vec3 &centre, float radius) const
    {
        return glm::dot(glm::vec4(centre, 1.0f), lid_) >= -radius &&
               glm::dot(glm::vec4(centre, 1.0f), crest_) >= -radius;
    }
    bool device_under(const D3DMATRIX &w, const glm::vec3 &centre, const glm::vec3 &half) const;

    void shutdown();

  private:
    bool make(shim::Device &device);
    bool open(shim::Device &device, fx::PostChain &post, const Cover &cover);

    uint32_t requested_ = UINT32_MAX; // the frame the sea last asked in
    uint32_t opened_ = UINT32_MAX;    // the frame ready() last answered for
    bool open_ = false;               // its view was opened in that frame
    bool finished_ = false;           // and the sea was drawn over it
    std::optional<glm::vec4> laid_;   // render::EffectsSeaFrame::lid, its camera and look
    glm::vec3 eye_{}, look_{};
    float highest_ = 0.0f; // render::EffectsSeaFrame::crest
    // The level plane of the highest crest in view, its side under it positive: seen from over it, nothing over it is
    // behind the water. The lid again with the eye under it.
    glm::vec4 crest_{}, device_crest_{};
    glm::vec4 lid_{}, device_lid_{};
    SceneCopy copy_;
};

} // namespace storm::effects

// The ground under the camera seen from above (Caribbean Legend's terrain blending, re-expressed for GLES 3.0): the
// objects whose material blends into the ground (render::EffectsSurfaceMaterial::terrain_blending) read the colour,
// roughness, normal and height of the ground they meet from this clip instead of searching the ground's triangles.
//
// The clip is a 3-layer RGBA8 2D array of kSize² texels over kSide metres around the camera and kRange metres of height
// from its base: layer 0 the ground's colour as drawn (light, gamma 2, times its stage 1) and roughness, layer 1 its
// normal's x, z and its height in 16 bits (0: no ground), layer 2 its occlusion. It is baked as a shadow volume
// (effects/shadow_casters.hpp) that takes the ground draws only (EffectsSurfaceMaterial::terrain_source; the blending
// objects are never ground), still geometry or not: the shim's caster entry offers every draw near the camera, seen by
// it or not, and those are drawn into it from above with fs_terrain_clip
// (a painted ground fs_terrain_clip_painted). Baked again only while an object that blends
// was drawn a frame ago and the camera has left the middle of the clip (a quarter of its side, or of its height range),
// in that frame's view of its own ahead of the scene. A device that cannot render into three RGBA8 array layers has no
// clip (said once): the objects keep their own feet.
#pragma once

#include "effects/painted_ground.hpp"
#include "effects/shadow_casters.hpp"

#include <bgfx/bgfx.h>

#include <storm_glm.h>

#include <array>
#include <cstdint>
#include <optional>

namespace storm::render
{
struct EffectsSurfaceMaterial;
}

namespace storm::effects
{

class TerrainClip
{
  public:
    static constexpr uint16_t kSize = 1024; // 4.7 cm a texel: the blended band is 20-45 cm high
    static constexpr float kSide = 48.0f;
    static constexpr float kRange = 64.0f; // heights over kRange metres, 1 mm a step
    static constexpr uint16_t kLayers = 3;

    // What the blending objects read (fs_ff_pbr.sc u_fxTerrain[0], [2]).
    struct Bound
    {
        bgfx::TextureHandle texture = BGFX_INVALID_HANDLE;
        float origin_x = 0.0f, origin_z = 0.0f; // the clip's smallest corner (absolute world)
        float base = 0.0f;                      // its lowest height (absolute world y)
        bool rows_against_z = false;            // the target's first row is the clip's largest z
    };

    // Main thread, at a blending object's draw: one is drawn (until the next prepare()).
    void want()
    {
        wanted_ = true;
    }
    // Main thread, once a frame when the shadow volumes are published (Lighting::shadow_volumes): bakes the clip around
    // `camera` (absolute world) when wanted and the camera left its middle.
    void prepare(shim::Device &device, ShadowCasters &volumes, const glm::vec3 &camera, uint32_t frame);
    // The clip of this frame (null: none yet, or the device has none).
    const Bound *bound() const
    {
        return baked_ ? &bound_ : nullptr;
    }
    // The bake volume's draw of a ground caster: binds its material and returns the program (invalid: not drawn).
    bgfx::ProgramHandle draw_ground(shim::Device &device, const ShadowCaster &caster);
    // The last bake: its frame and how many ground draws it took.
    uint32_t baked_frame() const
    {
        return baked_frame_;
    }
    uint32_t baked_draws() const
    {
        return baked_draws_;
    }

    void shutdown();

  private:
    bool create();

    bgfx::TextureHandle texture_ = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle depth_ = BGFX_INVALID_HANDLE;
    bgfx::FrameBufferHandle frame_buffer_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_clip_ = BGFX_INVALID_HANDLE, u_to_volume_ = BGFX_INVALID_HANDLE;
    std::array<float, 16> to_volume_{}; // the clip's projection undone: its clip space -> its volume space
    bgfx::UniformHandle s_tex0_ = BGFX_INVALID_HANDLE, s_mask_ = BGFX_INVALID_HANDLE,
                        s_layer_albedo_ = BGFX_INVALID_HANDLE, s_layer_material_ = BGFX_INVALID_HANDLE,
                        s_material_ = BGFX_INVALID_HANDLE, s_stage1_ = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle draw_painted(shim::Device &device, const ShadowCaster &caster);
    bgfx::UniformHandle u_painted_ = BGFX_INVALID_HANDLE;
    PaintedBinding painted_;
    bgfx::TextureHandle empty_layers_ = BGFX_INVALID_HANDLE;
    Bound bound_{};
    bool baked_ = false;
    bool unsupported_ = false;
    bool wanted_ = false;
    uint32_t prepared_frame_ = UINT32_MAX;
    uint32_t baked_frame_ = 0;
    uint32_t baked_draws_ = 0;
    uint32_t reported_bake_ = 0;              // the bake whose draws the log has said
    std::optional<ShadowCasters::Id> volume_; // this frame's bake
};

} // namespace storm::effects

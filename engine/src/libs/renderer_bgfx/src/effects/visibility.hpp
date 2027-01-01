// How open to the sky every point of the current location is (fx/visibility.hpp), on the GPU: the visibility volume
// of the place's probes (effects/place_bake.hpp) as an RG8 3D texture, R sky, G open; where the probes hold the
// occlusion lobes (fx/ao_volume.hpp) an RGBA8 one twice as high, the visibility in its lower slab and the four lobes
// above it (ff_volumes.sh ffAoVolume), so the AO volume takes no texture unit of its own. The bricks of the contact
// occlusion (fx/contact_occlusion.hpp) stand in rows above both, each cell's brick number in the two bytes its
// visibility leaves free (ffContact). Every lit and baked
// fixed-function draw binds it at fx::kVisibilityStage (ff_volumes.sh: ffVisibility); a draw before the volume is
// ready, or where there is none, binds a 1x1x1 open volume (sky 1, open 1) and u_fxVisibilityParams.x = 0.
#pragma once

#include "storm/fx/place_probes.hpp"

#include <bgfx/bgfx.h>

#include <array>

namespace storm::effects
{

class Visibility
{
  public:
    struct Bound
    {
        bgfx::TextureHandle texture = BGFX_INVALID_HANDLE;
        std::array<float, 16> world_to_uvw{}; // row-vector absolute world -> the visibility slab's texture coordinates
        float offset = 0.0f;                  // metres: the receivers read it this far off their surface
        float ao_cell = 0.0f;  // metres: the lobes' cell, by which the receivers read them off their surface (0: none)
        float slab_top = 1.0f; // the highest coordinate along y that reads the visibility alone
        std::array<float, 4> layout{};  // u_fxProbes: the texture's size in texels, the rows of one slab
        std::array<float, 3> contact{}; // u_fxContact: steps across a brick, one step in metres, the own plane's half
    };
    // Main thread: uploads `volume`. False when the texture cannot be created (nothing is bound then).
    bool set(const fx::PlaceProbes &probes, float offset);
    // The volume to bind, or null.
    const Bound *bound() const
    {
        return bgfx::isValid(bound_.texture) ? &bound_ : nullptr;
    }
    void reset();

  private:
    Bound bound_{};
};

} // namespace storm::effects

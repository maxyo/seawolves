// The glows of a frame's lamps that have a shining surface of their own (an emission map): that surface as the camera
// sees it, blurred. A copy of the lamp's draw paints into a tile of an atlas what of it shines and no pixel of the
// scene hides, two passes blur the tiles, a quad per lamp lays each over its place. Design: fx/README.md, "Lamp halos".
#pragma once

#include "storm/fx/halo_shape.hpp"

#include <bgfx/bgfx.h>

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace storm::fx
{

class SurfaceHalos
{
  public:
    ~SurfaceHalos();
    // Loads the programs within the frame's budget of program links; true once loaded.
    bool Prepare(int &budget);

    struct Lamp
    {
        HaloSurface surface;
        std::array<float, 16> clip{}; // its space to the scene target's clip space, row vectors
        // Of the glow's size (world units) at the clip w 1, in shares of half the picture (the projection's scales).
        std::array<float, 2> scale{};
        float size = 0.0f;
        float strength = 0.0f; // of the emission map
        std::array<float, 3> color{};
        float depth_scale = 0.0f; // the scene's depth is a - depth_scale / w
    };
    struct Scene
    {
        bgfx::TextureHandle depth = BGFX_INVALID_HANDLE;
        uint16_t width = 0, height = 0;
    };
    // The tile of a lamp about to be drawn; false: it is out of the picture, or the atlas is full (logged once).
    bool Place(const Lamp &lamp, const Scene &scene);
    // The target of the copies, for the view that runs over the finished scene's depth; it is cleared there.
    bgfx::FrameBufferHandle Atlas();
    // The copy of the draw whose lamp was placed last: its buffers (position, texture coordinates) are bound.
    void Copy(bgfx::ViewId view, bgfx::TextureHandle emission, uint32_t emission_flags, uint64_t primitive);

    bool Empty() const
    {
        return placed_.empty();
    }
    // The blur (two views from `view`, which moves on), then the glows into another view, a target of linear light.
    void Blur(bgfx::ViewId &view);
    void Draw(bgfx::ViewId view);
    void Forget(); // the frame's lamps
    void Shutdown();

    static constexpr uint16_t kAtlasWidth = 512, kAtlasHeight = 256;

  private:
    struct Placed
    {
        Lamp lamp;
        Scene scene;
        HaloRegion region;
        std::array<uint16_t, 4> tile; // x, y, width, height in the atlas, as gl_FragCoord counts
    };
    bool Quad(const glm::vec4 &clip, const glm::vec4 &coordinates);

    bgfx::ProgramHandle copy_ = BGFX_INVALID_HANDLE, blur_ = BGFX_INVALID_HANDLE, glow_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_clip_ = BGFX_INVALID_HANDLE, u_surface_ = BGFX_INVALID_HANDLE, u_blur_ = BGFX_INVALID_HANDLE,
                        s_emission_ = BGFX_INVALID_HANDLE, s_depth_ = BGFX_INVALID_HANDLE,
                        s_shining_ = BGFX_INVALID_HANDLE, s_blurred_ = BGFX_INVALID_HANDLE;
    std::array<bgfx::FrameBufferHandle, 3> atlas_{{BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE}};
    std::vector<Placed> placed_;
    uint16_t next_x_ = 0, row_y_ = 0, row_height_ = 0; // the tiles stand in rows, as they come
    uint32_t unbuffered_ = 0;
    bool full_logged_ = false;
};

} // namespace storm::fx

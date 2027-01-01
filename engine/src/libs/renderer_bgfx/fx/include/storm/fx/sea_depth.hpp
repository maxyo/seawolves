// The scene's view distance behind the legacy sea, for its soft edges (Settings::sea_soft_edges): the sea is
// depth-tested against the depth attachment, so it cannot sample it; Capture() packs the distance into an RGB8
// texture of the scene size (one texel per pixel, point-sampled) in a view of its own, before the sea draws.
// CaptureReflectionFace() packs a face of the sea's reflection cube's depth (the scene seen from the camera mirrored in
// the water) into the same face of a cube of its own, texel for texel: the water look tells there what the reflection
// shows (sky or an object) and how far behind the water an object stands.
#pragma once

#include <bgfx/bgfx.h>
#include <storm_glm.h>

#include <array>
#include <cstdint>

namespace storm::fx
{

class SeaDepth
{
  public:
    SeaDepth() = default;
    SeaDepth(const SeaDepth &) = delete;
    SeaDepth &operator=(const SeaDepth &) = delete;
    ~SeaDepth();

    // Programs for the settings switch (counts one against `budget` when it has to load).
    bool Prepare(int &budget);
    // `scene_depth`: the depth texture of the target the sea is drawn into (its resolve texture when multisampled).
    bool Capture(bgfx::ViewId view, bgfx::TextureHandle scene_depth, uint16_t width, uint16_t height, float near_plane,
                 float far_plane);
    // Capture returns false when no valid current capture could be submitted.
    // The packed distances of the last successful Capture(); its RGB decode to distance / far_plane.
    bgfx::TextureHandle Texture() const;
    // Draws the near plane into `view` wherever the surface `scene_depth` (`width` x `height`) holds, seen through
    // `clip` (world -> the backend's clip space), and its neighbours' lie on the outer side of one of `planes` (the
    // same world; inside: dot(plane, (p, 1)) >= 0): what is drawn after it under them is hidden there. Depth only.
    bool Cover(bgfx::ViewId view, bgfx::TextureHandle scene_depth, uint16_t width, uint16_t height,
               const glm::mat4 &clip, const std::array<glm::vec4, 2> &planes);
    // The reflection's cube of `side` texels a side; true when it was made anew (its faces then hold nothing until
    // ClearReflectionFace or a capture).
    bool PrepareReflection(uint16_t side);
    void ClearReflectionFace(bgfx::ViewId view, uint8_t face); // to the far plane: the sky
    // `face_depth`: the depth of the reflection cube's face `face` (0..5, D3D order) just drawn, `side` texels a side.
    bool CaptureReflectionFace(bgfx::ViewId view, bgfx::TextureHandle face_depth, uint16_t side, uint8_t face,
                               float near_plane, float far_plane);
    bgfx::TextureHandle Reflection() const; // the packed distances along each face's axis; RGB decode to / far_plane
    void Shutdown();

  private:
    bgfx::FrameBufferHandle target_ = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle program_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_depth_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_capture_ = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle cover_program_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_cover_ = BGFX_INVALID_HANDLE;
    uint16_t width_ = 0, height_ = 0;
    bgfx::TextureHandle reflection_ = BGFX_INVALID_HANDLE;
    std::array<bgfx::FrameBufferHandle, 6> reflection_faces_ = {{BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE,
                                                                 BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE,
                                                                 BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE}};
    uint16_t reflection_side_ = 0;
    void DestroyReflection();
};

} // namespace storm::fx

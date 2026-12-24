// The texture arrays of a layered material and of a painted ground (render::EffectsLayerSet; renderer_bgfx README,
// "Materials").
#pragma once

#include "storm/render/effects.hpp"
#include "texture/core/layer_array.hpp"

#include <bgfx/bgfx.h>

#include <atomic>
#include <memory>
#include <vector>

namespace storm::render
{

class EffectsLayerSet
{
  public:
    // The largest side of an array (CL's layers are 1024-4096; its 4096 maps are rma and normal maps of rock).
    static constexpr uint32_t kMaxSide = 2048;
    // Of a painted ground's: up to 16 slots and the roads, with alpha. At 2048 a jungle's two arrays would take 190 MB,
    // at 1024 up to 45; its tiles are 2 to 4 m wide.
    static constexpr uint32_t kMaxPaintedSide = 1024;

    // By kind the files of its layers; a kind without files is never asked for.
    using Files = std::array<std::vector<EffectsLayerFile>, kEffectsLayerKinds>;
    EffectsLayerSet(Files files, uint32_t skipped_levels);
    ~EffectsLayerSet();
    EffectsLayerSet(const EffectsLayerSet &) = delete;
    EffectsLayerSet &operator=(const EffectsLayerSet &) = delete;

    struct Array
    {
        bgfx::TextureHandle handle = BGFX_INVALID_HANDLE; // invalid until it is made
        std::vector<bool> present;                        // the layers it holds, one for each file
    };
    // The array of `kind` for a draw (game thread): asked for the first time, it is read from the disk cache or made
    // from the files on a texture worker, and drawn from the draw after it is there.
    const Array &array(EffectsLayerKind kind);

  private:
    struct Build;
    Files files_;
    uint32_t skipped_levels_;
    std::array<std::shared_ptr<Build>, kEffectsLayerKinds> builds_;
    std::array<Array, kEffectsLayerKinds> arrays_;
    std::array<bool, kEffectsLayerKinds> collected_{}; // the made array was taken into arrays_
};

} // namespace storm::render

namespace storm::effects
{
// Made on a worker: the array of these layer files at most `max_side` wide in `format` (missing or unreadable files
// absent, logged by path), from the cache directory when it holds it; written there when made.
struct LayerArrayResult
{
    texture::ArrayShape shape;
    std::vector<uint8_t> texels;
    std::vector<bool> present;
    bool cached = false;
};
// Arrays asked for and not yet drawable: being made on a worker (the scene reveal's product). A made array is drawn
// by the next draw that asks for it.
uint32_t LayerArraysPending();
LayerArrayResult MakeLayerArray(const std::vector<render::EffectsLayerFile> &files, render::EffectsLayerKind kind,
                                uint32_t max_side, texture::GpuFormat format);
} // namespace storm::effects

// bgfx render backend, the UI's only one: draws the UI inside a bgfx frame that someone else
// owns (the engine's frame owner; for the screens without the engine and for captures, their
// host), in the frame owner's UI view range, after the game picture and at native surface
// resolution.
//
// It is also the frame client: register it with storm::render::FrameOwner::AddClient and
// attach the host; it then lays out on OnSurfaceChanged, draws in OnUiRender and drops and
// re-creates its GPU objects on device loss.
//
// RmlUi layers (filters) render into frame buffers, one bgfx view per render-target switch;
// passes of different elements share views; shadows are drawn by a shader, without a layer.
// Effects that do not fit into the view range at all are not drawn and are logged as errors. An unchanged frame
// composites the UI layer the last drawn frame left (one draw), and a frame without a document
// submits nothing (a SetTarget frame buffer is only cleared).
#pragma once

#include "storm_ui/render_backend.h"

#include <storm/render/frame_owner.hpp>

#include <cstdint>
#include <memory>
#include <string>

namespace storm::ui
{

class Host;

struct BgfxBackendOptions
{
    // Supplies game pictures (.tx) as GPU textures. Without it (the screens without the engine)
    // pictures are unavailable: placeholders stay and one line is logged. The engine host and
    // the capture tool set it.
    storm::render::FrameOwner *owner = nullptr;
};

class BgfxBackend : public RenderBackend, public storm::render::FrameClient
{
  public:
    // bgfx must be initialised (FrameOwner::DeviceReady()); main thread only.
    static std::unique_ptr<BgfxBackend> Create(const BgfxBackendOptions &options, std::string *error = nullptr);

    // The host this backend draws: OnUiRender calls Host::Frame(), OnSurfaceChanged calls
    // Host::Resize(). Null detaches.
    virtual void AttachHost(Host *host) = 0;
    // Render target of the final UI image: a bgfx::FrameBufferHandle index, or 0xffff for the
    // surface back buffer (default). With a frame buffer, BeginFrame(true) clears it first.
    virtual void SetTarget(uint16_t frame_buffer) = 0;
    // bgfx view ids the backend may use. OnUiRender takes them from the FrameContext.
    virtual void SetViews(uint16_t first, uint16_t count) = 0;
    // Seconds until the host needs another frame after the last OnUiRender (0 while something
    // animates).
    virtual double NextFrameDelay() const = 0;
};

// One frame of a host that shows nothing but the interface: over a clear surface, presented. Seconds until the next.
double DrawAlone(BgfxBackend &backend, uint16_t width, uint16_t height);

} // namespace storm::ui

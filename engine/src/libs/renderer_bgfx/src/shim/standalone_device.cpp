#include "storm/render/standalone_device.hpp"

#include "backend_select.hpp"
#include "native_window.hpp"
#include "storm/render/log.hpp"
#include "storm/render/quiet_callback.hpp"

#include <stdexcept>
#include <string>

namespace storm::render
{
namespace
{
// A frame is presented as it is drawn: the next one can be long in coming.
constexpr uint32_t kReset = BGFX_RESET_VSYNC | BGFX_RESET_FLIP_AFTER_RENDER;

QuietCallback callback([](const char *file, uint16_t line, const char *message) {
    Log().critical("bgfx fatal {}:{}: {}", file, line, message);
    Log().flush();
});

bool Start(bgfx::RendererType::Enum type, SDL_Window *window, uint32_t width, uint32_t height)
{
    bgfx::Init init;
    init.type = type;
    if (!shim::native_handles(window, &init.swapChain.nwh, &init.swapChain.ndt))
        throw std::runtime_error("The window has no native handle");
    init.swapChain.width = width;
    init.swapChain.height = height;
    init.swapChain.formatDepthStencil = bgfx::TextureFormat::Count; // the interface has targets of its own
    init.reset = kReset;
    init.fallback = false;
    init.callback = &callback;
    bgfx::renderFrame(); // before init: no render thread, the frames are few
    return bgfx::init(init);
}
} // namespace

StandaloneDevice::StandaloneDevice(SDL_Window *window, uint32_t width, uint32_t height)
{
    const auto vulkan = shim::ProbeVulkan();
    const auto decision = shim::DecideBackend(Backend::Auto, vulkan, {}, HasOpenGlesBackend());
    if (decision.vulkan && Start(bgfx::RendererType::Vulkan, window, width, height))
        return;
    if (!HasOpenGlesBackend() || !Start(bgfx::RendererType::OpenGLES, window, width, height))
        throw std::runtime_error("No graphics device starts: " + decision.reason + "; Vulkan: " + vulkan.describe());
    if (decision.vulkan)
        Log().error("standalone window: Vulkan failed, OpenGL ES runs; {}", vulkan.describe());
}

StandaloneDevice::~StandaloneDevice()
{
    bgfx::shutdown();
}

void StandaloneDevice::Resize(uint32_t width, uint32_t height)
{
    bgfx::SwapChain chain;
    chain.width = width;
    chain.height = height;
    chain.formatDepthStencil = bgfx::TextureFormat::Count;
    bgfx::reset(kReset, &chain);
}
} // namespace storm::render

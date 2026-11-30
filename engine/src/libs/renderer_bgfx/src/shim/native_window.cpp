#include "native_window.hpp"

#include "storm/render/log.hpp"

#include <SDL2/SDL.h>
#include <SDL2/SDL_syswm.h>

#include <cstdint>

namespace storm::shim
{
bool native_handles(SDL_Window *window, void **nwh, void **ndt)
{
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (!SDL_GetWindowWMInfo(window, &info))
    {
        // On X, SDL's offscreen driver here means the display could not be opened when SDL started.
        const char *driver = SDL_GetCurrentVideoDriver();
        render::Log().error("SDL_GetWindowWMInfo failed on SDL's video driver {}: {}", driver ? driver : "(none)",
                            SDL_GetError());
        return false;
    }
    *ndt = nullptr;
#if defined(__ANDROID__)
    *nwh = info.info.android.window;
#elif defined(SDL_VIDEO_DRIVER_X11)
    *nwh = reinterpret_cast<void *>(static_cast<uintptr_t>(info.info.x11.window));
    *ndt = info.info.x11.display;
#elif defined(_WIN32)
    *nwh = info.info.win.window;
#else
    *nwh = nullptr;
#endif
    return *nwh != nullptr;
}
} // namespace storm::shim

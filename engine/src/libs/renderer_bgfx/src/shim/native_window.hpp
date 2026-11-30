#pragma once
// The window's native handles for bgfx, in a source of their own: on Windows SDL_syswm.h brings windows.h, whose types
// collide with the renderer's own (storm_render_types.h).

struct SDL_Window;

namespace storm::shim
{
// The window (nwh) and the display connection (ndt, X11 only) bgfx presents to; false, logged, when SDL has none.
bool native_handles(SDL_Window *window, void **nwh, void **ndt);
} // namespace storm::shim

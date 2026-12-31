#pragma once
// bgfx on a window that shows no game: the desktop's launcher. The game's own device is the frame owner's
// (frame_owner.hpp); a process has one or the other.

#include <cstdint>

struct SDL_Window;

namespace storm::render
{
class StandaloneDevice
{
  public:
    // On the backend the game would take by itself. Throws std::runtime_error when none starts.
    StandaloneDevice(SDL_Window *window, uint32_t width, uint32_t height);
    ~StandaloneDevice();
    StandaloneDevice(const StandaloneDevice &) = delete;
    StandaloneDevice &operator=(const StandaloneDevice &) = delete;

    void Resize(uint32_t width, uint32_t height);
};
} // namespace storm::render

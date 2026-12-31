#pragma once
// The mouse of a desktop window as the fingers the interface knows: the left button is one, a wheel step a short drag
// of another where the pointer is (lists scroll, nothing is tapped).

#include "storm_ui/ui.h"

#include <SDL2/SDL.h>

namespace storm::ui
{
enum class DoubleClick
{
    Twice, // two taps, as of a finger
    Once,  // one: the first has answered already, and what is under the pointer now may be something else
};

// Calls touch(phase, pointer, x, y, ms before now) in physical pixels, `scale` of them to one of the window's points;
// true for an event of the mouse.
template <typename Touch>
bool MouseAsFingers(const SDL_Event &event, float scale, DoubleClick double_click, Touch touch)
{
    switch (event.type)
    {
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:
        if (event.button.button == SDL_BUTTON_LEFT && (double_click == DoubleClick::Twice || event.button.clicks <= 1))
            touch(event.type == SDL_MOUSEBUTTONDOWN ? TouchPhase::Down : TouchPhase::Up, 0,
                  float(event.button.x) * scale, float(event.button.y) * scale, 0.0);
        return true;
    case SDL_MOUSEMOTION:
        if (event.motion.state & SDL_BUTTON_LMASK)
            touch(TouchPhase::Move, 0, float(event.motion.x) * scale, float(event.motion.y) * scale, 0.0);
        return true;
    case SDL_MOUSEWHEEL: {
        int px = 0, py = 0;
        SDL_GetMouseState(&px, &py);
        const float x = float(px) * scale, y = float(py) * scale;
        constexpr float kStepPx = 120.0f;
        const float dy = float(event.wheel.y) * kStepPx;
        touch(TouchPhase::Down, 1, x, y, 32.0);
        touch(TouchPhase::Move, 1, x, y + dy * 0.5f, 16.0);
        touch(TouchPhase::Move, 1, x, y + dy, 1.0);
        touch(TouchPhase::Up, 1, x, y + dy, 0.0);
        return true;
    }
    default:
        return false;
    }
}
} // namespace storm::ui

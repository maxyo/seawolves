// A deck location's rocking on its sea (location attribute "deckRocking.enabled"; sea README.md "A rocking deck"): the
// deck rides the plane of the water under it, as a hull does, slowly and within small limits.
#pragma once

#include "storm_glm.h"

#include <functional>

namespace storm::location
{
class DeckRocking
{
  public:
    // `seconds` on: `water` is the surface's height over still water at a point (x, z) of the location; without one the
    // deck comes to rest.
    void Update(float seconds, const std::function<float(float, float)> &water);
    // The deck's place on the sea: from the location's world, where the deck stands still, to the sea's.
    glm::mat4 Frame() const;

  private:
    // Critically damped, so the deck follows without swinging past; its acceleration has a limit.
    struct Spring
    {
        float value = 0.0f, speed = 0.0f;
        void Step(float target, float seconds, float max_acceleration);
    };
    Spring heave_, pitch_, roll_;
};
} // namespace storm::location

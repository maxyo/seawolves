// The view of the place's surroundings (the sea, the sky, the land behind) for what draws them: theirs differs from the
// scene's where the place itself moves on the sea (a rocking deck: storm::render::SetEnvironmentFrame), whose own
// models, characters and camera stay still in the scene's world.
#pragma once

#include "renderer.h"
#include "storm/render/effects.hpp"

#include <optional>

namespace storm::render
{
// The renderer's view is the surroundings' while this lives.
class EnvironmentView
{
  public:
    explicit EnvironmentView(VRenderer &renderer) : renderer_(renderer)
    {
        if (!EnvironmentMoves())
            return;
        scene_ = renderer_.GetView();
        renderer_.SetView(EnvironmentViewOf(*scene_));
    }
    ~EnvironmentView()
    {
        if (scene_)
            renderer_.SetView(*scene_);
    }
    EnvironmentView(const EnvironmentView &) = delete;
    EnvironmentView &operator=(const EnvironmentView &) = delete;

  private:
    VRenderer &renderer_;
    std::optional<glm::mat4> scene_;
};
} // namespace storm::render

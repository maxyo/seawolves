// The trees of one location or island (src/libs/foliage/README.md, "Drawing"). Game thread only.
#pragma once

#include <storm_glm.h>

#include <memory>
#include <span>
#include <string>
#include <string_view>

class VRenderer;

namespace storm::foliage
{

enum class Scene : uint8_t
{
    Land,       // a location: every tree
    Island,     // an island seen from the sea: the game's and the player's share of its trees
    Background, // the far trees around a location: an island's distances, share and look, impostors only
};

class PlaceDrawer
{
  public:
    // The trees of `models_folder` (a folder under resource\models, as the location or island names it) from its
    // <folder>/<last name>.foliage (Background: .background.foliage) and those of the models in `variants` from their
    // <folder>/<model>.variant.foliage; null when the game has none or the foliage is off (a broken file is logged).
    static std::unique_ptr<PlaceDrawer> Load(VRenderer &renderer, std::string_view models_folder, Scene scene,
                                             std::span<const std::string> variants = {});
    // Whether loading `model` of the folder brings trees of its own.
    static bool HasVariant(std::string_view models_folder, std::string_view model);
    ~PlaceDrawer();
    // Draws the trees in the current pass, moved by `offset` (an island's sinking with distance).
    void Draw(const glm::vec3 &offset);

    struct State;

  private:
    explicit PlaceDrawer(std::unique_ptr<State> state);
    std::unique_ptr<State> state_;
};

} // namespace storm::foliage

#pragma once

#include "message.h"
#include "storm_glm.h"

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <vector>

// Butterflies that circle a plant. The scripts name a plant by the entity of its model and give the point of its
// flower; the plant keeps its butterflies until the scripts take it back or its model is erased. They fly by day, those
// of a plant placed for the night at any hour, and are drawn near the camera only.
namespace storm::animals
{

inline constexpr int kButterfliesPerPlant = 3;
inline constexpr float kPlantVisibleDistance = 20.0f; // [m]
inline constexpr uint32_t kButterflyKinds = 16;       // tiles of the butterflies' texture

struct ButterflyPose
{
    glm::vec3 position;
    glm::vec3 direction; // of flight, a horizontal unit vector
    float wing;          // the wings' angle to the horizon, radians
    uint32_t kind;       // tile of the texture, 0 .. kButterflyKinds - 1
};

class PlantButterflies
{
  public:
    // A plant message begins with its name: "PlacePlant" (model, x, y, z, at night too), "RemovePlant" (model).
    // The answer to it (whether a plant was placed or taken away); none for a message about something else, its
    // read position untouched.
    std::optional<uint64_t> Receive(MESSAGE &message);

    [[nodiscard]] bool Empty() const
    {
        return plants_.empty();
    }
    // Plants whose model is gone go with it.
    void Forget(const std::function<bool(entid_t)> &exists);
    void Advance(float seconds);
    // The butterflies to draw for a camera there.
    [[nodiscard]] std::vector<ButterflyPose> Poses(const glm::vec3 &camera, bool day) const;

  private:
    struct Plant
    {
        glm::vec3 flower;
        bool atNight;
    };
    std::map<entid_t, Plant> plants_;
    float phase_ = 0.0f; // of the flight round the flower, radians
};

} // namespace storm::animals

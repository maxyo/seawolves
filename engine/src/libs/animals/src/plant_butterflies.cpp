#include "plant_butterflies.hpp"

#include <cmath>
#include <numbers>

namespace storm::animals
{
namespace
{
constexpr float kTurn = 2.0f * std::numbers::pi_v<float>;
constexpr float kFlightSpeed = 1.0f; // [rad/s]
constexpr float kReturnSpeed = 2.0f; // the middle butterfly flies the other way round, faster by this
constexpr float kRadius = 0.25f;     // [m] of the inner circle, each next one is wider and higher
constexpr float kRadiusStep = 0.09f;
constexpr float kHeight = 0.175f; // [m] above the flower
constexpr float kHeightStep = 0.07f;
constexpr float kSway = 0.09f;                          // [m] up and down, twice a round
constexpr float kFlapSpeed = 25.0f;                     // [rad/s]
constexpr float kFlapMiddle = 0.7f, kFlapSwing = 0.85f; // [rad]
constexpr uint32_t kStarts = 31;                        // plants begin their round at different points
constexpr uint32_t kKindStep = 5;                       // so that the butterflies of one plant differ
} // namespace

std::optional<uint64_t> PlantButterflies::Receive(MESSAGE &message)
{
    if (!message.GetFormat().starts_with('s'))
        return std::nullopt;
    const std::string &name = std::get<std::string>(message.ParamAt(0));
    if (name == "PlacePlant")
    {
        message.String();
        const entid_t model = message.EntityID();
        Plant plant;
        plant.flower.x = message.Float();
        plant.flower.y = message.Float();
        plant.flower.z = message.Float();
        plant.atNight = message.Long() != 0;
        plants_.insert_or_assign(model, plant);
        return 1;
    }
    if (name == "RemovePlant")
    {
        message.String();
        return plants_.erase(message.EntityID());
    }
    return std::nullopt;
}

void PlantButterflies::Forget(const std::function<bool(entid_t)> &exists)
{
    std::erase_if(plants_, [&](const auto &plant) { return !exists(plant.first); });
}

void PlantButterflies::Advance(float seconds)
{
    phase_ = std::fmod(phase_ + seconds * kFlightSpeed, kTurn);
}

std::vector<ButterflyPose> PlantButterflies::Poses(const glm::vec3 &camera, bool day) const
{
    std::vector<ButterflyPose> poses;
    for (const auto &[model, plant] : plants_)
    {
        const glm::vec3 away = camera - plant.flower;
        if ((!day && !plant.atNight) || glm::dot(away, away) > kPlantVisibleDistance * kPlantVisibleDistance)
            continue;
        const auto seed = static_cast<uint32_t>(model);
        for (int n = 0; n < kButterfliesPerPlant; ++n)
        {
            const bool back = n == 1;
            const auto order = static_cast<float>(n);
            const float angle = phase_ * (back ? -kReturnSpeed : 1.0f) + static_cast<float>(seed % kStarts) +
                                order * kTurn / kButterfliesPerPlant;
            const float radius = kRadius + order * kRadiusStep;
            const float x = std::cos(angle), z = std::sin(angle);
            const float height = kHeight + order * kHeightStep + std::sin(2.0f * angle) * kSway;
            poses.push_back({.position = plant.flower + glm::vec3(x * radius, height, z * radius),
                             .direction = back ? glm::vec3(z, 0.0f, -x) : glm::vec3(-z, 0.0f, x),
                             .wing = kFlapMiddle + kFlapSwing * std::sin(phase_ * kFlapSpeed + angle),
                             .kind = (seed + static_cast<uint32_t>(n) * kKindStep) % kButterflyKinds});
        }
    }
    return poses;
}

} // namespace storm::animals

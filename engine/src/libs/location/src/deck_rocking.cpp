#include "deck_rocking.hpp"

#include <algorithm>
#include <cmath>

namespace storm::location
{
namespace
{
// The deck's reach over the water: a grid of 3 x 3 points this far apart (metres), a ship's beam and length.
constexpr float kAcross = 5.0f, kAlong = 15.0f;
// The limits of the ride: metres, radians (3 and 5 degrees).
constexpr float kMaxHeave = 0.6f, kMaxPitch = 0.05236f, kMaxRoll = 0.08727f;
// The springs' frequency (1/s) and the limits of their accelerations (m/s2, rad/s2).
constexpr float kFrequency = 1.5f;
constexpr float kHeaveAcceleration = 1.0f, kPitchAcceleration = 0.08f, kRollAcceleration = 0.12f;
constexpr float kLongestFrame = 0.1f, kStep = 1.0f / 120.0f;
} // namespace

void DeckRocking::Spring::Step(float target, float seconds, float max_acceleration)
{
    const float pull = kFrequency * kFrequency * (target - value) - 2.0f * kFrequency * speed;
    speed += std::clamp(pull, -max_acceleration, max_acceleration) * seconds;
    value += speed * seconds;
}

void DeckRocking::Update(float seconds, const std::function<float(float, float)> &water)
{
    if (!(seconds > 0.0f))
        return;
    float heave = 0.0f, pitch = 0.0f, roll = 0.0f;
    if (water)
    {
        // The least squares' plane: on a grid centred on the origin its terms are independent.
        float sum = 0.0f, across = 0.0f, along = 0.0f;
        for (int i = -1; i <= 1; i++)
            for (int j = -1; j <= 1; j++)
            {
                const float height = water(static_cast<float>(i) * kAcross, static_cast<float>(j) * kAlong);
                sum += height;
                across += static_cast<float>(i) * height;
                along += static_cast<float>(j) * height;
            }
        heave = std::clamp(sum / 9.0f, -kMaxHeave, kMaxHeave);
        pitch = std::clamp(-std::atan(along / (6.0f * kAlong)), -kMaxPitch, kMaxPitch);
        roll = std::clamp(std::atan(across / (6.0f * kAcross)), -kMaxRoll, kMaxRoll);
    }
    seconds = std::min(seconds, kLongestFrame);
    const int steps = std::max(1, static_cast<int>(std::ceil(seconds / kStep)));
    const float step = seconds / static_cast<float>(steps);
    for (int i = 0; i < steps; i++)
    {
        heave_.Step(heave, step, kHeaveAcceleration);
        pitch_.Step(pitch, step, kPitchAcceleration);
        roll_.Step(roll, step, kRollAcceleration);
    }
}

glm::mat4 DeckRocking::Frame() const
{
    return storm::math::eulerMatrix({pitch_.value, 0.0f, roll_.value}, {0.0f, heave_.value, 0.0f});
}
} // namespace storm::location

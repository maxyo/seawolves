// The whitecaps of a game's FFT settings' sea (Caribbean Legend 2.0's technique and numbers, README.md).
#pragma once

#include "ocean_field.hpp"

#include <vector>

namespace storm::sea::ocean
{
// The foam made at each sample of cascade `main`: (1 - smoothstep(threshold, threshold + softness, J)) x strength,
// J the Jacobian determinant of the displaced surface there (the main cascade's displacement plus the next, finer
// cascade's taken at the same points, by central differences over the main cascade's samples), at least -0.25.
void WhitecapSource(const Field &field, size_t main, const Whitecaps &caps, std::vector<float> &out);

// The foam on the water after `dt` seconds: the old foam fades by e^(-decay dt); where foam is made, the rest fills
// towards the made amount x source (at most 1) by 1 - e^(-generation dt).
void AccumulateWhitecaps(const std::vector<float> &source, const Whitecaps &caps, double dt, std::vector<float> &foam);
} // namespace storm::sea::ocean

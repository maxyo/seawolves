// The whitecaps of a game's FFT settings' sea (Caribbean Legend 2.0's technique and numbers) and the breaking crests
// of its long waves (README.md).
#pragma once

#include "ocean_field.hpp"

#include <cstdint>
#include <vector>

namespace storm::sea::ocean
{
// The arrays the sources below work in, kept from frame to frame.
struct FoamWork
{
    std::vector<float> dx, dz;           // the displacement of every sample
    std::vector<float> fine_dx, fine_dz; // the finer cascade's at the samples' columns, by its own rows
    std::vector<int> cells;              // the finer cascade's cells the samples lie in along an axis, their
    std::vector<float> shares;           // places in them
    std::vector<uint8_t> rows;           // its rows that are read
    std::vector<float> sorted;
};

// The foam made at each sample of cascade `main`: (1 - smoothstep(threshold, threshold + softness, J)) x strength,
// J the Jacobian determinant of the displaced surface there (the main cascade's displacement plus the next, finer
// cascade's taken at the same points, by central differences over the main cascade's samples), at least -0.25.
void WhitecapSource(const Field &field, size_t main, const Whitecaps &caps, FoamWork &work, std::vector<float> &out);

// The share of the sea whitecaps cover at a wind of `wind_speed` m/s, as measured at sea (Monahan and O'Muircheartaigh
// 1980: 3.84e-6 U^3.41).
float WhitecapCover(float wind_speed);

// The foam made on the breaking crests of the long waves, which grow with the wind after the main cascade's waves
// stopped growing: per sample of cascade `coarse`, 1 at the `share` of its samples where its own surface is squeezed
// most (the lowest Jacobians), 0 beyond twice that share, smoothstep between.
void CrestSource(const Field &field, size_t coarse, float share, FoamWork &work, std::vector<float> &out);

// The share of a breaking crest the whitecaps' `foam` shows on, over all its samples: the mean of smoothstep(0,
// cutoff, foam) (fs_port_sea2.sc seaWhitecaps, per pixel).
float ShownOnCrests(const std::vector<float> &foam, float cutoff);

// The foam on the water after `dt` seconds: the old foam fades by e^(-decay dt); where foam is made, the rest fills
// towards the made amount x source (at most 1) by 1 - e^(-generation dt). Foam under what the texture's half floats
// hold is none.
void AccumulateWhitecaps(const std::vector<float> &source, const Whitecaps &caps, double dt, std::vector<float> &foam);

// None of the foam shows any more: all of it is 0.
bool FoamGone(const std::vector<float> &foam);
} // namespace storm::sea::ocean

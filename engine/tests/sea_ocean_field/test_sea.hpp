// A sea for the checks of the wave field and of its drawing (sea_ocean_field, the renderer's sea checks): invented FFT
// settings, three cascades as a "simulation" block would give them, under the weather's wind or with the height of
// script waves.
#pragma once

#include "ocean_field.hpp"
#include "ocean_spectrum.hpp"

namespace storm::sea::ocean::test
{
inline FftSea InventedFftSea()
{
    FftSea sea;
    sea.cascades = {
        {{800.0f, 0.2f, 1.5f, 6.0f, 1.0f}, {200.0f, 0.6f, 1.0f, 2.0f, 1.5f}, {40.0f, 1.0f, 0.8f, 1.0f, 2.0f}}};
    sea.wind_speed = 15.0f;
    return sea;
}

// The invented settings under a wind of `wind` m/s blowing along 0.7 radians.
inline SeaInput Wind(float wind)
{
    return {InventedFftSea(), {}, wind, 0.7f};
}

// The invented settings' height following the script waves `amp1`, `amp2` under the cap `cap` (the first wave's scale
// `scale1`), at a wind of `wind`.
inline SeaInput Script(float amp1, float amp2, float cap = 200.0f, float wind = 12.0f, float scale1 = 0.12f)
{
    SeaInput input{InventedFftSea(), {amp1, amp2, cap, scale1}, wind, 0.7f};
    input.fft.script_wave_heights = true;
    return input;
}

// `field` moved by the waves of `spectra` over the still level `mean_level`.
inline void SetSpectra(Field &field, std::vector<CascadeSpectrum> spectra, float mean_level)
{
    field.SetWaves(std::make_shared<const SeaWaves>(FoldSea({std::move(spectra), mean_level}, field.Layout())));
}

// A field of `count` cascades of `size` samples made from `input`.
inline Field Make(const SeaInput &input, int count, int size)
{
    Field field(SeaLayout(input, count, size));
    const SeaSpectra sea = BuildSea(input, field.Layout());
    SetSpectra(field, sea.spectra, sea.mean_level);
    return field;
}
} // namespace storm::sea::ocean::test

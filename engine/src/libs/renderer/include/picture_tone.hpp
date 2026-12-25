#pragma once

// A game's gamma, brightness and contrast, over the grade: light in stops, contrast about mid grey (an S-curve's
// exponent), then the output ramp gain * x^(1 / gamma) + offset, x and the result in 0..1.
struct PictureTone
{
    float exposure = 0.0f, contrast = 1.0f;
    float gamma = 1.0f, gain = 1.0f, offset = 0.0f;
    bool operator==(const PictureTone &) const = default;
};

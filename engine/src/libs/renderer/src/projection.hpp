#pragma once

// The scale terms of the game camera's projection (D3D _11 and _22) for its angle and the picture's shape. Free of
// the engine: tests/projection runs it as it is.

#include <cmath>

namespace storm::render
{
struct ProjectionScale
{
    float x = 1.0f, y = 1.0f; // _11, _22
};

// `fov`: the camera's angle in radians; `aspect`: the picture's height over its width. The legacy engine keeps `fov`
// as the horizontal angle on every shape. Caribbean Legend's keeps the vertical angle a 16:9 picture of `fov` has
// (_22 = 16/9 / tan(fov / 2)), so a wider phone sees more to the sides and a 4:3 picture less; the two agree at 16:9.
inline ProjectionScale ProjectionScaleFor(float fov, float aspect, bool keeps_vertical)
{
    const float inv_tan = 1.0f / std::tan(fov * 0.5f);
    if (keeps_vertical)
    {
        const float y = inv_tan * (16.0f / 9.0f);
        return {y * aspect, y};
    }
    return {inv_tan, inv_tan / aspect};
}
} // namespace storm::render

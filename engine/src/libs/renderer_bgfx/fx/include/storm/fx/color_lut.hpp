// Procedural colour grading: a small set of grading controls baked into a 3D
// look-up table on the CPU. No third-party LUT data is used anywhere.
#pragma once

#include "storm/fx/settings.hpp"
#include "storm/fx/sky_model.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace storm::fx
{

// Luma weights: Rec. 709 for linear colour, Rec. 601 for gamma-encoded colour.
inline constexpr glm::vec3 kLumaRec709{0.2126f, 0.7152f, 0.0722f};
inline constexpr glm::vec3 kLumaRec601{0.299f, 0.587f, 0.114f};

// All controls act on display-referred, gamma-encoded RGB in 0..1. The default
// value of every field is the identity.
struct ColorGrade
{
    float exposure = 0.0f;    // stops
    float temperature = 0.0f; // -1 cool .. +1 warm
    float tint = 0.0f;        // -1 green .. +1 magenta
    float contrast = 1.0f;    // S-curve exponent around mid grey; keeps black and white fixed
    float saturation = 1.0f;
    float vibrance = 0.0f;                      // extra saturation for weakly saturated colours only
    glm::vec3 shadow_tint{0.0f, 0.0f, 0.0f};    // added in the shadows
    glm::vec3 highlight_tint{0.0f, 0.0f, 0.0f}; // added in the highlights
    glm::vec3 lift{0.0f, 0.0f, 0.0f};
    glm::vec3 gamma{1.0f, 1.0f, 1.0f};
    glm::vec3 gain{1.0f, 1.0f, 1.0f};
    // The output ramp, last: ramp_gain * x^(1 / ramp_gamma) + ramp_offset.
    float ramp_gamma = 1.0f, ramp_gain = 1.0f, ramp_offset = 0.0f;

    static ColorGrade Preset(GradePreset preset);
    // Mood of a place and hour; see SceneGrade().
    enum class Mood
    {
        TropicalNoon, // the player's grade as it is
        Sunset,       // golden, warm highlights
        Night,        // cool moonlight, warm lamps
        Storm,        // cool grey-green
        Interior,     // taverns, cabins, caves: warm lamp light
    };
    static ColorGrade ForMood(Mood mood);
    // Component-wise interpolation, e.g. for weather transitions or grade_strength.
    static ColorGrade Lerp(const ColorGrade &a, const ColorGrade &b, float t);

    bool IsIdentity() const;
    bool operator==(const ColorGrade &) const = default;
    glm::vec3 Apply(glm::vec3 rgb) const;
};

// The player's grade: the preset at its strength, with the player's own warmth, saturation and tone.
ColorGrade PlayerGrade(const Settings &settings);

inline constexpr int kDefaultLutSize = 32;

// The grade for the current place and hour (Settings::scene_grading): a blend of the moods by the sky's night
// factor and sun height, the weather's overcast factor and `interior` (0 outdoors .. 1 inside a tavern, cabin
// or cave). Every input is continuous, so the result changes smoothly through dusk and weather fronts; pass
// it as PostChain::Frame::scene_grade every frame.
ColorGrade SceneGrade(const SkyState &sky, float overcast, float interior);

// A game's ACES camera (its data's camera of "type": "aces", Caribbean Legend's per period): the tone curve and grade
// of its own engine, on the scene's light after the exposure. White balance, contrast in ACEScc around mid grey, the
// colour filter, lift / gamma / gain and saturation in AP1, then the ACES 1 RRT and SDR ODT (Stephen Hill's fit).
// `by_luminance`: a camera whose data is made for a grade and tone curve on the luminance, which keep a colour's hue
// (contrast, tone curve and saturation there; AcesCameraTransform).
struct AcesCamera
{
    bool by_luminance = false;
    float contrast = 1.0f, saturation = 1.0f, temperature = 0.0f, tint = 0.0f;
    glm::vec3 color_filter{1.0f}, lift{0.0f}, gamma{1.0f}, gain{1.0f};
    bool operator==(const AcesCamera &) const = default;
};
// Linear Rec. 709 scene light in, linear Rec. 709 display value (0..1) out.
glm::vec3 AcesCameraTransform(glm::vec3 scene, const AcesCamera &camera);
// The table of an ACES camera is indexed by the log2 of the scene light between these (fs_fx_composite.sc FX_ACES).
inline constexpr float kAcesLutLog2Min = -12.0f;
inline constexpr float kAcesLutLog2Max = 4.0f;
glm::vec3 AcesLutLight(glm::vec3 coord);

// What the scene contributes to the table: an ACES camera's whole tone curve (indexed by the log of the scene light),
// or a grade of the display's values after our tone curve.
struct SceneLook
{
    ColorGrade grade{};
    std::optional<AcesCamera> aces;
    bool operator==(const SceneLook &) const = default;
};

// Largest output difference of the two looks over a set of probe colours (0..1).
float LookDifference(const SceneLook &a, const SceneLook &b);

// size^3 RGBA8 texels, red fastest, then green, then blue (the layout of a
// bgfx 3D texture with red on U, green on V, blue on W). Alpha is 255.
// `scene` is applied first (the place), then `grade` (the player's choice).
std::vector<uint8_t> BuildLutRgba8(const ColorGrade &grade, int size = kDefaultLutSize, const SceneLook &scene = {});
// The blue slices [first_blue, first_blue + blue_count) of the same table, written into `lut` (size^3 * 4 bytes,
// size 2..64): lets a caller spread a rebuild over several frames.
void BuildLutSlices(const ColorGrade &grade, int size, const SceneLook &scene, int first_blue, int blue_count,
                    uint8_t *lut);

// CPU reference of the shader's trilinear LUT fetch (tests and tools).
glm::vec3 SampleLut(const std::vector<uint8_t> &lut, int size, glm::vec3 rgb);

// ---- tone curve (mirrors shaders/include/fx_tonemap.sh) ----
// Scene values are display-linear (gamma 2.0 decoded). `ExpandLdr` gives the
// 0..1 legacy image some highlight headroom, `AgxCurve` is the tone curve (AgX on a grey value).
float ExpandLdr(float x);
float AgxCurve(float linear);
// Exposure that makes `AgxCurve(ExpandLdr(grey) * k)` return `grey` again for
// 18 % grey, so enabling the tone curve does not change the overall brightness.
float TonemapExposureBias();
// Whole LDR -> LDR transfer of the tone-map pass for a neutral value (0..1, gamma encoded).
float TonemapTransfer(float encoded, float exposure = 1.0f, float strength = 1.0f);

} // namespace storm::fx

#include "storm/fx/color_lut.hpp"

#include <algorithm>
#include <cmath>

namespace storm::fx
{
namespace
{
// Smooth contrast that keeps 0, 0.5 and 1 fixed (no clipping for k > 1).
float SCurve(float x, float k)
{
    x = glm::clamp(x, 0.0f, 1.0f);
    if (k == 1.0f)
        return x;
    const float a = std::pow(x, k);
    const float b = std::pow(1.0f - x, k);
    return a / std::max(a + b, 1e-12f);
}
} // namespace

ColorGrade PlayerGrade(const Settings &settings)
{
    ColorGrade grade = ColorGrade::Lerp(ColorGrade{}, ColorGrade::Preset(settings.grade),
                                        std::clamp(settings.grade_strength, 0.0f, 1.0f));
    grade.temperature += settings.grade_temperature;
    grade.saturation *= settings.grade_saturation;
    return grade;
}

ColorGrade ColorGrade::Preset(GradePreset preset)
{
    ColorGrade g;
    switch (preset)
    {
    case GradePreset::Caribbean:
        // Late-afternoon tropics: warm light, teal shadows, rich but not neon colours.
        g.temperature = 0.14f;
        g.tint = 0.01f;
        g.contrast = 1.10f;
        g.saturation = 1.14f;
        g.vibrance = 0.30f;
        g.shadow_tint = {-0.018f, 0.004f, 0.022f};
        g.highlight_tint = {0.022f, 0.008f, -0.024f};
        g.gain = {1.02f, 1.0f, 0.985f};
        break;
    case GradePreset::Overcast:
        // Grey Atlantic day: cool, flat, washed out.
        g.temperature = -0.12f;
        g.contrast = 0.93f;
        g.saturation = 0.70f;
        g.shadow_tint = {-0.006f, 0.0f, 0.012f};
        g.highlight_tint = {-0.010f, 0.0f, 0.008f};
        g.lift = {0.012f, 0.014f, 0.018f};
        g.gain = {0.955f, 0.965f, 0.975f};
        break;
    default:
        break;
    }
    return g;
}

ColorGrade ColorGrade::ForMood(Mood mood)
{
    ColorGrade g;
    switch (mood)
    {
    // The moods shift hue and warmth only, over the player's grade: contrast, saturation and exposure stay those
    // of the game (restrained look; the brightness of the original is kept).
    case Mood::TropicalNoon: // the player's grade as it is
        break;
    case Mood::Sunset:
        g.temperature = 0.12f;
        g.tint = 0.02f;
        g.shadow_tint = {0.004f, -0.004f, 0.012f};
        g.highlight_tint = {0.024f, 0.008f, -0.024f};
        break;
    case Mood::Night:
        g.temperature = -0.14f;
        g.lift = {0.002f, 0.004f, 0.010f};
        g.highlight_tint = {0.012f, 0.006f, -0.010f}; // lamps and windows stay warm
        break;
    case Mood::Storm:
        g.temperature = -0.08f;
        g.tint = -0.03f;
        break;
    case Mood::Interior:
        g.temperature = 0.08f;
        g.highlight_tint = {0.016f, 0.006f, -0.012f};
        break;
    }
    return g;
}

ColorGrade SceneGrade(const SkyState &sky, float overcast, float interior)
{
    const float night = glm::clamp(sky.night, 0.0f, 1.0f);
    // Golden hour: the sun within about 17 degrees of the horizon.
    const float low_sun = (1.0f - glm::clamp((sky.sun_dir[1] - 0.05f) / 0.25f, 0.0f, 1.0f)) * (1.0f - night);
    ColorGrade g = ColorGrade::ForMood(ColorGrade::Mood::TropicalNoon);
    g = ColorGrade::Lerp(g, ColorGrade::ForMood(ColorGrade::Mood::Sunset), low_sun);
    g = ColorGrade::Lerp(g, ColorGrade::ForMood(ColorGrade::Mood::Night), night);
    g = ColorGrade::Lerp(g, ColorGrade::ForMood(ColorGrade::Mood::Storm),
                         glm::clamp(overcast, 0.0f, 1.0f) * (1.0f - 0.5f * night));
    return ColorGrade::Lerp(g, ColorGrade::ForMood(ColorGrade::Mood::Interior), glm::clamp(interior, 0.0f, 1.0f));
}

// ---- ACES camera ----
// The Academy's ACES 1 colour spaces (AP0, AP1, D60) and the Rec. 709 / XYZ matrices; columns as in GLSL.
namespace aces
{
const glm::mat3 kSrgbToAp0{0.4397010f, 0.0897923f, 0.0175440f, 0.3829780f, 0.8134230f,
                           0.1115440f, 0.1773350f, 0.0967616f, 0.8707040f};
const glm::mat3 kAp0ToAp1{1.4514393161f,  -0.0765537734f, 0.0083161484f,  -0.2365107469f, 1.1762296998f,
                          -0.0060324498f, -0.2149285693f, -0.0996759264f, 0.9977163014f};
const glm::mat3 kAp1ToAp0{0.6954522414f, 0.0447945634f, -0.0055258826f, 0.1406786965f, 0.8596711185f,
                          0.0040252103f, 0.1638690622f, 0.0955343182f,  1.0015006723f};
const glm::mat3 kAp1ToXyz{0.6624541811f, 0.2722287168f, -0.0055746495f, 0.1340042065f, 0.6740817658f,
                          0.0040607335f, 0.1561876870f, 0.0536895174f,  1.0103391003f};
const glm::mat3 kD60ToD65{0.98722400f,  -0.00759836f, 0.00307257f, -0.00611327f, 1.00186000f,
                          -0.00509595f, 0.0159533f,   0.0053302f,  1.0816800f};
const glm::mat3 kXyzToSrgb{3.2409699419f,  -0.9692436363f, 0.0556300797f, -1.5373831776f, 1.8759675015f,
                           -0.2039769589f, -0.4986107603f, 0.0415550574f, 1.0569715142f};
const glm::mat3 kSrgbToXyz =
    glm::transpose(glm::mat3{0.4123907993f, 0.3575843394f, 0.1804807884f, 0.2126390059f, 0.7151686788f, 0.0721923154f,
                             0.0193308187f, 0.1191947798f, 0.9505321522f});
const glm::mat3 kBradford =
    glm::transpose(glm::mat3{0.8951f, 0.2664f, -0.1614f, -0.7502f, 1.7135f, 0.0367f, 0.0389f, -0.0685f, 1.0296f});
constexpr glm::vec3 kAp1Luma{0.272229f, 0.674082f, 0.0536895f};

float Luma(glm::vec3 c)
{
    return glm::dot(c, kAp1Luma);
}

// The white point moved along the daylight locus by `temperature` (x by -0.05 a unit) and off it by `tint`, adapted
// to D65 with Bradford.
glm::vec3 WhiteBalance(glm::vec3 c, float temperature, float tint)
{
    if (temperature == 0.0f && tint == 0.0f)
        return c;
    const auto locus = [](float x) { return -3.0f * x * x + 2.87f * x; };
    const float x = 0.3127f - temperature * 0.05f;
    const float y = 0.3290f + locus(x) - locus(0.3127f) + tint * 0.05f;
    const glm::vec3 white = kBradford * glm::vec3{x / y, 1.0f, (1.0f - x - y) / y};
    const glm::vec3 reference = kBradford * glm::vec3{0.3127f / 0.3290f, 1.0f, (1.0f - 0.3127f - 0.3290f) / 0.3290f};
    return glm::max(kXyzToSrgb * glm::inverse(kBradford) * ((kBradford * kSrgbToXyz * c) * reference / white),
                    glm::vec3(0.0f));
}

float CcEncode(float x)
{
    return (std::log2(x < 0x1p-15f ? 0x1p-16f + x * 0.5f : x) + 9.72f) / 17.52f;
}
float CcDecode(float x)
{
    const float linear = std::exp2(x * 17.52f - 9.72f);
    return std::max(x < (-15.0f + 9.72f) / 17.52f ? (linear - 0x1p-16f) * 2.0f : linear, 0.0f);
}
constexpr float kCcMidGrey = 0.4135884f; // ACEScc of 0.18

// The RRT's glow and red modifier on AP0, the fitted RRT + SDR ODT tone scale on AP1, the dim surround and the ODT's
// desaturation, to linear Rec. 709.
glm::vec3 SdrTransform(glm::vec3 ap0)
{
    ap0 = glm::clamp(ap0, 0.0f, 65504.0f);
    const float lo = std::min({ap0.r, ap0.g, ap0.b}), hi = std::max({ap0.r, ap0.g, ap0.b});
    const float saturation = (std::max(hi, 1e-10f) - std::max(lo, 1e-10f)) / std::max(hi, 1e-2f);
    const float chroma = std::sqrt(std::max(glm::dot(ap0, ap0) - ap0.r * ap0.g - ap0.g * ap0.b - ap0.b * ap0.r, 0.0f));
    const float yc = (ap0.r + ap0.g + ap0.b + 1.75f * chroma) / 3.0f;
    const float s = (saturation - 0.4f) / 0.2f;
    const float foot = std::max(1.0f - std::abs(s) * 0.5f, 0.0f);
    const float gain = 0.025f * (1.0f + (s > 0.0f ? 1.0f : s < 0.0f ? -1.0f : 0.0f) * (1.0f - foot * foot));
    const float glow = yc <= 2.0f / 3.0f * 0.08f ? gain : yc >= 2.0f * 0.08f ? 0.0f : gain * (0.08f / yc - 0.5f);
    ap0 *= 1.0f + glow;

    const float hue =
        hi == lo ? 0.0f : glm::degrees(std::atan2(std::sqrt(3.0f) * (ap0.g - ap0.b), 2.0f * ap0.r - ap0.g - ap0.b));
    const float window = glm::smoothstep(0.0f, 1.0f, 1.0f - std::abs(2.0f * hue / 135.0f));
    ap0.r += window * window * saturation * (0.03f - ap0.r) * (1.0f - 0.82f);

    glm::vec3 ap1 = glm::max(kAp0ToAp1 * ap0, 0.0f);
    ap1 = glm::mix(glm::vec3(Luma(ap1)), ap1, 0.96f);
    glm::vec3 mapped = (ap1 * (ap1 + 0.0245786f) - 0.000090537f) / (ap1 * (0.983729f * ap1 + 0.4329510f) + 0.238081f);
    const float luminance = glm::dot(mapped, glm::vec3{0.2722287168f, 0.6740817658f, 0.0536895174f});
    if (luminance <= 0.0f)
        return glm::vec3(0.0f);
    mapped *= std::pow(luminance, 0.9811f) / luminance;
    mapped = glm::mix(glm::vec3(Luma(mapped)), mapped, 0.93f);
    return glm::clamp(kXyzToSrgb * kD60ToD65 * kAp1ToXyz * mapped, 0.0f, 1.0f);
}
} // namespace aces

glm::vec3 AcesCameraTransform(glm::vec3 scene, const AcesCamera &camera)
{
    using namespace aces;
    const glm::vec3 color = WhiteBalance(glm::clamp(scene, 0.0f, 65504.0f), camera.temperature, camera.tint);
    glm::vec3 ap1 = glm::max(kAp0ToAp1 * kSrgbToAp0 * color, 0.0f);
    if (camera.contrast != 1.0f)
        for (int i = 0; i < 3; ++i)
            ap1[i] = CcDecode((CcEncode(ap1[i]) - kCcMidGrey) * camera.contrast + kCcMidGrey);
    ap1 *= kAp0ToAp1 * kSrgbToAp0 * camera.color_filter;
    const glm::vec3 lifted = glm::max(ap1 + camera.lift, 0.0f);
    for (int i = 0; i < 3; ++i)
        ap1[i] = lifted[i] > 0.0f
                     ? std::exp2(std::clamp(std::log2(lifted[i]) / std::max(camera.gamma[i], 0.1f), -100.0f, 16.0f)) *
                           camera.gain[i]
                     : 0.0f;
    ap1 = glm::max(glm::mix(glm::vec3(Luma(ap1)), ap1, camera.saturation), 0.0f);
    return SdrTransform(kAp1ToAp0 * ap1);
}

glm::vec3 AcesLutLight(glm::vec3 coord)
{
    return glm::exp2(kAcesLutLog2Min + coord * (kAcesLutLog2Max - kAcesLutLog2Min));
}

namespace
{
float SrgbEncode(float x)
{
    return x <= 0.0031308f ? 12.92f * x : 1.055f * std::pow(x, 1.0f / 2.4f) - 0.055f;
}
// A table texel of the scene's look at the table coordinate, before the player's grade: the ACES camera's output is
// linear and the display takes sRGB (the game's engine writes it into an sRGB target).
glm::vec3 LookAt(const SceneLook &look, glm::vec3 coord)
{
    if (!look.aces)
        return look.grade.Apply(coord);
    const glm::vec3 display = AcesCameraTransform(AcesLutLight(coord), *look.aces);
    return {SrgbEncode(display.r), SrgbEncode(display.g), SrgbEncode(display.b)};
}
} // namespace

ColorGrade ColorGrade::Lerp(const ColorGrade &a, const ColorGrade &b, float t)
{
    ColorGrade g;
    // glm::mix is exact at both ends, so a fully blended grade equals its target.
    g.exposure = glm::mix(a.exposure, b.exposure, t);
    g.temperature = glm::mix(a.temperature, b.temperature, t);
    g.tint = glm::mix(a.tint, b.tint, t);
    g.contrast = glm::mix(a.contrast, b.contrast, t);
    g.saturation = glm::mix(a.saturation, b.saturation, t);
    g.vibrance = glm::mix(a.vibrance, b.vibrance, t);
    g.shadow_tint = glm::mix(a.shadow_tint, b.shadow_tint, t);
    g.highlight_tint = glm::mix(a.highlight_tint, b.highlight_tint, t);
    g.lift = glm::mix(a.lift, b.lift, t);
    g.gamma = glm::mix(a.gamma, b.gamma, t);
    g.gain = glm::mix(a.gain, b.gain, t);
    return g;
}

bool ColorGrade::IsIdentity() const
{
    const ColorGrade identity;
    return exposure == identity.exposure && temperature == identity.temperature && tint == identity.tint &&
           contrast == identity.contrast && saturation == identity.saturation && vibrance == identity.vibrance &&
           shadow_tint == identity.shadow_tint && highlight_tint == identity.highlight_tint && lift == identity.lift &&
           gamma == identity.gamma && gain == identity.gain;
}

glm::vec3 ColorGrade::Apply(glm::vec3 c) const
{
    if (IsIdentity())
        return c;

    // White balance and exposure act on light, i.e. in linear space.
    if (exposure != 0.0f || temperature != 0.0f || tint != 0.0f)
    {
        const float k = std::exp2(exposure);
        const glm::vec3 wb{k * (1.0f + 0.30f * temperature + 0.10f * tint), k * (1.0f - 0.10f * tint),
                           k * (1.0f - 0.30f * temperature + 0.10f * tint)};
        // Keep luminance: a warmer image must not also become brighter.
        const float norm = 1.0f / glm::dot(wb / k, kLumaRec709);
        const glm::vec3 linear = glm::pow(glm::clamp(c, 0.0f, 1.0f), glm::vec3{2.2f}) * wb * norm;
        c = glm::pow(glm::max(linear, 0.0f), glm::vec3{1.0f / 2.2f});
        // Compress instead of clipping so bright colours keep their hue.
        const float peak = std::max({c.r, c.g, c.b});
        if (peak > 1.0f)
        {
            const float luma = std::min(glm::dot(c, kLumaRec709), 1.0f);
            const float t = (1.0f - luma) / std::max(peak - luma, 1e-6f);
            c = luma + (c - luma) * t;
        }
    }

    c = {SCurve(c.r, contrast), SCurve(c.g, contrast), SCurve(c.b, contrast)};

    const float luma = glm::dot(c, kLumaRec709);
    const float chroma = std::max({c.r, c.g, c.b}) - std::min({c.r, c.g, c.b});
    const float sat = saturation * (1.0f + vibrance * (1.0f - glm::clamp(chroma * 2.0f, 0.0f, 1.0f)));
    c = luma + (c - luma) * sat;

    const float shadow = (1.0f - luma) * (1.0f - luma);
    const float highlight = luma * luma;
    glm::vec3 v = c + shadow_tint * shadow + highlight_tint * highlight;
    v = v * gain + lift * (1.0f - v);
    v = glm::pow(glm::clamp(v, 0.0f, 1.0f), 1.0f / glm::max(gamma, 1e-3f));
    return glm::clamp(v, 0.0f, 1.0f);
}

float LookDifference(const SceneLook &a, const SceneLook &b)
{
    float worst = 0.0f;
    for (int i = 0; i < 27; ++i)
    {
        const glm::vec3 probe{0.1f + 0.4f * (i % 3), 0.1f + 0.4f * (i / 3 % 3), 0.1f + 0.4f * (i / 9)};
        const glm::vec3 d = glm::abs(LookAt(a, probe) - LookAt(b, probe));
        worst = std::max({worst, d.r, d.g, d.b});
    }
    return worst;
}

void BuildLutSlices(const ColorGrade &grade, int size, const SceneLook &scene, int first_blue, int blue_count,
                    uint8_t *lut)
{
    const float step = 1.0f / static_cast<float>(size - 1);
    size_t o = static_cast<size_t>(first_blue) * size * size * 4;
    for (int b = first_blue; b < first_blue + blue_count; ++b)
        for (int g = 0; g < size; ++g)
            for (int r = 0; r < size; ++r)
            {
                const glm::vec3 out = grade.Apply(LookAt(scene, glm::vec3{r * step, g * step, b * step}));
                for (int i = 0; i < 3; ++i)
                    lut[o++] = static_cast<uint8_t>(std::lround(glm::clamp(out[i], 0.0f, 1.0f) * 255.0f));
                lut[o++] = 255;
            }
}

std::vector<uint8_t> BuildLutRgba8(const ColorGrade &grade, int size, const SceneLook &scene)
{
    size = std::clamp(size, 2, 64);
    std::vector<uint8_t> lut(static_cast<size_t>(size) * size * size * 4);
    BuildLutSlices(grade, size, scene, 0, size, lut.data());
    return lut;
}

glm::vec3 SampleLut(const std::vector<uint8_t> &lut, int size, glm::vec3 rgb)
{
    int i0[3];
    float f[3];
    for (int i = 0; i < 3; ++i)
    {
        const float p = glm::clamp(rgb[i], 0.0f, 1.0f) * static_cast<float>(size - 1);
        i0[i] = std::min(static_cast<int>(p), size - 2);
        f[i] = p - static_cast<float>(i0[i]);
    }
    glm::vec3 out{0.0f};
    for (int corner = 0; corner < 8; ++corner)
    {
        const int dr = corner & 1, dg = (corner >> 1) & 1, db = (corner >> 2) & 1;
        const float w = (dr ? f[0] : 1.0f - f[0]) * (dg ? f[1] : 1.0f - f[1]) * (db ? f[2] : 1.0f - f[2]);
        const size_t texel = (static_cast<size_t>(i0[2] + db) * size + (i0[1] + dg)) * size + (i0[0] + dr);
        for (int i = 0; i < 3; ++i)
            out[i] += w * static_cast<float>(lut[texel * 4 + i]) / 255.0f;
    }
    return out;
}

// ---- tone curve ----

float ExpandLdr(float x)
{
    // Inverse of an extended Reinhard shoulder: 1.0 maps to kLdrWhite. Must match fx_tonemap.sh.
    constexpr float kLdrWhite = 3.0f;
    constexpr float k = 1.0f - 1.0f / kLdrWhite;
    return x / (1.0f - k * std::min(x, 1.0f));
}

// AgX on a grey value: Blender's log2 range around middle grey and the sigmoid polynomial of Benjamin Wrensch's
// "Minimal AgX", as in three.js (MIT, Copyright (c) 2010-2023 three.js authors; see ../THIRD_PARTY.md); mirrored in
// shaders/include/fx_tonemap.sh.
float AgxCurve(float y)
{
    const float x = glm::clamp((std::log2(std::max(y, 1e-10f)) + 12.47393f) / 16.5f, 0.0f, 1.0f);
    const float x2 = x * x, x4 = x2 * x2;
    const float s =
        15.5f * x4 * x2 - 40.14f * x4 * x + 31.96f * x4 - 6.868f * x2 * x + 0.4298f * x2 + 0.1191f * x - 0.00232f;
    return std::pow(std::max(s, 0.0f), 2.2f);
}

float TonemapExposureBias()
{
    static const float bias = [] {
        constexpr float grey = 0.18f;
        const float expanded = ExpandLdr(grey);
        float lo = 0.25f, hi = 8.0f;
        for (int i = 0; i < 40; ++i)
        {
            const float mid = 0.5f * (lo + hi);
            const float v = expanded * mid;
            (AgxCurve(v) < grey ? lo : hi) = mid;
        }
        return 0.5f * (lo + hi);
    }();
    return bias;
}

float TonemapTransfer(float encoded, float exposure, float strength)
{
    const float linear = glm::clamp(encoded, 0.0f, 1.0f) * glm::clamp(encoded, 0.0f, 1.0f);
    const float v = ExpandLdr(linear) * exposure * TonemapExposureBias();
    const float plain = std::sqrt(glm::clamp(linear * exposure, 0.0f, 1.0f));
    constexpr float kShadowEnd = 0.12f; // FX_TONE_SHADOW_END
    return glm::mix(plain, std::sqrt(glm::clamp(AgxCurve(v), 0.0f, 1.0f)),
                    strength * glm::clamp(linear / kShadowEnd, 0.0f, 1.0f));
}

} // namespace storm::fx

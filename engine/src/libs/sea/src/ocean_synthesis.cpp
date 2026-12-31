#include "ocean_synthesis.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <string>

#include "half_float.hpp"

namespace storm::sea::ocean
{
namespace
{
// A crest the choppy displacement squeezes (1 + dxx towards 0) steepens by 1 / (1 + dxx); past a fold it would turn
// over. The shading keeps at most this steepening and leaves the fold itself to the whitecaps.
constexpr float kMinStretch = 0.25f;

// The compiler may take these rows for distinct: every loop below runs on vectors.
using Out = float *__restrict;
using In = const float *__restrict;

// cos and sin of omega t: whole turns taken off in double (a clock of days keeps its phase), the rest, half a turn
// at most to either side, by the half angle's polynomials (within 1e-7).
void Turns(In omega, double time, Out cosine, Out sine)
{
    const double turns_per_omega = time / (2.0 * std::numbers::pi);
    constexpr double kWhole = 6755399441055744.0; // 1.5 x 2^52: added and taken off, leaves the nearest whole number
    for (int i = 0; i < kLanes; i++)
    {
        const double turns = omega[i] * turns_per_omega;
        const auto r = static_cast<float>(turns - ((turns + kWhole) - kWhole));
        const float q = r * r;
        const float s =
            r * (3.14159264f + q * (-5.167710077f + q * (2.550077387f + q * (-0.5982904113f + q * 0.07765591228f))));
        const float c =
            0.999999953f + q * (-4.934792802f + q * (4.058410791f + q * (-1.331872973f + q * 0.2196824236f)));
        cosine[i] = 1.0f - 2.0f * s * s;
        sine[i] = 2.0f * s * c;
    }
}

// kLanes of one of the waves' parts, during a change on its way.
struct Part
{
    float values[kLanes];
};
Part PartOf(const Waves &from, const Waves *to, float weight, int sign, Waves::Part part, int kx, int ky)
{
    Part out;
    In a = from.Row(sign, part, kx) + ky;
    if (!to)
    {
        std::copy_n(a, kLanes, out.values);
        return out;
    }
    In b = to->Row(sign, part, kx) + ky;
    for (int i = 0; i < kLanes; i++)
        out.values[i] = a[i] + (b[i] - a[i]) * weight;
    return out;
}

// h at kLanes frequencies ky, or -ky with `sign` 1.
FftRow Turned(const Waves &from, const Waves *to, float weight, int sign, int kx, int ky, In cosine, In sine)
{
    const auto part = [&](Waves::Part p) { return PartOf(from, to, weight, sign, p, kx, ky); };
    const Part cos_re = part(Waves::kCosRe), cos_im = part(Waves::kCosIm), sin_re = part(Waves::kSinRe),
               sin_im = part(Waves::kSinIm);
    FftRow h;
    for (int i = 0; i < kLanes; i++)
    {
        h.re[i] = cos_re.values[i] * cosine[i] + sin_re.values[i] * sine[i];
        h.im[i] = cos_im.values[i] * cosine[i] + sin_im.values[i] * sine[i];
    }
    return h;
}

// The columns' rows `rows`[0 .. kLanes) as the rows of `columns`: lane i of row j becomes lane j of row i.
template <class Row> void Transpose(const FftRow *rows, const Row &column)
{
    constexpr int kBlock = 4;
    for (int i = 0; i < kLanes; i += kBlock)
        for (int j = 0; j < kLanes; j += kBlock)
            for (int lane = i; lane < i + kBlock; lane++)
            {
                FftRow &out = column(lane);
                for (int row = j; row < j + kBlock; row++)
                    out.re[row] = rows[row].re[lane];
                for (int row = j; row < j + kBlock; row++)
                    out.im[row] = rows[row].im[lane];
            }
}

// Rounded to the half floats of the texture, so the CPU reads what the GPU draws: the halves in the low or the high
// bits of `halves`, and the floats they are.
template <int shift> void Round(In sums, uint32_t *__restrict halves, Out values)
{
    for (int i = 0; i < kLanes; i++)
    {
        const uint16_t half = storm::HalfFromFloat(sums[i]);
        halves[i] = (shift ? halves[i] : 0u) | static_cast<uint32_t>(half) << shift;
        values[i] = storm::FloatFromHalf(half);
    }
}

// The displaced surface's slope along an axis: the height's by central differences over the axis's own stretch.
float Steepness(float height, float shift, float per_metre)
{
    return height * per_metre / std::max(1.0f + shift * per_metre, kMinStretch);
}

void PackRow(In x, In z, int count, uint32_t *__restrict out)
{
    for (int i = 0; i < count; i++)
        out[i] = storm::PackHalves(x[i], z[i]);
}

// The means of 2 x 2 texels of the rows `a` and `b`.
void Halve(In a, In b, int half, Out out)
{
    for (int x = 0; x < half; x++)
        out[x] = 0.25f * (a[2 * x] + a[2 * x + 1] + b[2 * x] + b[2 * x + 1]);
}
} // namespace

int SlopeLevels(int size)
{
    int levels = 1;
    while ((size >> (levels - 1)) > 1)
        levels++;
    return levels;
}

size_t SlopeLevelOffset(int size, int level)
{
    size_t offset = 0;
    for (int l = 0; l < level; l++)
        offset += static_cast<size_t>(size >> l) * static_cast<size_t>(size >> l);
    return offset;
}

Synthesis::Synthesis(int size) : fft_(size)
{
    if (size < 2 * kLanes)
        throw std::invalid_argument("sea: a cascade of fewer than " + std::to_string(2 * kLanes) + " samples a side");
    const size_t n = size, half = n / 2;
    along_x_.assign(half * half, 0.0f);
    along_z_.assign(half * half, 0.0f);
    for (size_t kx = 0; kx < half; kx++)
        for (size_t ky = kx == 0 ? 1 : 0; ky < half; ky++)
        {
            const double k = std::hypot(static_cast<double>(kx), static_cast<double>(ky));
            along_x_[kx * half + ky] = static_cast<float>(static_cast<double>(kx) / k);
            along_z_[kx * half + ky] = static_cast<float>(static_cast<double>(ky) / k);
        }
    for (std::vector<FftRow> *rows : {&ahead_, &behind_, &across_})
        rows->resize(n);
    height_columns_.resize(n * n / kLanes);
    across_columns_.resize(n * half / kLanes);
    for (std::vector<uint32_t> &plane : halves_)
        plane.resize(n * n);
    for (std::vector<float> &plane : planes_)
        plane.resize(n * n);
    for (std::vector<float> &plane : level_)
        plane.resize(n * n);
    for (std::vector<float> &plane : next_)
        plane.resize(n * n); // the two swap level by level
}

// The waves turned to `time` and transformed along kx.
void Synthesis::Turn(const Waves &from, const Waves *to, float weight, double time, int band)
{
    const int n = Size(), half = n / 2;
    const float choppiness = to ? from.choppiness + (to->choppiness - from.choppiness) * weight : from.choppiness;
    std::ranges::fill(height_columns_, FftRow{});
    std::ranges::fill(across_columns_, FftRow{});
    for (int ky = 0; ky < band; ky += kLanes)
    {
        for (std::vector<FftRow> *rows : {&ahead_, &behind_, &across_})
            std::fill(rows->begin() + band, rows->end() - band + 1, FftRow{});
        for (int kx = 0; kx < band; kx++)
        {
            const size_t at = static_cast<size_t>(kx) * half + ky;
            float cosine[kLanes], sine[kLanes];
            Turns(&from.omega[at], time, cosine, sine);
            const FftRow h = Turned(from, to, weight, 0, kx, ky, cosine, sine),
                         o = Turned(from, to, weight, 1, kx, ky, cosine, sine); // at ky and at -ky
            // Horizontal displacement towards the crests (Tessendorf's choppy waves): i choppiness k / |k| h. With dx
            // as the imaginary part of h's transform a coefficient of h + i dx is h (1 - choppiness kx / |k|), and at
            // -k the conjugate of h times (1 + choppiness kx / |k|). dz's at -kx is the conjugate of the one at -ky.
            In along_x = &along_x_[at], along_z = &along_z_[at];
            FftRow &ahead = ahead_[kx], &behind = behind_[kx], &across = across_[kx];
            for (int i = 0; i < kLanes; i++)
            {
                const float lean = 1.0f - choppiness * along_x[i], side = choppiness * along_z[i];
                ahead.re[i] = h.re[i] * lean;
                ahead.im[i] = h.im[i] * lean;
                behind.re[i] = o.re[i] * lean;
                behind.im[i] = o.im[i] * lean;
                across.re[i] = -h.im[i] * side;
                across.im[i] = h.re[i] * side;
            }
            if (kx == 0)
                continue;
            FftRow &ahead_back = ahead_[n - kx], &behind_back = behind_[n - kx], &across_back = across_[n - kx];
            for (int i = 0; i < kLanes; i++)
            {
                const float lean = 1.0f + choppiness * along_x[i], side = choppiness * along_z[i];
                ahead_back.re[i] = o.re[i] * lean;
                ahead_back.im[i] = -o.im[i] * lean;
                behind_back.re[i] = h.re[i] * lean;
                behind_back.im[i] = -h.im[i] * lean;
                across_back.re[i] = o.im[i] * side;
                across_back.im[i] = o.re[i] * side;
            }
        }
        const FftRow *ahead = fft_.Run(ahead_.data());
        for (int x = 0; x < n; x += kLanes)
            Transpose(ahead + x, [&](int lane) -> FftRow & {
                return height_columns_[static_cast<size_t>(x / kLanes) * n + ky + lane];
            });
        // The column of -0 is the one of 0 again: it goes there first.
        const FftRow *behind = fft_.Run(behind_.data());
        for (int x = 0; x < n; x += kLanes)
            Transpose(behind + x, [&](int lane) -> FftRow & {
                return height_columns_[static_cast<size_t>(x / kLanes) * n + (n - ky - lane) % n];
            });
        const FftRow *across = fft_.Run(across_.data());
        for (int x = 0; x < half; x += kLanes)
        {
            // dz is real: x and x + half take one transform, one as its real part, one as its imaginary one.
            FftRow sums[kLanes], opposite[kLanes];
            for (int row = 0; row < kLanes; row++)
            {
                const FftRow &a = across[x + row], &b = across[x + half + row];
                for (int i = 0; i < kLanes; i++)
                {
                    sums[row].re[i] = a.re[i] - b.im[i];
                    sums[row].im[i] = a.im[i] + b.re[i];
                    opposite[row].re[i] = a.re[i] + b.im[i];
                    opposite[row].im[i] = b.re[i] - a.im[i];
                }
            }
            FftRow *columns = &across_columns_[static_cast<size_t>(x / kLanes) * n];
            Transpose(opposite, [&](int lane) -> FftRow & { return columns[(n - ky - lane) % n]; });
            Transpose(sums, [&](int lane) -> FftRow & { return columns[ky + lane]; });
        }
    }
}

// Transformed along ky: the surface, rounded.
void Synthesis::Sum(CascadeSurface &out)
{
    const int n = Size(), half = n / 2;
    float lowest[kLanes] = {}, highest[kLanes] = {}, across[kLanes] = {};
    for (int x = 0; x < n; x += kLanes)
    {
        const FftRow *sums = fft_.Run(&height_columns_[static_cast<size_t>(x / kLanes) * n]);
        for (int y = 0; y < n; y++)
        {
            const size_t at = static_cast<size_t>(y) * n + x;
            Round<0>(sums[y].im, &halves_[0][at], &planes_[0][at]);
            Round<16>(sums[y].re, &halves_[0][at], &planes_[1][at]);
            const float *h = &planes_[1][at], *dx = &planes_[0][at];
            for (int i = 0; i < kLanes; i++)
            {
                lowest[i] = std::min(lowest[i], h[i]);
                highest[i] = std::max(highest[i], h[i]);
                across[i] = std::max(across[i], std::abs(dx[i]));
            }
        }
    }
    for (int x = 0; x < half; x += kLanes)
    {
        const FftRow *sums = fft_.Run(&across_columns_[static_cast<size_t>(x / kLanes) * n]);
        for (int y = 0; y < n; y++)
        {
            const size_t at = static_cast<size_t>(y) * n + x;
            Round<0>(sums[y].re, &halves_[1][at], &planes_[2][at]);
            Round<0>(sums[y].im, &halves_[1][at + half], &planes_[2][at + half]);
            const float *near = &planes_[2][at], *far = &planes_[2][at + half];
            for (int i = 0; i < kLanes; i++)
                across[i] = std::max(across[i], std::max(std::abs(near[i]), std::abs(far[i])));
        }
    }
    out.lowest = *std::ranges::min_element(lowest);
    out.highest = *std::ranges::max_element(highest);
    out.across = *std::ranges::max_element(across);
}

void Synthesis::Pack(CascadeSurface &out) const
{
    const int count = Size() * Size();
    const uint32_t *__restrict dx_h = halves_[0].data(), *__restrict dz_foam = halves_[1].data();
    Texel *__restrict texels = out.texels.data();
    for (int i = 0; i < count; i++)
        texels[i] = {dx_h[i], dz_foam[i]};
    In dx = planes_[0].data(), h = planes_[1].data(), dz = planes_[2].data();
    Displacement *__restrict samples = out.samples.data();
    for (int i = 0; i < count; i++)
        samples[i] = {dx[i], h[i], dz[i], 0.0f};
}

void Synthesis::Slopes(float patch, std::vector<uint32_t> &out)
{
    const int n = Size();
    const float per_metre = 0.5f * static_cast<float>(n) / patch; // central differences
    for (int y = 0; y < n; y++)
    {
        const auto row = [&](int plane, int at) { return &planes_[plane][static_cast<size_t>(at & (n - 1)) * n]; };
        const size_t at = static_cast<size_t>(y) * n;
        const float *dx = row(0, y), *h = row(1, y);
        Out x_slope = &level_[0][at], z_slope = &level_[1][at];
        for (int x = 1; x < n - 1; x++)
            x_slope[x] = Steepness(h[x + 1] - h[x - 1], dx[x + 1] - dx[x - 1], per_metre);
        x_slope[0] = Steepness(h[1] - h[n - 1], dx[1] - dx[n - 1], per_metre);
        x_slope[n - 1] = Steepness(h[0] - h[n - 2], dx[0] - dx[n - 2], per_metre);
        const float *up_h = row(1, y + 1), *down_h = row(1, y - 1), *up_dz = row(2, y + 1), *down_dz = row(2, y - 1);
        for (int x = 0; x < n; x++)
            z_slope[x] = Steepness(up_h[x] - down_h[x], up_dz[x] - down_dz[x], per_metre);
    }
    uint32_t *packed = out.data();
    for (int side = n;; side /= 2)
    {
        for (int y = 0; y < side; y++)
            PackRow(&level_[0][static_cast<size_t>(y) * side], &level_[1][static_cast<size_t>(y) * side], side,
                    packed + static_cast<size_t>(y) * side);
        packed += static_cast<size_t>(side) * side;
        if (side == 1)
            return;
        for (int axis = 0; axis < 2; axis++)
        {
            for (int y = 0; y < side / 2; y++)
                Halve(&level_[axis][static_cast<size_t>(2 * y) * side],
                      &level_[axis][static_cast<size_t>(2 * y + 1) * side], side / 2,
                      &next_[axis][static_cast<size_t>(y) * (side / 2)]);
            level_[axis].swap(next_[axis]);
        }
    }
}

void Synthesis::Run(const Waves &from, const Waves *to, float weight, double time, float patch, CascadeSurface &out)
{
    const size_t count = static_cast<size_t>(Size()) * Size();
    out.samples.resize(count);
    out.texels.resize(count);
    out.slopes.resize(SlopeLevelOffset(Size(), SlopeLevels(Size())));
    const int band = to ? std::max(from.band, to->band) : from.band;
    out.still = band == 0;
    if (out.still)
    {
        std::ranges::fill(out.samples, Displacement{});
        std::ranges::fill(out.texels, Texel{});
        std::ranges::fill(out.slopes, 0u);
        out.lowest = out.highest = out.across = 0.0f;
        return;
    }
    Turn(from, to, weight, time, band);
    Sum(out);
    Pack(out);
    Slopes(patch, out.slopes);
}
} // namespace storm::sea::ocean

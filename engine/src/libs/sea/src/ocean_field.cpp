#include "ocean_field.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

#include "half_float.hpp"
#include "ocean_shore.hpp"
#include "sea_surface_gpu.hpp"

namespace storm::sea::ocean
{
namespace
{
// Newton steps on p + D(p) = x: the bilinear field is linear within a cell, so a few steps land on the point.
constexpr int kInversionSteps = 4;
// Below this Jacobian determinant the displaced grid folds (whitecaps): no unique point lands there, and a Newton
// step would jump; the plain step p = x - D(p) is taken instead.
constexpr float kFoldDeterminant = 0.1f;
// A crest the choppy displacement squeezes (1 + dxx towards 0) steepens by 1 / (1 + dxx); past a fold it would turn
// over. The shading keeps at most this steepening and leaves the fold itself to the whitecaps.
constexpr float kMinStretch = 0.25f;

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

void PackSlopeMoments(const std::vector<Slope> &slopes, int size, std::vector<uint32_t> &out)
{
    const int levels = SlopeLevels(size);
    std::vector<glm::vec2> level(slopes.size()), next;
    for (size_t i = 0; i < slopes.size(); i++)
    {
        const Slope &s = slopes[i];
        const float x = s.hx / std::max(1.0f + s.dxx, kMinStretch);
        const float z = s.hz / std::max(1.0f + s.dzz, kMinStretch);
        level[i] = {x, z};
    }
    out.resize(SlopeLevelOffset(size, levels));
    for (int l = 0; l < levels; l++)
    {
        const int n = size >> l;
        uint32_t *packed = out.data() + SlopeLevelOffset(size, l);
        for (size_t i = 0; i < level.size(); i++)
            packed[i] = storm::PackHalves(level[i].x, level[i].y);
        if (n == 1)
            break;
        const int half = n / 2;
        next.assign(static_cast<size_t>(half) * half, glm::vec2(0.0f));
        for (int y = 0; y < half; y++)
            for (int x = 0; x < half; x++)
            {
                const size_t i = static_cast<size_t>(2 * y) * n + 2 * x;
                next[static_cast<size_t>(y) * half + x] =
                    0.25f * (level[i] + level[i + 1] + level[i + n] + level[i + n + 1]);
            }
        level.swap(next);
    }
}

Field::Field(std::vector<Cascade> layout) : layout_(std::move(layout))
{
    samples_.resize(layout_.size());
    sample_halves_.resize(layout_.size());
    slopes_.resize(layout_.size());
    work_.resize(layout_.size());
    cascade_low_.assign(layout_.size(), 0.0f);
    cascade_high_.assign(layout_.size(), 0.0f);
    for (size_t c = 0; c < layout_.size(); c++)
    {
        const size_t count = static_cast<size_t>(layout_[c].size) * layout_[c].size;
        samples_[c].assign(count, {});
        sample_halves_[c].assign(count, 0);
        slopes_[c].assign(count, {});
        work_[c][0].assign(count, {});
        work_[c][1].assign(count, {});
    }
}

void Field::SetSpectra(std::vector<CascadeSpectrum> spectra, float mean_level)
{
    if (spectra.size() != layout_.size())
        throw std::invalid_argument("sea: spectra for another layout");
    spectra_ = std::make_shared<const std::vector<CascadeSpectrum>>(std::move(spectra));
    target_.reset();
    mean_level_ = mean_level;
}

void Field::EaseTo(std::vector<CascadeSpectrum> target, float mean_level)
{
    if (target.size() != layout_.size())
        throw std::invalid_argument("sea: spectra for another layout");
    if (target_)
    {
        // A change during a change: the surface as it stands now is where the new one starts.
        std::vector<CascadeSpectrum> now = *spectra_;
        for (size_t c = 0; c < now.size(); c++)
        {
            for (size_t i = 0; i < now[c].amplitude.size(); i++)
                now[c].amplitude[i] += ((*target_)[c].amplitude[i] - now[c].amplitude[i]) * weight_;
            now[c].choppiness = Mixed(now[c].choppiness, (*target_)[c].choppiness);
        }
        mean_level_ = Mixed(mean_level_, target_mean_level_);
        spectra_ = std::make_shared<const std::vector<CascadeSpectrum>>(std::move(now));
    }
    target_ = std::make_shared<const std::vector<CascadeSpectrum>>(std::move(target));
    target_mean_level_ = mean_level;
    weight_ = 0.0f;
}

void Field::Ease(float weight)
{
    if (!target_)
        return;
    if (weight < 1.0f)
    {
        weight_ = std::max(weight, 0.0f);
        return;
    }
    spectra_ = std::move(target_);
    target_.reset();
    mean_level_ = target_mean_level_;
}

void Field::ShareSpectra(const Field &other)
{
    if (other.layout_.size() != layout_.size())
        throw std::invalid_argument("sea: spectra for another layout");
    spectra_ = other.spectra_;
    target_ = other.target_;
    mean_level_ = other.mean_level_;
    target_mean_level_ = other.target_mean_level_;
    weight_ = other.weight_;
}

void Field::UpdateCascade(size_t cascade, double time, InverseFft2d &transform)
{
    const Cascade &layout = layout_[cascade];
    const int n = layout.size;
    if (transform.Size() != n)
        throw std::invalid_argument("sea: a transform of another size");
    time_ = time;
    const CascadeSpectrum &spectrum = (*spectra_)[cascade];
    const std::vector<std::complex<float>> *target = target_ ? &(*target_)[cascade].amplitude : nullptr;
    const float choppiness = target ? Mixed(spectrum.choppiness, (*target_)[cascade].choppiness) : spectrum.choppiness;
    const auto amplitude = [&](size_t i) {
        return target ? spectrum.amplitude[i] + ((*target)[i] - spectrum.amplitude[i]) * weight_
                      : spectrum.amplitude[i];
    };
    auto &[hx, z] = work_[cascade];
    const std::complex<float> i1(0.0f, 1.0f);
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++)
        {
            const size_t i = static_cast<size_t>(y) * n + x;
            const size_t opposite = static_cast<size_t>((n - y) % n) * n + (n - x) % n;
            const int kx = x < n / 2 ? x : x - n, ky = y < n / 2 ? y : y - n;
            if (kx == 0 && ky == 0)
            {
                hx[i] = z[i] = {};
                continue;
            }
            // A wave along k as e^(i (k.x - w t)); its opposite sample holds the conjugate so the field is real.
            const double phase = std::fmod(static_cast<double>(spectrum.omega[i]) * time, 2.0 * std::numbers::pi);
            const std::complex<float> turn(static_cast<float>(std::cos(phase)), static_cast<float>(-std::sin(phase)));
            const std::complex<float> h = amplitude(i) * turn + std::conj(amplitude(opposite) * turn);
            // Horizontal displacement towards the crests (Tessendorf's choppy waves): i k / |k| h.
            const float length = std::hypot(static_cast<float>(kx), static_cast<float>(ky));
            const std::complex<float> d = i1 * choppiness * h / length;
            hx[i] = h + i1 * (d * static_cast<float>(kx));
            z[i] = d * static_cast<float>(ky);
        }
    transform.Run(hx.data());
    transform.Run(z.data());
    std::vector<Displacement> &out = samples_[cascade];
    std::vector<uint64_t> &halves = sample_halves_[cascade];
    float low = 0.0f, high = 0.0f;
    for (size_t i = 0; i < out.size(); i++)
    {
        // Rounded to the half floats of the vertex shader's texture: the CPU reads what the GPU draws.
        const uint16_t dx = storm::HalfFromFloat(hx[i].imag()), h = storm::HalfFromFloat(hx[i].real()),
                       dz = storm::HalfFromFloat(z[i].real());
        halves[i] = dx | static_cast<uint64_t>(h) << 16 | static_cast<uint64_t>(dz) << 32;
        out[i] = {storm::FloatFromHalf(dx), storm::FloatFromHalf(h), storm::FloatFromHalf(dz), 0.0f};
        low = std::min(low, out[i].h);
        high = std::max(high, out[i].h);
    }
    cascade_low_[cascade] = low;
    cascade_high_[cascade] = high;
    const float half_step = 0.5f * static_cast<float>(n) / layout.patch; // central differences, per metre
    std::vector<Slope> &slopes = slopes_[cascade];
    for (int y = 0; y < n; y++)
    {
        const Displacement *row = &out[static_cast<size_t>(y) * n];
        const Displacement *up = &out[static_cast<size_t>((y + 1) & (n - 1)) * n];
        const Displacement *down = &out[static_cast<size_t>((y - 1) & (n - 1)) * n];
        for (int x = 0; x < n; x++)
        {
            const Displacement &right = row[(x + 1) & (n - 1)], &left = row[(x - 1) & (n - 1)];
            slopes[static_cast<size_t>(y) * n + x] = {(right.h - left.h) * half_step, (up[x].h - down[x].h) * half_step,
                                                      (right.dx - left.dx) * half_step,
                                                      (up[x].dz - down[x].dz) * half_step};
        }
    }
}

void Field::Update(double time)
{
    for (size_t c = 0; c < layout_.size(); c++)
    {
        InverseFft2d *transform = nullptr;
        for (const auto &t : transforms_)
            if (t->Size() == layout_[c].size)
                transform = t.get();
        if (!transform)
            transform = transforms_.emplace_back(std::make_unique<InverseFft2d>(layout_[c].size)).get();
        UpdateCascade(c, time, *transform);
    }
}

float Field::Lowest() const
{
    float sum = MeanLevel();
    for (const float low : cascade_low_)
        sum += low;
    return sum;
}

float Field::Highest() const
{
    float sum = MeanLevel();
    for (const float high : cascade_high_)
        sum += high;
    return sum;
}

glm::vec3 SurfacePoint::Normal() const
{
    const glm::vec3 x(1.0f + along_x.x, along_x.y, along_x.z), z(along_z.x, along_z.y, 1.0f + along_z.z);
    return glm::normalize(glm::cross(z, x));
}

// The bilinear sample and its derivatives exactly as sea_surface.sh computes them on the GPU.
void Field::Bilinear(size_t cascade, double u, double v, glm::vec3 &value, glm::vec3 &along_u, glm::vec3 &along_v) const
{
    const int n = layout_[cascade].size;
    const double fu = std::floor(u), fv = std::floor(v);
    const auto ix = static_cast<int64_t>(fu), iz = static_cast<int64_t>(fv);
    const float tx = static_cast<float>(u - fu), tz = static_cast<float>(v - fv);
    const auto at = [&](int64_t sx, int64_t sz) {
        const Displacement &d = samples_[cascade][static_cast<size_t>((sz & (n - 1)) * n + (sx & (n - 1)))];
        return glm::vec3(d.dx, d.h, d.dz);
    };
    const glm::vec3 a1 = at(ix, iz), a2 = at(ix + 1, iz), a3 = at(ix, iz + 1), a4 = at(ix + 1, iz + 1);
    value = glm::mix(glm::mix(a1, a2, tx), glm::mix(a3, a4, tx), tz);
    along_u = glm::mix(a2 - a1, a4 - a3, tz);
    along_v = glm::mix(a3 - a1, a4 - a2, tx);
}

void Field::Sample(size_t cascade, float x, float z, SurfacePoint &sum) const
{
    if (main_sampling_ && main_sampling_->cascade == cascade)
        return SampleMain(x, z, sum);
    const Cascade &layout = layout_[cascade];
    const int n = layout.size;
    const float per_metre = static_cast<float>(n) / layout.patch;
    // Doubles: a world position of kilometres in samples of a short cascade keeps its fraction.
    const double u = static_cast<double>(x) / layout.patch * n, v = static_cast<double>(z) / layout.patch * n;
    glm::vec3 value, along_u, along_v;
    Bilinear(cascade, u, v, value, along_u, along_v);
    sum.offset += value;
    sum.along_x += along_u * per_metre;
    sum.along_z += along_v * per_metre;
}

void Field::SampleMain(float x, float z, SurfacePoint &sum) const
{
    const MainSampling &m = *main_sampling_;
    const Cascade &layout = layout_[m.cascade];
    const double per_metre = layout.size / static_cast<double>(layout.patch);
    double push[2], wx[2], wz[2];
    sea_gpu::main_warp(x, z, m.strength, m.cell, push, wx, wz);
    // The pushed point in samples, and the second sample's: rotated and scaled (M) and offset.
    const double u = (x + push[0]) * per_metre, v = (z + push[1]) * per_metre;
    const double c = std::cos(sea_gpu::kSecondaryAngle), s = std::sin(sea_gpu::kSecondaryAngle);
    const double k = sea_gpu::kSecondaryScale;
    const double u2 = k * (c * u - s * v) + sea_gpu::kSecondaryOffset[0] * layout.size;
    const double v2 = k * (s * u + c * v) + sea_gpu::kSecondaryOffset[1] * layout.size;
    glm::vec3 a, a_u, a_v, b, b_u, b_v;
    Bilinear(m.cascade, u, v, a, a_u, a_v);
    Bilinear(m.cascade, u2, v2, b, b_u, b_v);
    // The second sample's change along the first's axes (through M), its displacement turned back (R transposed).
    const glm::vec3 b_1u = b_u * static_cast<float>(k * c) + b_v * static_cast<float>(k * s);
    const glm::vec3 b_1v = b_u * static_cast<float>(-k * s) + b_v * static_cast<float>(k * c);
    const auto back = [&](glm::vec3 d) {
        return glm::vec3(static_cast<float>(c * d.x + s * d.z), d.y, static_cast<float>(-s * d.x + c * d.z));
    };
    const auto w1 = static_cast<float>(sea_gpu::primary_weight()), w2 = static_cast<float>(sea_gpu::secondary_weight());
    const glm::vec3 value = a * w1 + back(b) * w2;
    const glm::vec3 along_u = (a_u * w1 + back(b_1u) * w2) * static_cast<float>(per_metre);
    const glm::vec3 along_v = (a_v * w1 + back(b_1v) * w2) * static_cast<float>(per_metre);
    // Per metre of the still water through the warp: d(pushed point)/dx = (1 + wx0, wx1), /dz = (wz0, 1 + wz1).
    sum.offset += value;
    sum.along_x += along_u * static_cast<float>(1.0 + wx[0]) + along_v * static_cast<float>(wx[1]);
    sum.along_z += along_u * static_cast<float>(wz[0]) + along_v * static_cast<float>(1.0 + wz[1]);
}

void Field::SetMainSampling(size_t cascade, float strength, float cell)
{
    if (cascade >= layout_.size() || cell <= 0.0f)
        throw std::invalid_argument("sea: main cascade sampling of a cascade the field has not, or without a cell");
    main_sampling_ = MainSampling{cascade, strength, cell};
}

SurfacePoint Field::Point(float x, float z, size_t cascades) const
{
    SurfacePoint point;
    if (!shore_)
    {
        for (size_t c = 0; c < cascades; c++)
            Sample(c, x, z, point);
        return point;
    }
    // The macro cascade (the first) calmed near the island, then the shore's own changes.
    if (cascades > 0)
    {
        Sample(0, x, z, point);
        const float island = shore_->IslandWeight(x, z);
        point.offset *= island;
        point.along_x *= island;
        point.along_z *= island;
    }
    for (size_t c = 1; c < cascades; c++)
        Sample(c, x, z, point);
    shore_->Apply(x, z, time_, point);
    return point;
}

glm::vec3 Field::Offset(float x, float z, size_t cascades) const
{
    return Point(x, z, cascades).offset;
}

glm::vec3 Field::CascadeOffset(size_t cascade, float x, float z) const
{
    SurfacePoint point;
    Sample(cascade, x, z, point);
    return point.offset;
}

void Field::SetFoam(size_t cascade, const std::vector<float> &foam)
{
    std::vector<Displacement> &out = samples_[cascade];
    std::vector<uint64_t> &halves = sample_halves_[cascade];
    if (foam.size() != out.size())
        throw std::invalid_argument("sea: foam for another cascade size");
    for (size_t i = 0; i < out.size(); i++)
    {
        const uint16_t half = storm::HalfFromFloat(foam[i]);
        halves[i] = (halves[i] & 0x0000ffffffffffffull) | static_cast<uint64_t>(half) << 48;
        out[i].foam = storm::FloatFromHalf(half);
    }
}

glm::vec2 Field::StillPoint(float x, float z, size_t cascades) const
{
    glm::vec2 p(x, z);
    for (int i = 0; i < kInversionSteps; i++)
    {
        const SurfacePoint s = Point(p.x, p.y, cascades);
        const glm::vec2 miss = p + glm::vec2(s.offset.x, s.offset.z) - glm::vec2(x, z);
        // d(p + D)/dp, columns along x and z.
        const glm::mat2 jacobian(1.0f + s.along_x.x, s.along_x.z, s.along_z.x, 1.0f + s.along_z.z);
        const float determinant = glm::determinant(jacobian);
        p -= determinant > kFoldDeterminant ? glm::inverse(jacobian) * miss : miss;
    }
    return p;
}

float Field::Height(float x, float z, size_t cascades, glm::vec3 *normal) const
{
    const glm::vec2 p = StillPoint(x, z, cascades);
    const SurfacePoint s = Point(p.x, p.y, cascades);
    if (normal)
        *normal = s.Normal();
    return s.offset.y + MeanLevel();
}
} // namespace storm::sea::ocean

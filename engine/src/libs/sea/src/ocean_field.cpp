#include "ocean_field.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

#include "half_float.hpp"
#include "ocean_shore.hpp"

namespace storm::sea::ocean
{
namespace
{
// Steps on p + D(p) = x at most. The bilinear field is linear within a cell, so a few land on the point; steep waves
// take more, and more than these land no nearer.
constexpr int kInversionSteps = 16;
// A step this short (metres) ends them: over it the surface is its tangent within a hundredth of a millimetre, less
// than its samples are rounded by.
constexpr float kLanded = 1e-4f;
// What a place kilometres from the origin is rounded by (metres).
constexpr float kRounded = 1e-3f;
// Below this Jacobian determinant the displaced grid folds (whitecaps): no unique point lands there, and a Newton
// step would jump; the plain step p = x - D(p) is taken instead.
constexpr float kFoldDeterminant = 0.1f;
// The main cascade's second sample's turn and the two samples' weights.
const double kSecondaryCos = std::cos(sea_gpu::kSecondaryAngle), kSecondarySin = std::sin(sea_gpu::kSecondaryAngle);
const auto kPrimaryWeight = static_cast<float>(sea_gpu::primary_weight()),
           kSecondaryWeight = static_cast<float>(sea_gpu::secondary_weight());
} // namespace

Field::Field(std::vector<Cascade> layout)
    : layout_(std::move(layout)), waves_(std::make_shared<const SeaWaves>()), surfaces_(layout_.size())
{
}

void Field::SetWaves(std::shared_ptr<const SeaWaves> waves)
{
    if (waves->cascades.size() != layout_.size())
        throw std::invalid_argument("sea: waves for another layout");
    waves_ = std::move(waves);
    target_.reset();
}

void Field::EaseTo(std::shared_ptr<const SeaWaves> target)
{
    if (target->cascades.size() != layout_.size())
        throw std::invalid_argument("sea: waves for another layout");
    if (target_)
    {
        // A change during a change: the surface as it stands now is where the new one starts.
        auto now = std::make_shared<SeaWaves>();
        now->mean_level = MeanLevel();
        for (size_t c = 0; c < layout_.size(); c++)
            now->cascades.push_back(Between(waves_->cascades[c], target_->cascades[c], weight_));
        waves_ = std::move(now);
    }
    target_ = std::move(target);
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
    waves_ = std::move(target_);
    target_.reset();
}

void Field::ShareWaves(const Field &other)
{
    if (other.layout_.size() != layout_.size())
        throw std::invalid_argument("sea: waves for another layout");
    waves_ = other.waves_;
    target_ = other.target_;
    weight_ = other.weight_;
}

void Field::UpdateCascade(size_t cascade, double time, Synthesis &transform)
{
    if (transform.Size() != layout_[cascade].size)
        throw std::invalid_argument("sea: a transform of another size");
    time_ = time;
    transform.Run(waves_->cascades[cascade], target_ ? &target_->cascades[cascade] : nullptr, weight_, time,
                  layout_[cascade].patch, surfaces_[cascade]);
}

void Field::Update(double time)
{
    for (size_t c = 0; c < layout_.size(); c++)
    {
        const auto same = [&](const auto &t) { return t->Size() == layout_[c].size; };
        auto transform = std::ranges::find_if(transforms_, same);
        if (transform == transforms_.end())
            transform = transforms_.insert(transform, std::make_unique<Synthesis>(layout_[c].size));
        UpdateCascade(c, time, **transform);
    }
}

float Field::Bound(float CascadeSurface::*extreme, float second, size_t first) const
{
    float sum = 0.0f;
    for (size_t c = first; c < surfaces_.size(); c++)
    {
        const bool twice = main_sampling_ && main_sampling_->cascade == c;
        sum += surfaces_[c].*extreme * (twice ? kPrimaryWeight + second : 1.0f);
    }
    return sum;
}

float Field::Lowest() const
{
    return MeanLevel() + Bound(&CascadeSurface::lowest, kSecondaryWeight);
}

float Field::Highest() const
{
    return MeanLevel() + Bound(&CascadeSurface::highest, kSecondaryWeight);
}

float Field::HighestFrom(size_t first) const
{
    return Bound(&CascadeSurface::highest, kSecondaryWeight, first);
}

float Field::Across() const
{
    // The second sample's displacement is turned, so both of its axes add to each.
    return Bound(&CascadeSurface::across,
                 kSecondaryWeight * static_cast<float>(std::abs(kSecondaryCos) + std::abs(kSecondarySin)));
}

glm::vec3 SurfacePoint::Normal() const
{
    const glm::vec3 x(1.0f + along_x.x, along_x.y, along_x.z), z(along_z.x, along_z.y, 1.0f + along_z.z);
    return glm::normalize(glm::cross(z, x));
}

// The bilinear sample and its derivatives exactly as sea_surface.sh computes them on the GPU.
Field::Sum Field::Bilinear(size_t cascade, double u, double v) const
{
    const int n = layout_[cascade].size;
    const int64_t ix = sea_gpu::whole(u), iz = sea_gpu::whole(v);
    const float tx = static_cast<float>(u - static_cast<double>(ix)),
                tz = static_cast<float>(v - static_cast<double>(iz));
    const Displacement *samples = surfaces_[cascade].samples.data();
    const auto at = [&](int64_t sx, int64_t sz) {
        const Displacement &d = samples[(sz & (n - 1)) * n + (sx & (n - 1))];
        return glm::vec4(d.dx, d.h, d.dz, d.unused);
    };
    const glm::vec4 a1 = at(ix, iz), a2 = at(ix + 1, iz), a3 = at(ix, iz + 1), a4 = at(ix + 1, iz + 1);
    const glm::vec4 near = a2 - a1, far = a4 - a3; // along u
    const glm::vec4 low = a1 + near * tx, high = a3 + far * tx, along_v = high - low;
    return {low + along_v * tz, near + (far - near) * tz, along_v};
}

void Field::Sample(size_t cascade, float x, float z, Warp &warp, Sum &sum) const
{
    if (surfaces_[cascade].still)
        return;
    if (main_sampling_ && main_sampling_->cascade == cascade)
        return SampleMain(x, z, warp, sum);
    // Doubles: a world position of kilometres in samples of a short cascade keeps its fraction.
    const double per_metre = layout_[cascade].size / static_cast<double>(layout_[cascade].patch);
    const Sum s = Bilinear(cascade, x * per_metre, z * per_metre);
    sum.offset += s.offset;
    sum.along_x += s.along_x * static_cast<float>(per_metre);
    sum.along_z += s.along_z * static_cast<float>(per_metre);
}

void Field::SampleMain(float x, float z, Warp &warp, Sum &sum) const
{
    const double c = kSecondaryCos, s = kSecondarySin;
    const float w1 = kPrimaryWeight, w2 = kSecondaryWeight;
    constexpr double k = sea_gpu::kSecondaryScale;
    const MainSampling &m = *main_sampling_;
    const int n = layout_[m.cascade].size;
    const double per_metre = n / static_cast<double>(layout_[m.cascade].patch);
    double push[2], wx[2], wz[2];
    sea_gpu::main_warp(x, z, m.strength, m.per_cell, warp, push, wx, wz);
    // The pushed point in samples, and the second sample's: rotated and scaled (M) and offset.
    const double u = (x + push[0]) * per_metre, v = (z + push[1]) * per_metre;
    const Sum a = Bilinear(m.cascade, u, v);
    const Sum b = Bilinear(m.cascade, k * (c * u - s * v) + sea_gpu::kSecondaryOffset[0] * n,
                           k * (s * u + c * v) + sea_gpu::kSecondaryOffset[1] * n);
    // The second sample's change along the first's axes (through M), its displacement turned back (R transposed).
    const auto cf = static_cast<float>(c), sf = static_cast<float>(s), kf = static_cast<float>(k);
    const auto back = [&](const glm::vec4 &d) {
        return glm::vec4(cf * d.x + sf * d.z, d.y, cf * d.z - sf * d.x, 0.0f);
    };
    const auto metres = static_cast<float>(per_metre);
    const glm::vec4 along_u = (a.along_x * w1 + back(b.along_x * cf + b.along_z * sf) * (kf * w2)) * metres;
    const glm::vec4 along_v = (a.along_z * w1 + back(b.along_z * cf - b.along_x * sf) * (kf * w2)) * metres;
    // Per metre of the still water through the warp: d(pushed point)/dx = (1 + wx0, wx1), /dz = (wz0, 1 + wz1).
    sum.offset += a.offset * w1 + back(b.offset) * w2;
    sum.along_x += along_u * static_cast<float>(1.0 + wx[0]) + along_v * static_cast<float>(wx[1]);
    sum.along_z += along_u * static_cast<float>(wz[0]) + along_v * static_cast<float>(1.0 + wz[1]);
}

void Field::SetMainSampling(size_t cascade, float strength, float cell)
{
    if (cascade >= layout_.size() || cell <= 0.0f)
        throw std::invalid_argument("sea: main cascade sampling of a cascade the field has not, or without a cell");
    main_sampling_ = MainSampling{cascade, strength, 1.0 / cell};
}

SurfacePoint Field::Point(float x, float z, size_t cascades, Warp &warp) const
{
    Sum sum;
    if (cascades > 0)
        Sample(0, x, z, warp, sum);
    if (shore_ && shore_->HasLand())
    {
        // The macro cascade (the first) calmed near the island.
        const float island = shore_->IslandWeight(x, z);
        sum.offset *= island;
        sum.along_x *= island;
        sum.along_z *= island;
    }
    for (size_t c = 1; c < cascades; c++)
        Sample(c, x, z, warp, sum);
    SurfacePoint point{glm::vec3(sum.offset), glm::vec3(sum.along_x), glm::vec3(sum.along_z)};
    if (shore_ && shore_->HasSurf())
        shore_->Apply(x, z, time_, point);
    return point;
}

SurfacePoint Field::Point(float x, float z, size_t cascades) const
{
    Warp warp;
    return Point(x, z, cascades, warp);
}

glm::vec3 Field::Offset(float x, float z, size_t cascades) const
{
    return Point(x, z, cascades).offset;
}

void Field::SetFoam(size_t cascade, const std::vector<float> &foam)
{
    std::vector<Texel> &out = surfaces_[cascade].texels;
    if (foam.size() != out.size())
        throw std::invalid_argument("sea: foam for another cascade size");
    Texel *__restrict texels = out.data();
    const float *__restrict values = foam.data();
    for (size_t i = 0; i < out.size(); i++)
        texels[i] = {texels[i].dx_h,
                     (texels[i].dz_foam & 0xffffu) | static_cast<uint32_t>(storm::HalfFromFloat(values[i])) << 16};
}

float Field::Height(float x, float z, size_t cascades, glm::vec3 *normal) const
{
    // Newton's steps from the nearest point so far: one that lands farther off (the surface bends on its way, or is
    // about to fold) is halved and taken again from where it began, so the search never leaves for another wave.
    glm::vec2 from(x, z), step(0.0f);
    SurfacePoint nearest;
    float off = std::numeric_limits<float>::infinity();
    Warp warp;
    bool landed = false;
    for (int i = 0; i <= kInversionSteps && !landed; i++)
    {
        const glm::vec2 p = from - step;
        const SurfacePoint s = Point(p.x, p.y, cascades, warp);
        const glm::vec2 miss = p + glm::vec2(s.offset.x, s.offset.z) - glm::vec2(x, z);
        const float distance = glm::dot(miss, miss);
        if (!(distance < off))
        {
            landed = off < kRounded * kRounded; // no nearer because the place itself is rounded
            step *= landed ? 1.0f : 0.5f;
            continue;
        }
        from = p;
        nearest = s;
        off = distance;
        // The inverse of d(p + D)/dp, columns along x and z, times the miss.
        const float xx = 1.0f + s.along_x.x, zz = 1.0f + s.along_z.z;
        const float determinant = xx * zz - s.along_z.x * s.along_x.z;
        step = determinant > kFoldDeterminant
                   ? glm::vec2(zz * miss.x - s.along_z.x * miss.y, xx * miss.y - s.along_x.z * miss.x) / determinant
                   : miss;
        landed = glm::dot(step, step) < kLanded * kLanded;
    }
    if (normal)
        *normal = nearest.Normal();
    const float rest = landed ? nearest.along_x.y * step.x + nearest.along_z.y * step.y : 0.0f;
    return nearest.offset.y - rest + MeanLevel();
}
} // namespace storm::sea::ocean

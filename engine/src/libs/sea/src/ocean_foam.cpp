#include "ocean_foam.hpp"

#include <algorithm>
#include <cmath>

namespace storm::sea::ocean
{
namespace
{
// The compiler may take these rows for distinct: every loop below runs on vectors.
using Out = float *__restrict;
using In = const float *__restrict;

// The least foam a half float holds (rounded up to it: half its smallest step).
constexpr float kLeastFoam = 0x1p-25f;

void Moved(const Displacement *__restrict samples, size_t count, Out dx, Out dz)
{
    for (size_t i = 0; i < count; i++)
    {
        dx[i] = samples[i].dx;
        dz[i] = samples[i].dz;
    }
}

// The Jacobian determinant, at least -0.25, of the surface moved by (dx, dz) at a sample from its neighbours'
// displacements.
float Jacobian(float right_dx, float left_dx, float right_dz, float left_dz, float up_dx, float down_dx, float up_dz,
               float down_dz, float per_metre)
{
    const float xx = (right_dx - left_dx) * per_metre, xz = (right_dz - left_dz) * per_metre;
    const float zx = (up_dx - down_dx) * per_metre, zz = (up_dz - down_dz) * per_metre;
    return std::max((1.0f + xx) * (1.0f + zz) - zx * xz, -0.25f);
}

// The Jacobian determinant of the surface whose horizontal displacement over an n x n periodic grid of `step` metres
// is (dx, dz), by central differences.
void Jacobians(const std::vector<float> &all_dx, const std::vector<float> &all_dz, int n, float step,
               std::vector<float> &all)
{
    all.resize(all_dx.size());
    const float per_metre = 0.5f / step;
    for (int y = 0; y < n; y++)
    {
        const size_t row = static_cast<size_t>(y) * n, up = static_cast<size_t>((y + 1) & (n - 1)) * n,
                     down = static_cast<size_t>((y - 1) & (n - 1)) * n;
        In dx = &all_dx[row], dz = &all_dz[row], up_dx = &all_dx[up], up_dz = &all_dz[up], down_dx = &all_dx[down],
           down_dz = &all_dz[down];
        Out out = &all[row];
        const auto at = [&](int x, int right, int left) {
            out[x] = Jacobian(dx[right], dx[left], dz[right], dz[left], up_dx[x], down_dx[x], up_dz[x], down_dz[x],
                              per_metre);
        };
        for (int x = 1; x < n - 1; x++)
            at(x, x + 1, x - 1);
        at(0, 1, n - 1);
        at(n - 1, 0, n - 2);
    }
}

// 1 - smoothstep(from, to, j).
float Below(float j, float from, float to)
{
    const float t = std::min(std::max((j - from) * (1.0f / std::max(to - from, 1e-4f)), 0.0f), 1.0f);
    return 1.0f - t * t * (3.0f - 2.0f * t);
}

void Mix(In a, In b, float share, int count, Out sum)
{
    for (int i = 0; i < count; i++)
        sum[i] += a[i] * (1.0f - share) + b[i] * share;
}

// Adds the finer cascade's displacement at the samples of `cascade`, bilinear between its own. The samples' places in
// it are the same along both axes, so its rows are read at the samples' columns first and mixed row by row then.
void AddFiner(const std::vector<Displacement> &fine, const Cascade &finer, const Cascade &cascade, FoamWork &work)
{
    const int n = cascade.size, m = finer.size;
    work.cells.resize(n);
    work.shares.resize(n);
    work.rows.assign(m, 0);
    work.fine_dx.resize(static_cast<size_t>(m) * n);
    work.fine_dz.resize(work.fine_dx.size());
    const double cells_per_sample = static_cast<double>(cascade.patch) / n / finer.patch * m;
    for (int i = 0; i < n; i++)
    {
        const double u = i * cells_per_sample, cell = std::floor(u);
        work.cells[i] = static_cast<int>(static_cast<int64_t>(cell) & (m - 1));
        work.shares[i] = static_cast<float>(u - cell);
        work.rows[work.cells[i]] = work.rows[(work.cells[i] + 1) & (m - 1)] = 1;
    }
    for (int row = 0; row < m; row++)
    {
        if (!work.rows[row])
            continue;
        const Displacement *samples = &fine[static_cast<size_t>(row) * m];
        Out dx = &work.fine_dx[static_cast<size_t>(row) * n], dz = &work.fine_dz[static_cast<size_t>(row) * n];
        for (int x = 0; x < n; x++)
        {
            const Displacement &a = samples[work.cells[x]], &b = samples[(work.cells[x] + 1) & (m - 1)];
            const float share = work.shares[x];
            dx[x] = a.dx * (1.0f - share) + b.dx * share;
            dz[x] = a.dz * (1.0f - share) + b.dz * share;
        }
    }
    for (int y = 0; y < n; y++)
    {
        const size_t row = static_cast<size_t>(y) * n, a = static_cast<size_t>(work.cells[y]) * n,
                     b = static_cast<size_t>((work.cells[y] + 1) & (m - 1)) * n;
        Mix(&work.fine_dx[a], &work.fine_dx[b], work.shares[y], n, &work.dx[row]);
        Mix(&work.fine_dz[a], &work.fine_dz[b], work.shares[y], n, &work.dz[row]);
    }
}

void MovedBy(const Field &field, size_t cascade, FoamWork &work)
{
    const std::vector<Displacement> &samples = field.Samples(cascade);
    work.dx.resize(samples.size());
    work.dz.resize(samples.size());
    Moved(samples.data(), samples.size(), work.dx.data(), work.dz.data());
}
} // namespace

void WhitecapSource(const Field &field, size_t main, const Whitecaps &caps, FoamWork &work, std::vector<float> &out)
{
    const Cascade &cascade = field.Layout()[main];
    MovedBy(field, main, work);
    if (main + 1 < field.Layout().size())
        AddFiner(field.Samples(main + 1), field.Layout()[main + 1], cascade, work);
    Jacobians(work.dx, work.dz, cascade.size, cascade.patch / static_cast<float>(cascade.size), out);
    const float from = caps.threshold, to = caps.threshold + caps.softness, strength = caps.strength;
    for (float &j : out)
        j = std::min(std::max(Below(j, from, to) * strength, 0.0f), 1.0f);
}

float WhitecapCover(float wind_speed)
{
    return 3.84e-6f * std::pow(std::max(wind_speed, 0.0f), 3.41f);
}

void CrestSource(const Field &field, size_t coarse, float share, FoamWork &work, std::vector<float> &out)
{
    const Cascade &cascade = field.Layout()[coarse];
    const size_t last = field.Samples(coarse).size() - 1;
    const auto full = static_cast<size_t>(std::clamp(share, 0.0f, 1.0f) * static_cast<float>(last));
    if (full == 0)
    {
        out.assign(last + 1, 0.0f);
        return;
    }
    MovedBy(field, coarse, work);
    Jacobians(work.dx, work.dz, cascade.size, cascade.patch / static_cast<float>(cascade.size), out);
    // The Jacobians at the share and at twice the share of the samples squeezed most.
    std::vector<float> &sorted = work.sorted;
    sorted = out;
    std::nth_element(sorted.begin(), sorted.begin() + full, sorted.end());
    const float from = sorted[full];
    const size_t edge = std::min(2 * full, last);
    std::nth_element(sorted.begin() + full, sorted.begin() + edge, sorted.end());
    const float to = sorted[edge];
    for (float &j : out)
        j = Below(j, from, to);
}

float ShownOnCrests(const std::vector<float> &foam, float cutoff)
{
    // Eight sums side by side: the compiler may not reorder one.
    constexpr size_t kLanes = 8;
    float sums[kLanes] = {};
    for (size_t i = 0; i + kLanes <= foam.size(); i += kLanes)
        for (size_t lane = 0; lane < kLanes; lane++)
            sums[lane] += 1.0f - Below(foam[i + lane], 0.0f, cutoff);
    float sum = 0.0f;
    for (float lane : sums)
        sum += lane;
    return foam.empty() ? 0.0f : sum / static_cast<float>(foam.size());
}

void AccumulateWhitecaps(const std::vector<float> &source, const Whitecaps &caps, double dt, std::vector<float> &foam)
{
    foam.resize(source.size(), 0.0f);
    const auto keep = static_cast<float>(std::exp(-caps.decay * dt));
    const auto fill = static_cast<float>(1.0 - std::exp(-caps.generation * dt));
    const float strength = caps.source;
    In made = source.data();
    Out on_water = foam.data();
    for (size_t i = 0; i < source.size(); i++)
    {
        const float old = on_water[i] * keep;
        const float now = old + (1.0f - old) * std::min(std::max(made[i] * strength, 0.0f), 1.0f) * fill;
        on_water[i] = now > kLeastFoam ? now : 0.0f;
    }
}

bool FoamGone(const std::vector<float> &foam)
{
    return std::ranges::all_of(foam, [](float f) { return f == 0.0f; });
}
} // namespace storm::sea::ocean

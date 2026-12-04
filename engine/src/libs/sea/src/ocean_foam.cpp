#include "ocean_foam.hpp"

#include <algorithm>
#include <cmath>

namespace storm::sea::ocean
{
namespace
{
// The Jacobian determinant of the surface whose horizontal displacement over an n x n periodic grid of `step` metres
// is `moved`, by central differences, at least -0.25.
void Jacobians(const std::vector<glm::vec2> &moved, int n, float step, std::vector<float> &out)
{
    out.resize(moved.size());
    const float per_metre = 0.5f / step;
    for (int y = 0; y < n; y++)
    {
        const size_t up = static_cast<size_t>((y + 1) & (n - 1)) * n, down = static_cast<size_t>((y - 1) & (n - 1)) * n;
        const size_t row = static_cast<size_t>(y) * n;
        for (int x = 0; x < n; x++)
        {
            const size_t right = row + ((x + 1) & (n - 1)), left = row + ((x - 1) & (n - 1));
            const glm::vec2 along_x = (moved[right] - moved[left]) * per_metre;
            const glm::vec2 along_z = (moved[up + x] - moved[down + x]) * per_metre;
            out[row + x] = std::max((1.0f + along_x.x) * (1.0f + along_z.y) - along_z.x * along_x.y, -0.25f);
        }
    }
}

// 1 - smoothstep(from, to, j).
float Below(float j, float from, float to)
{
    const float t = std::clamp((j - from) / std::max(to - from, 1e-4f), 0.0f, 1.0f);
    return 1.0f - t * t * (3.0f - 2.0f * t);
}
} // namespace

void WhitecapSource(const Field &field, size_t main, const Whitecaps &caps, std::vector<float> &out)
{
    const Cascade &cascade = field.Layout()[main];
    const int n = cascade.size;
    const float step = cascade.patch / static_cast<float>(n);
    const bool finer = main + 1 < field.Layout().size();
    const std::vector<Displacement> &samples = field.Samples(main);
    // The displacement (x, z) of every main sample with the finer cascade's at the same point.
    std::vector<glm::vec2> moved(samples.size());
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++)
        {
            const size_t i = static_cast<size_t>(y) * n + x;
            glm::vec2 d(samples[i].dx, samples[i].dz);
            if (finer)
            {
                const glm::vec3 fine = field.CascadeOffset(main + 1, x * step, y * step);
                d += glm::vec2(fine.x, fine.z);
            }
            moved[i] = d;
        }
    Jacobians(moved, n, step, out);
    for (float &j : out)
        j = std::clamp(Below(j, caps.threshold, caps.threshold + caps.softness) * caps.strength, 0.0f, 1.0f);
}

float WhitecapCover(float wind_speed)
{
    return 3.84e-6f * std::pow(std::max(wind_speed, 0.0f), 3.41f);
}

void CrestSource(const Field &field, size_t coarse, float share, std::vector<float> &out)
{
    const Cascade &cascade = field.Layout()[coarse];
    const std::vector<Displacement> &samples = field.Samples(coarse);
    std::vector<glm::vec2> moved(samples.size());
    for (size_t i = 0; i < samples.size(); i++)
        moved[i] = glm::vec2(samples[i].dx, samples[i].dz);
    Jacobians(moved, cascade.size, cascade.patch / static_cast<float>(cascade.size), out);
    const size_t last = out.size() - 1;
    const auto full = static_cast<size_t>(std::clamp(share, 0.0f, 1.0f) * static_cast<float>(last));
    if (full == 0)
    {
        std::fill(out.begin(), out.end(), 0.0f);
        return;
    }
    // The Jacobians at the share and at twice the share of the samples squeezed most.
    std::vector<float> sorted = out;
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
    double sum = 0.0;
    for (float f : foam)
        sum += 1.0f - Below(f, 0.0f, cutoff);
    return foam.empty() ? 0.0f : static_cast<float>(sum / static_cast<double>(foam.size()));
}

void AccumulateWhitecaps(const std::vector<float> &source, const Whitecaps &caps, double dt, std::vector<float> &foam)
{
    foam.resize(source.size(), 0.0f);
    const auto keep = static_cast<float>(std::exp(-caps.decay * dt));
    const auto fill = static_cast<float>(1.0 - std::exp(-caps.generation * dt));
    for (size_t i = 0; i < source.size(); i++)
    {
        const float old = foam[i] * keep;
        foam[i] = old + (1.0f - old) * std::clamp(source[i] * caps.source, 0.0f, 1.0f) * fill;
    }
}
} // namespace storm::sea::ocean

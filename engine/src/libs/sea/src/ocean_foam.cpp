#include "ocean_foam.hpp"

#include <algorithm>
#include <cmath>

namespace storm::sea::ocean
{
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
    out.resize(samples.size());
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
            const float jacobian = std::max((1.0f + along_x.x) * (1.0f + along_z.y) - along_z.x * along_x.y, -0.25f);
            const float t = std::clamp((jacobian - caps.threshold) / std::max(caps.softness, 1e-4f), 0.0f, 1.0f);
            out[row + x] = std::clamp((1.0f - t * t * (3.0f - 2.0f * t)) * caps.strength, 0.0f, 1.0f);
        }
    }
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

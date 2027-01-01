// The rays of the place's bakes on a processor with fused multiply-add (this target's own build of src/sun_fit.cpp):
// a closed room a few metres from the world's origin has no sky in it, whichever way a ray runs.
#include "storm/fx/place_probes.hpp"

#include "../../tests/check.hpp"

#include <algorithm>
#include <cstdio>
#include <vector>

using namespace storm::fx;

int main()
{
#if defined(__x86_64__)
    if (!__builtin_cpu_supports("fma"))
    {
        std::puts("NOT_RUN: this processor has no fused multiply-add");
        return 77;
    }
#endif
    const glm::vec3 lo{4.0f, 2.0f, -12.0f}, hi{12.0f, 5.0f, -6.0f};
    std::vector<glm::vec3> p;
    for (int c = 0; c < 8; ++c)
        p.push_back({c & 1 ? hi.x : lo.x, c & 2 ? hi.y : lo.y, c & 4 ? hi.z : lo.z});
    const std::vector<uint32_t> room = {0, 1, 3, 0, 3, 2, 4, 6, 7, 4, 7, 5, 0, 4, 5, 0, 5, 1,
                                        2, 3, 7, 2, 7, 6, 0, 2, 6, 0, 6, 4, 1, 5, 7, 1, 7, 3};
    const Occluders occluders(p, room);

    // Every direction with a component of 0 in it, and the diagonals.
    const glm::vec3 inside{6.3f, 3.1f, -8.7f}, beside{6.3f, 3.1f, 3.0f};
    for (int x = -1; x <= 1; ++x)
        for (int y = -1; y <= 1; ++y)
            for (int z = -1; z <= 1; ++z)
                if (x || y || z)
                {
                    const glm::vec3 d = glm::normalize(glm::vec3(x, y, z));
                    CHECK(occluders.Occluded(inside, d, 30.0f));
                    CHECK(occluders.Closest(inside, d, 30.0f).has_value());
                    if (z >= 0)
                        CHECK(!occluders.Occluded(beside, d, 30.0f));
                }

    const std::vector<glm::vec3> walk = {{6.0f, 2.0f, -8.0f}, {10.0f, 2.0f, -10.0f}};
    ProbeParams params;
    params.cell = 0.5f;
    params.turned = false;
    params.threads = 1;
    params.walk = walk;
    const PlaceProbes probes = BakePlaceProbes(occluders, p, room, params);
    CHECK(probes.sealed);
    const std::vector<uint8_t> &open = probes.visibility.sky_open;
    CHECK(!open.empty() && std::all_of(open.begin(), open.end(), [](uint8_t v) { return v == 0; }));
    return failures != 0;
}

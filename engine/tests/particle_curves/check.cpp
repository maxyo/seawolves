// The curves of the particles (src/libs/particles/src/system/data_source/data_graph.cpp) read as by a walk along the
// points, whatever was read before, and the particles' slots (particle_slots.h) are each given out once.
#include "system/data_source/data_graph.h"
#include "system/particle_processor/particle_slots.h"

#include <random>
#include <set>

#include <catch2/catch.hpp>

namespace
{
using Points = std::vector<std::pair<float, float>>;

float Walk(const Points &points, float time)
{
    for (size_t i = 0; i + 1 < points.size(); ++i)
        if (time <= points[i + 1].first)
        {
            const float length = points[i + 1].first - points[i].first;
            const float k = length > 0.001f ? (time - points[i].first) / length : 0.0f;
            return points[i].second + (points[i + 1].second - points[i].second) * k;
        }
    return 0.0f;
}
} // namespace

TEST_CASE("a curve's value")
{
    std::mt19937 random(3);
    std::uniform_real_distribution<float> gap(0.0f, 30.0f), height(-5.0f, 50.0f), part(0.0f, 1.0f);
    for (int n = 0; n < 500; ++n)
    {
        uint32_t relative = n % 2, negative = 1, length = 2;
        Points most, least;
        MemFile file;
        file.OpenWrite(4096);
        file.WriteType(negative);
        file.WriteType(relative);
        for (Points *points : {&most, &least})
        {
            uint32_t count = 2 + random() % 7;
            file.WriteType(count);
            float time = 0.0f;
            for (uint32_t i = 0; i < count; ++i, time += n % 5 == 0 && i == 1 ? 0.0f : gap(random))
            {
                points->emplace_back(time, height(random));
                file.WriteType(points->back().first);
                file.WriteType(points->back().second);
            }
        }
        file.WriteType(length);
        file.Write("g", 2);
        file.Seek(0, VFSEEK_SET);
        DataGraph graph;
        graph.Load(&file);
        for (int read = 0; read < 40; ++read)
        {
            const float life = 0.5f + 4.0f * part(random), k = part(random);
            const float time = relative ? life * 1.1f * part(random) : 120.0f * part(random);
            const float at = relative ? time / life * 100.0f : time;
            const float low = Walk(least, at), high = Walk(most, at);
            CHECK(graph.GetValue(time, life, k) == Approx(low + (high - low) * k).margin(1e-4));
        }
    }
}

TEST_CASE("a slot is given out once until it is returned")
{
    ParticleSlots<int> slots(64);
    std::set<int *> taken;
    std::mt19937 random(9);
    for (int n = 0; n < 20000; ++n)
        if (random() % 2 == 0)
        {
            int *const slot = slots.Take();
            CHECK((slot == nullptr) == (taken.size() == 64));
            if (slot)
                CHECK(taken.insert(slot).second);
        }
        else if (!taken.empty())
        {
            slots.Return(*taken.begin());
            taken.erase(taken.begin());
        }
}

#include "world_pickups.hpp"

#include "placement.hpp"

#include <string>

namespace storm::location
{
namespace
{
void SetVector(ATTRIBUTES &into, const glm::vec3 &value)
{
    into.SetAttributeUseFloat("x", value.x);
    into.SetAttributeUseFloat("y", value.y);
    into.SetAttributeUseFloat("z", value.z);
}
} // namespace

void WriteWorldPickups(std::span<const scene_data::WorldPickup> points, ATTRIBUTES &into)
{
    while (into.GetAttributesNum() > 0)
        into.DeleteAttributeClassX(into.GetAttributeClass(0u));
    for (const scene_data::WorldPickup &point : points)
    {
        const auto vector = [](const std::array<float, 3> &v) { return glm::vec3(v[0], v[1], v[2]); };
        const glm::mat4 place = ComposePlacement(vector(point.position), vector(point.rotation), vector(point.scale));
        ATTRIBUTES &out = *into.VerifyAttributeClass(point.id);
        SetVector(out, vector(point.position));
        SetVector(*out.VerifyAttributeClass("vx"), glm::vec3(place[0]));
        SetVector(*out.VerifyAttributeClass("vy"), glm::vec3(place[1]));
        SetVector(*out.VerifyAttributeClass("vz"), glm::vec3(place[2]));
        out.SetAttributeUseInt("respawnHours", point.respawn_hours);
        ATTRIBUTES &items = *out.VerifyAttributeClass("items");
        for (size_t i = 0; i < point.items.size(); ++i)
            items.SetAttribute("i" + std::to_string(i), point.items[i]);
    }
}

} // namespace storm::location

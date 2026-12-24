// The butterflies of plants (animals/src/plant_butterflies.hpp): the scripts' messages, when and where they fly.
#include "plant_butterflies.hpp"

#include <catch2/catch.hpp>

#include <algorithm>

using storm::animals::PlantButterflies;

namespace
{
constexpr entid_t kFlower = 0x100000007, kHemp = 0x100000008;
const glm::vec3 kAt(10.0f, 2.0f, -5.0f);

std::optional<uint64_t> Place(PlantButterflies &plants, entid_t model, const glm::vec3 &at, int32_t atNight)
{
    MESSAGE message;
    message.Reset("sifffl", std::string("PlacePlant"), model, at.x, at.y, at.z, atNight);
    return plants.Receive(message);
}

std::optional<uint64_t> Remove(PlantButterflies &plants, entid_t model)
{
    MESSAGE message;
    message.Reset("si", std::string("RemovePlant"), model);
    return plants.Receive(message);
}
} // namespace

TEST_CASE("a placed plant has its three butterflies round the flower until it is taken away")
{
    PlantButterflies plants;
    REQUIRE(Place(plants, kFlower, kAt, 0) == 1u);
    for (int frame = 0; frame < 200; ++frame)
    {
        plants.Advance(0.05f);
        const auto poses = plants.Poses(kAt, true);
        REQUIRE(poses.size() == 3);
        for (const auto &pose : poses)
        {
            const glm::vec3 off = pose.position - kAt;
            CHECK(std::hypot(off.x, off.z) < 0.45f);
            CHECK((off.y > 0.0f && off.y < 0.45f));
            CHECK(glm::length(pose.direction) == Approx(1.0f));
            CHECK(std::abs(off.x * pose.direction.x + off.z * pose.direction.z) < 1e-4f); // along the circle
            CHECK(pose.kind < storm::animals::kButterflyKinds);
        }
    }
    CHECK(Remove(plants, kFlower) == 1u);
    CHECK(plants.Empty());
    CHECK(Remove(plants, kFlower) == 0u);
}

TEST_CASE("they fly the way they face")
{
    PlantButterflies plants;
    Place(plants, kFlower, kAt, 0);
    const auto before = plants.Poses(kAt, true);
    plants.Advance(0.01f);
    const auto after = plants.Poses(kAt, true);
    for (size_t n = 0; n < before.size(); ++n)
        CHECK(glm::dot(after[n].position - before[n].position, before[n].direction) > 0.0f);
}

TEST_CASE("by night only the plants placed for the night have them")
{
    PlantButterflies plants;
    Place(plants, kFlower, kAt, 0);
    CHECK(plants.Poses(kAt, false).empty());
    Place(plants, kHemp, kAt, 1);
    CHECK(plants.Poses(kAt, false).size() == 3);
    CHECK(plants.Poses(kAt, true).size() == 6);
}

TEST_CASE("a far camera draws none; a plant placed again moves")
{
    PlantButterflies plants;
    Place(plants, kFlower, kAt, 0);
    CHECK(plants.Poses(kAt + glm::vec3(19.0f, 0.0f, 0.0f), true).size() == 3);
    CHECK(plants.Poses(kAt + glm::vec3(21.0f, 0.0f, 0.0f), true).empty());
    Place(plants, kFlower, kAt + glm::vec3(100.0f, 0.0f, 0.0f), 0);
    CHECK(plants.Poses(kAt, true).empty());
}

TEST_CASE("a plant whose model is gone is forgotten")
{
    PlantButterflies plants;
    Place(plants, kFlower, kAt, 0);
    Place(plants, kHemp, kAt, 0);
    plants.Forget([](entid_t model) { return model == kHemp; });
    CHECK(plants.Poses(kAt, true).size() == 3);
    CHECK(Remove(plants, kFlower) == 0u);
}

TEST_CASE("another message is left unread for its reader")
{
    PlantButterflies plants;
    MESSAGE coded;
    coded.Reset("lff", int32_t{77110}, 1.0f, 2.0f);
    CHECK(!plants.Receive(coded));
    CHECK(coded.Long() == 77110);
    MESSAGE named;
    named.Reset("sl", std::string("SomethingElse"), int32_t{5});
    CHECK(!plants.Receive(named));
    CHECK(named.String() == "SomethingElse");
    MESSAGE wrong;
    wrong.Reset("sl", std::string("RemovePlant"), int32_t{5});
    CHECK_THROWS_AS(plants.Receive(wrong), MessageFormatError);
}

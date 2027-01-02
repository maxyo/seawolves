// The aiming camera (src/libs/sea_cameras/src/fire_camera.cpp) stands on the ship its character commands now, also
// after the character went over to another ship or lost the last one.
#include "core_fake.hpp"
#include "fire_camera.h"
#include "ship_fake.hpp"

#include <catch2/catch.hpp>

#include <memory>

static storm::test::FakeCore fake;
Core &core = fake;

namespace
{
// A model without nodes that counts how often the camera looked for its place on it.
struct Model final : MODEL
{
    int looked = 0;

    NODE *GetNode(int32_t) override
    {
        ++looked;
        return nullptr;
    }
    NODE *FindNode(const char *) override
    {
        return nullptr;
    }
    void Update() override
    {
    }
    Animation *GetAnimation() override
    {
        return nullptr;
    }
    float Trace(const glm::vec3 &, const glm::vec3 &) override
    {
        return 2.0f;
    }
    bool Clip(const PLANE *, int32_t, const glm::vec3 &, float, ADD_POLYGON_FUNC) override
    {
        return false;
    }
    const char *GetCollideMaterialName() override
    {
        return nullptr;
    }
    bool GetCollideTriangle(TRIANGLE &) override
    {
        return false;
    }
    NODE *GetCollideNode() override
    {
        return nullptr;
    }
    void AppendObstacles(std::vector<glm::vec3> &) const override
    {
    }
    void ProcessStage(Stage, uint32_t) override
    {
    }
};
} // namespace

TEST_CASE("the aiming camera follows its character to another ship")
{
    ATTRIBUTES hero(fake.scripts.codec), other(fake.scripts.codec), type(fake.scripts.codec);
    Model oldModel, newModel;
    auto oldShip = std::make_unique<storm::test::FakeShip>(20, &hero, &type);
    storm::test::FakeShip newShip(21, &other, &type);
    oldShip->model = &oldModel;
    oldShip->modelId = 30;
    newShip.model = &newModel;
    newShip.modelId = 31;
    fake.entityPointers = {{20, oldShip.get()}, {21, &newShip}};
    fake.entityLists["ship"] = {20, 21};

    FIRE_CAMERA camera;
    camera.SetCharacter(&hero);
    camera.SetOn(true);
    camera.SetActive(true);
    const auto aim = [&] {
        camera.SetPlace("cam_r", 0.0f, nullptr);
        camera.ProcessStage(Entity::Stage::execute, 16);
    };
    aim();
    CHECK(oldModel.looked == 1);
    CHECK(newModel.looked == 0);

    // the captains change places, the ship left behind goes
    newShip.SetACharacter(&hero);
    oldShip->SetACharacter(&other);
    aim();
    CHECK(oldModel.looked == 1);
    CHECK(newModel.looked == 1);
    fake.entityPointers.erase(20);
    fake.entityLists["ship"] = {21};
    oldShip.reset();
    aim();
    CHECK(newModel.looked == 2);

    // no ship: nothing to stand on
    fake.entityLists["ship"] = {};
    aim();
    CHECK(newModel.looked == 2);
}

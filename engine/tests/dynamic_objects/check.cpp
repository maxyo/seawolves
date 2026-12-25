// The dynamic objects registry (location/src/dynamic_objects.cpp) over invented prefabs and placements.
#include "dynamic_objects.hpp"

#include "core_fake.hpp"
#include "message.h"
#include "object_container.hpp"
#include "v_file_service.h"

#include <catch2/catch.hpp>
#include <nlohmann/json.hpp>

#include <functional>
#include <map>
#include <set>

using storm::location::DynamicObjectActor;
using storm::location::DynamicObjects;

VFILE_SERVICE *fio = nullptr; // object_container.cpp reads files; nothing here asks it to

namespace
{
// A desk the hero can use, a bench with two seats, a lamp without behaviour.
const std::map<std::string, std::string> kPrefabs{
    {"desk",
     R"({"behavior":{"components":{"interaction":{"enabled":true,"actions":{"use":{"enabled":true,"command":"","distance":1.5,"priority":3}}}}}})"},
    {"bench",
     R"({"behavior":{"components":{"hasseats":{"canSit":true,"sit":"Bench_Sit","enabled":true,"config":{"distance":3.0,"seats":{"a":{"name":"Left"},"b":{"name":"Right"}}}}}}})"},
    {"lamp", R"({"models":{"lamp":{}}})"},
    // Light types: named for the prefab, given by its point light objects only, or by two that disagree.
    {"candlestick", R"({"light_group":"candle","models":{"candlestick":{"fonar":{"light_type":"candle"}}}})"},
    {"chandelier",
     R"({"models":{"body":{"PointLight":false,"fonar":{"light_type":"chandelier"}},"sides":{"PointLight":true,"fonar":{"light_type":"candle"}}}})"},
    {"two_lights",
     R"({"models":{"a":{"PointLight":true,"fonar":{"light_type":"candle"}},"b":{"PointLight":true,"fonar":{"light_type":"lamp"}}}})"},
};

struct Host final : storm::location::DynamicObjectsHost
{
    storm::test::Scripts scripts;
    DATA &hero = scripts.variable("hero", VAR_OBJECT); // a script variable: an attribute holds a ref to it
    glm::vec3 heroAt{};
    bool offer = true;
    std::vector<std::string> offered; // owner ids the scripts were asked about
    std::vector<entid_t> deadModels;

    std::optional<std::string> ReadPrefab(const std::string &model) override
    {
        const auto found = kPrefabs.find(model);
        return found == kPrefabs.end() ? std::nullopt : std::optional(found->second);
    }
    bool ModelAlive(entid_t model) override
    {
        return std::ranges::find(deadModels, model) == deadModels.end();
    }
    std::optional<DynamicObjectActor> Player() override
    {
        return DynamicObjectActor{&hero, heroAt};
    }
    bool reachable = true;
    bool canSit = true;
    std::vector<std::string> checkedSeats;
    std::map<entid_t, std::vector<storm::location::ContainerLocator>> locators;

    std::optional<DynamicObjectActor> Actor(DATA *actor) override
    {
        return actor == &hero ? std::optional(DynamicObjectActor{&hero, heroAt, 1.7f}) : std::nullopt;
    }
    std::vector<storm::location::ContainerLocator> ModelLocators(entid_t model) override
    {
        return locators[model];
    }
    std::optional<float> ModelFloor(entid_t) override
    {
        return 0.0f;
    }
    bool Reachable(const DynamicObjectActor &actor, glm::vec3 &) override
    {
        REQUIRE(actor.variable == &hero);
        return reachable;
    }
    bool onPatch = true;
    bool OnPatch(const DynamicObjectActor &actor, glm::vec3 &) override
    {
        REQUIRE(actor.variable == &hero);
        return onPatch;
    }
    float now = 12.5f;
    float Time() override
    {
        return now;
    }
    std::vector<std::string> calls; // the script functions the registry ran, in order
    bool handlerAccepts = true;
    std::optional<bool> Check(const char *function, ATTRIBUTES &, ATTRIBUTES &context) override
    {
        calls.emplace_back(function);
        if (std::string_view(function) == "DynamicObject_HasSeatsCanSit")
        {
            checkedSeats.push_back(context.GetAttribute("seatId"));
            return canSit;
        }
        if (std::string_view(function) == "DynamicObject_HasSeatsCanStand")
            return true;
        return handlerAccepts;
    }
    int transitionFrames = 0;           // frames the scripts still advance a session
    std::function<void()> duringUpdate; // what the scripts' update does to the registry
    std::optional<bool> UpdateSeatSession(DATA *actor, float) override
    {
        REQUIRE(actor == &hero);
        calls.emplace_back("UpdateActor");
        if (duringUpdate)
            duringUpdate();
        return transitionFrames-- > 0;
    }
    std::optional<bool> CanOfferInteractionAt(ATTRIBUTES &owner, const std::string &, const DynamicObjectActor &actor,
                                              ATTRIBUTES &) override
    {
        REQUIRE(actor.variable == &hero);
        offered.push_back(owner.GetAttribute("id"));
        return offer;
    }
    ATTRIBUTES created{scripts.codec}; // loc.dynamic_objects.objects
    ATTRIBUTES &CreatedRecords() override
    {
        return created;
    }
    std::optional<bool> prepares = true;
    std::optional<bool> Prepare(ATTRIBUTES &record) override
    {
        calls.emplace_back("Prepare");
        if (prepares == false)
            record.SetAttribute("error", std::string_view("instance_expired"));
        return prepares;
    }
    std::map<entid_t, glm::mat4> models; // the props created, by entity
    bool modelLoads = true;
    std::optional<entid_t> CreateModel(const std::string &, const std::string &model, const glm::mat4 &at) override
    {
        if (!modelLoads || !kPrefabs.contains(model))
            return std::nullopt;
        const entid_t entity{100 + models.size()};
        models[entity] = at;
        return entity;
    }
};

storm::location::ObjectLibrary Library()
{
    return storm::location::ParseObjectLibrary(R"({"Desk_01":"desk","Bench_01":"bench","Lamp_01":"lamp"})");
}

storm::location::ObjectInstance At(const char *model, const char *group, const char *locator, glm::vec3 position)
{
    glm::mat4 transform(1.0f);
    transform[3] = glm::vec4(position, 1.0f);
    return {model, group, locator, transform};
}

std::string Text(ATTRIBUTES &attributes, const char *path)
{
    ATTRIBUTES *found = attributes.FindAClass(&attributes, path);
    return found && found->HasValue() ? found->GetValue() : std::string("<none>");
}

constexpr const char *kContainer = "locations\\test\\hall_object";

void SetVectorOf(ATTRIBUTES &data, const glm::vec3 &at)
{
    ATTRIBUTES &position = *data.CreateSubAClass(&data, "actorPosition");
    position.SetAttributeUseFloat("x", at.x);
    position.SetAttributeUseFloat("y", at.y);
    position.SetAttributeUseFloat("z", at.z);
}
} // namespace

TEST_CASE("a placement's id is its UUID locator, else the same derived UUID in every session")
{
    CHECK(storm::location::DynamicObjectId("Test_Hall", kContainer, "Desk_01", "l1") ==
          "e24d5ea9-9a7c-8732-bd10-4bda26dbc0d7");
    CHECK(storm::location::DynamicObjectId("test_hall", "locations/test/hall_object", "desk_01", "L1") ==
          "e24d5ea9-9a7c-8732-bd10-4bda26dbc0d7");
    CHECK(storm::location::DynamicObjectId("Other_Hall", kContainer, "Desk_01", "l1") !=
          storm::location::DynamicObjectId("Test_Hall", kContainer, "Desk_01", "l1"));

    storm::test::Codec codec;
    Host host;
    const auto library = Library();
    DynamicObjects objects(codec, "Test_Hall", library, host);
    objects.AddPlacement(kContainer, At("desk", "Desk_01", "0F0E6E3A-1111-4222-8333-944455556666", {}), entid_t{1});
    objects.AddPlacement(kContainer, At("desk", "Desk_01", "l1", {}), entid_t{2});
    objects.AddPlacement(kContainer, At("desk", "Desk_01", "l1", {}), entid_t{3}); // the same id again: left out
    CHECK(objects.Count() == 2);
    CHECK(objects.Record("0f0e6e3a-1111-4222-8333-944455556666", nullptr) != nullptr);
    CHECK(objects.Record("e24d5ea9-9a7c-8732-bd10-4bda26dbc0d7", nullptr) != nullptr);
}

TEST_CASE("an instance's record has its place and its prefab's behaviour without the prefab's definition")
{
    storm::test::Codec codec;
    Host host;
    const auto library = Library();
    DynamicObjects objects(codec, "Test_Hall", library, host);
    objects.AddPlacement(kContainer, At("bench", "Bench_01", "l1", {1.0f, 2.0f, 3.0f}), entid_t{1});
    ATTRIBUTES *record =
        objects.Record(storm::location::DynamicObjectId("Test_Hall", kContainer, "Bench_01", "l1"), nullptr);
    REQUIRE(record != nullptr);
    CHECK(Text(*record, "prefab") == "Bench_01");
    CHECK(Text(*record, "model") == "bench");
    CHECK(Text(*record, "location") == "Test_Hall");
    CHECK(Text(*record, "position.z") == "3");
    CHECK(Text(*record, "loaded") == "1");
    CHECK(Text(*record, "components.hasseats.sit") == "Bench_Sit");
    CHECK(record->FindAClass(record, "components.hasseats.config") == nullptr);
    CHECK(record->FindAClass(record, "components.hasseats.state.seats") != nullptr);
    CHECK(record->FindAClass(record, "components.lifetime") == nullptr);
    CHECK(Text(*record, "components.interaction.actions.sit.command") == "hasseats.sit");
    CHECK(Text(*record, "components.interaction.actions.sit.distance") == "3");
    CHECK(Text(*record, "components.interaction.actions.stand.targetRange") == "1");

    ATTRIBUTES prefab(codec);
    prefab.SetAttribute("prefab", std::string_view("bench_01"));
    REQUIRE(objects.Request("prefab", prefab, nullptr) == 1);
    CHECK(Text(prefab, "components.hasseats.config.seats.b.name") == "Right");
    CHECK(Text(prefab, "components.hasseats.config.animations.0") == "Sit_Bench_Idle01");
    prefab.SetAttribute("prefab", std::string_view("Nothing"));
    CHECK(objects.Request("prefab", prefab, nullptr) == 0);
    CHECK(Text(prefab, "error") == "prefab_not_found");
}

TEST_CASE("a prop's light type is its prefab's light_group, else the one its point light objects give")
{
    storm::test::Codec codec;
    Host host;
    const auto library = Library();
    DynamicObjects objects(codec, "Test_Hall", library, host);
    CHECK(objects.LightGroup("candlestick") == "candle");
    CHECK(objects.LightGroup("chandelier") == "candle"); // the candles' object casts the light, not the body
    CHECK(objects.LightGroup("two_lights").empty());     // said: no light_group chooses between them
    CHECK(objects.LightGroup("lamp").empty());
}

TEST_CASE("the configure native sets the lifetime of a base type and keeps it for any other")
{
    storm::test::Codec codec;
    ATTRIBUTES instance(codec);
    storm::location::ConfigureDynamicObjectComponents(instance, 1);
    CHECK(Text(instance, "components.lifetime.config.mode") == "days");
    storm::location::ConfigureDynamicObjectComponents(instance, -1);
    CHECK(Text(instance, "components.lifetime.config.mode") == "days");
    storm::location::ConfigureDynamicObjectComponents(instance, 4);
    CHECK(Text(instance, "components.lifetime.config.mode") == "load");
    CHECK(Text(instance, "components.lifetime.enabled") == "1");
}

TEST_CASE("the interaction target is the nearest instance with an offered action")
{
    storm::test::Codec codec;
    Host host;
    const auto library = Library();
    DynamicObjects objects(codec, "Test_Hall", library, host);
    objects.AddPlacement(kContainer, At("lamp", "Lamp_01", "l1", {0.2f, 0.0f, 0.0f}), entid_t{1});
    objects.AddPlacement(kContainer, At("desk", "Desk_01", "l1", {1.0f, 0.0f, 0.0f}), entid_t{2});
    objects.AddPlacement(kContainer, At("desk", "Desk_01", "l2", {-1.0f, 0.0f, 0.0f}), entid_t{3});
    const std::string right = storm::location::DynamicObjectId("Test_Hall", kContainer, "Desk_01", "l1");
    const std::string left = storm::location::DynamicObjectId("Test_Hall", kContainer, "Desk_01", "l2");

    ATTRIBUTES data(codec);
    host.heroAt = {0.0f, 0.0f, 0.0f}; // as near to both desks: the first placed wins
    REQUIRE(objects.Request("interaction", data, nullptr) == 1);
    CHECK(Text(data, "ownerId") == right);
    CHECK(Text(data, "count") == "1");
    CHECK(Text(data, "items.item0.action") == "use");
    CHECK(Text(data, "items.item0.behavior") == "interaction");
    CHECK(Text(data, "items.item0.priority") == "3");

    host.heroAt = {-0.5f, 0.0f, 0.0f};
    REQUIRE(objects.Request("interaction", data, nullptr) == 1);
    CHECK(Text(data, "ownerId") == left);

    host.deadModels = {3}; // its container went: the other desk
    REQUIRE(objects.Request("interaction", data, nullptr) == 1);
    CHECK(Text(data, "ownerId") == right);
    host.deadModels.clear();

    host.heroAt = {-3.0f, 0.0f, 0.0f}; // beyond the action's distance of both
    CHECK(objects.Request("interaction", data, nullptr) == 0);
    CHECK(Text(data, "ownerId").empty());

    host.heroAt = {-0.5f, 0.0f, 0.0f};
    host.offer = false; // the scripts refuse
    host.offered.clear();
    CHECK(objects.Request("interaction", data, nullptr) == 0);
    CHECK(host.offered == std::vector<std::string>{right, left});
}

TEST_CASE("requests by record or id, and a request this engine does not have")
{
    storm::test::Codec codec;
    Host host;
    const auto library = Library();
    DynamicObjects objects(codec, "Test_Hall", library, host);
    objects.AddPlacement(kContainer, At("desk", "Desk_01", "l1", {4.0f, 5.0f, 6.0f}), entid_t{7});
    const std::string id = storm::location::DynamicObjectId("Test_Hall", kContainer, "Desk_01", "l1");
    ATTRIBUTES *record = objects.Record(id, nullptr);

    ATTRIBUTES data(codec);
    REQUIRE(objects.Request("get", data, record) == 1);
    CHECK(Text(data, "id") == id);
    CHECK(Text(data, "position.y") == "5");
    CHECK(objects.Request("exists", data, record) == 1);
    CHECK(objects.Entity("", record, &data) == entid_t{7});
    CHECK(objects.Request("library", data, nullptr) == 1);
    CHECK(Text(data, "count") == "3");

    objects.RemoveModels({7});
    CHECK(objects.Count() == 0);
    ATTRIBUTES missing(codec);
    missing.SetAttribute("id", std::string_view(id));
    CHECK(objects.Request("exists", missing, nullptr) == 0);
    CHECK(Text(missing, "error").empty());
    CHECK(objects.Request("get", missing, nullptr) == 0);
    CHECK(Text(missing, "error") == "object_not_found");

    CHECK(objects.Request("save_authoring", data, nullptr) == 0);
    CHECK(Text(data, "error") == "unknown_operation");
}

TEST_CASE("a bench offers its nearest free seat the hero can walk to")
{
    storm::test::Codec codec;
    Host host;
    const auto library = Library();
    DynamicObjects objects(codec, "Test_Hall", library, host);
    const auto seat = [](const char *name, float x) {
        glm::mat4 local(1.0f);
        local[3] = glm::vec4(x, 0.5f, 0.0f, 1.0f);
        return storm::location::ContainerLocator{"seats", name, local};
    };
    host.locators[entid_t{1}] = {seat("a", -0.5f), seat("b", 0.5f)};
    objects.AddPlacement(kContainer, At("bench", "Bench_01", "l1", {}), entid_t{1});

    ATTRIBUTES data(codec);
    host.heroAt = {-0.6f, 0.0f, 1.0f};
    REQUIRE(objects.Request("interaction", data, nullptr) == 1);
    CHECK(Text(data, "count") == "1");
    CHECK(Text(data, "items.item0.command") == "hasseats.sit");
    CHECK(Text(data, "items.item0.seatId") == "a");
    CHECK(Text(data, "items.item0.seatName") == "Left");

    host.checkedSeats.clear();
    host.canSit = false; // the scripts refuse the nearer seat only
    host.heroAt = {-0.6f, 0.0f, 1.0f};
    CHECK(objects.Request("interaction", data, nullptr) == 0);
    CHECK(host.checkedSeats == std::vector<std::string>{"a", "b"});
    host.canSit = true;

    host.reachable = false;
    CHECK(objects.Request("interaction", data, nullptr) == 0);
    host.reachable = true;

    host.heroAt = {0.0f, 0.0f, 3.6f}; // beyond the seats' distance of 3: the scripts are asked about standing only
    host.offered.clear();
    CHECK(objects.Request("interaction", data, nullptr) == 0);
    CHECK(host.offered.size() == 1);
    ATTRIBUTES far(codec);
    far.CreateAttribute("actor").SetReference(&host.hero);
    CHECK(objects.Request("seats_can_sit", far,
                          objects.Record(storm::location::DynamicObjectId("Test_Hall", kContainer, "Bench_01", "l1"),
                                         nullptr)) == 0);
    CHECK(Text(far, "error") == "no_suitable_slot");

    // The context the seat check gives the scripts: the seat, the point in front of it on the floor, the handlers.
    ATTRIBUTES context(codec);
    context.CreateAttribute("actor").SetReference(&host.hero);
    context.SetAttribute("seatId", std::string_view("b"));
    host.heroAt = {0.0f, 0.0f, 1.0f};
    REQUIRE(objects.Request("seats_can_sit", context,
                            objects.Record(storm::location::DynamicObjectId("Test_Hall", kContainer, "Bench_01", "l1"),
                                           nullptr)) == 1);
    CHECK(Text(context, "position.x") == "0.5");
    CHECK(Text(context, "approach.position.x") == "0.5");
    CHECK(Text(context, "approach.position.y") == "0");
    CHECK(Text(context, "approach.position.z") == "0.8");
    CHECK(Text(context, "sitStart.position.z") == "0.25");
    CHECK(Text(context, "approach.reachable") == "1");
    CHECK(Text(context, "approach.heightTolerance") == "1.7"); // the sitting character's height
    CHECK(Text(context, "sit") == "Bench_Sit");
    CHECK(Text(context, "animations.0") == "Sit_Bench_Idle01");
    CHECK(context.GetAttributeClass("actor")->GetReference() == &host.hero);
}

TEST_CASE("the hero takes a seat, is offered to stand up, and the seat is his until the scripts release it")
{
    storm::test::Codec codec;
    Host host;
    const auto library = Library();
    DynamicObjects objects(codec, "Test_Hall", library, host);
    glm::mat4 local(1.0f);
    local[3] = glm::vec4(-0.5f, 0.5f, 0.0f, 1.0f);
    host.locators[entid_t{1}] = {{"seats", "a", local}};
    objects.AddPlacement(kContainer, At("bench", "Bench_01", "l1", {}), entid_t{1});
    objects.AddPlacement(kContainer, At("desk", "Desk_01", "l1", {5.0f, 0.0f, 5.5f}), entid_t{2});
    ATTRIBUTES *bench =
        objects.Record(storm::location::DynamicObjectId("Test_Hall", kContainer, "Bench_01", "l1"), nullptr);
    host.heroAt = {-0.5f, 0.0f, 1.0f};
    const auto context = [&](const char *seat) {
        ATTRIBUTES data(codec);
        data.CreateAttribute("actor").SetReference(&host.hero);
        data.SetAttribute("seatId", std::string_view(seat));
        return data;
    };

    // The offer goes to the scripts' interaction, which the engine runs with the chosen seat.
    ATTRIBUTES offers(codec);
    REQUIRE(objects.Request("interaction", offers, nullptr) == 1);
    ATTRIBUTES execute(codec);
    execute.CreateAttribute("selection") = offers.GetAttributeClass("items")->GetAttributeClass("item0")->Copy();
    execute.CreateAttribute("actor").SetReference(&host.hero);
    SetVectorOf(execute, host.heroAt);
    host.calls.clear();
    REQUIRE(objects.Request("execute_interaction", execute, bench) == 1);
    CHECK(host.calls.back() == "DynamicObject_RunInteraction");
    CHECK(Text(*bench, "busy") == "0");
    execute.GetAttributeClass("selection")->SetAttribute("command", std::string_view("hasseats.stand"));
    CHECK(objects.Request("execute_interaction", execute, bench) == 0);
    CHECK(Text(execute, "error") == "stale_selection");

    // The scripts' handler refuses: the seat stays free.
    host.handlerAccepts = false;
    ATTRIBUTES refused = context("a");
    refused.SetAttribute("command", std::string_view("hasseats.sit"));
    CHECK(objects.Request("command", refused, bench) == 0);
    CHECK(Text(refused, "status") == "rejected");
    CHECK(Text(refused, "error") == "handler_rejected");
    ATTRIBUTES query = context("a");
    CHECK(objects.Request("seat_query", query, bench) == 0);
    host.handlerAccepts = true;

    ATTRIBUTES sit = context("a");
    sit.SetAttribute("command", std::string_view("hasseats.sit"));
    REQUIRE(objects.Request("command", sit, bench) == 1);
    CHECK(Text(sit, "status") == "completed");
    CHECK(objects.Request("seat_query", query, bench) == 1);
    ATTRIBUTES seats(codec);
    REQUIRE(objects.Request("seats_describe", seats, bench) == 1);
    CHECK(Text(seats, "item0.occupied") == "1");
    ATTRIBUTES again = context("a");
    CHECK(objects.Request("seats_can_sit", again, bench) == 0); // taken, and he sits already

    // Seated, he is offered to stand up, even beside a nearer desk.
    host.heroAt = {5.0f, 0.0f, 5.0f};
    REQUIRE(objects.Request("interaction", offers, nullptr) == 1);
    CHECK(Text(offers, "count") == "1");
    CHECK(Text(offers, "items.item0.command") == "hasseats.stand");

    // The scripts advance the session while it is in a transition, then no more.
    host.transitionFrames = 1;
    host.calls.clear();
    objects.Tick(false);
    objects.Tick(false);
    objects.Tick(false);
    CHECK(host.calls == std::vector<std::string>{"UpdateActor", "UpdateActor"});
    // The idle-seat tick advances a seated session too (a resting walker's time runs out there).
    host.calls.clear();
    objects.Tick(true);
    objects.Tick(false);
    CHECK(host.calls == std::vector<std::string>{"UpdateActor"});

    ATTRIBUTES stand = context("a");
    stand.SetAttribute("command", std::string_view("hasseats.stand"));
    REQUIRE(objects.Request("command", stand, bench) == 1);
    CHECK(objects.Request("seat_query", query, bench) == 1); // standing up keeps the seat until it is released
    ATTRIBUTES release = context("a");
    CHECK(objects.Request("seat_release", release, bench) == 1);
    CHECK(objects.Request("seat_query", query, bench) == 0);
    host.heroAt = {-0.5f, 0.0f, 1.0f};
    REQUIRE(objects.Request("interaction", offers, nullptr) == 1);
    CHECK(Text(offers, "items.item0.command") == "hasseats.sit");

    // The scripts' last update of a session releases its seat (the end of a stand-up) and answers that it is over.
    ATTRIBUTES resit = context("a");
    resit.SetAttribute("command", std::string_view("hasseats.sit"));
    REQUIRE(objects.Request("command", resit, bench) == 1);
    host.transitionFrames = 0;
    host.duringUpdate = [&] {
        ATTRIBUTES released = context("a");
        objects.Request("seat_release", released, bench);
    };
    host.calls.clear();
    objects.Tick(false);
    objects.Tick(false);
    CHECK(host.calls == std::vector<std::string>{"UpdateActor"});
    CHECK(objects.Request("seat_query", query, bench) == 0);
    host.duringUpdate = nullptr;
}

TEST_CASE("only a character becomes the actor of a request: a value on the script stack is refused")
{
    storm::test::Scripts scripts;
    ATTRIBUTES context(scripts.codec);
    DATA &character = scripts.variable("character", VAR_OBJECT);
    DATA text{VAR_STRING}; // what `session.actor` reads as once its reference is gone, a stack temporary
    CHECK(!storm::location::SetDynamicObjectActor(context, &text));
    CHECK(Text(context, "error") == "actor_unavailable");
    CHECK(context.GetAttributeClass("actor") == nullptr);
    CHECK(!storm::location::SetDynamicObjectActor(context, nullptr));
    REQUIRE(storm::location::SetDynamicObjectActor(context, &character));
    CHECK(context.GetAttributeClass("actor")->GetReference() == &character);
}

TEST_CASE("a location unloading sends the abort of seat sessions with no data, also where no registry is")
{
    storm::test::Codec codec;
    Host host;
    const auto library = Library();
    DynamicObjects objects(codec, "Test_Hall", library, host);
    for (DynamicObjects *registry : {static_cast<DynamicObjects *>(nullptr), &objects})
    {
        MESSAGE message;
        message.Reset("ls", 30104, "abort_seat_sessions"); // locations_loader.c, UnloadLocation
        message.Long();
        CHECK(storm::location::DynamicObjectMessage(registry, message) == 1);
    }
}

namespace
{
// A container file: invented geometry bytes, then the state the editor appends.
std::string WithState(const std::string &json, uint64_t size)
{
    std::string file = "GEOMETRY";
    file += json;
    for (int i = 0; i < 8; ++i)
        file += static_cast<char>((size >> (8 * i)) & 0xff);
    return file + "DYNOBJ01";
}
std::string WithState(const std::string &json)
{
    return WithState(json, json.size());
}
} // namespace

TEST_CASE("a container's appended state is read by its size and marker, and refused whole when malformed")
{
    using Error = storm::location::ContainerStateError;
    auto error = Error::none;
    const auto objects = storm::location::ReadContainerState(
        WithState(R"({"version":1,"objects":{"AB12-X":{"texture_preset":"blue"}}})"), error);
    CHECK(error == Error::none);
    CHECK(objects.at("ab12-x").at("texture_preset") == "blue");

    CHECK(storm::location::ReadContainerState("GEOMETRY only, no state at its end", error).empty());
    CHECK(error == Error::none);
    const std::string state = R"({"version":1,"objects":{}})";
    CHECK(storm::location::ReadContainerState(WithState(state, 0), error).empty());
    CHECK(error == Error::badSize);
    CHECK(storm::location::ReadContainerState(WithState(state, state.size() + 9), error).empty());
    CHECK(error == Error::badSize);
    CHECK(storm::location::ReadContainerState(WithState(R"({"version":2,"objects":{}})"), error).empty());
    CHECK(error == Error::badContent);
    CHECK(storm::location::ReadContainerState(WithState(R"({"version":1,"objects":[]})"), error).empty());
    CHECK(error == Error::badContent);
}

TEST_CASE("placements with hours are absent outside them, with what their slots hold")
{
    // A day stall holding a basket (no hours of its own) and a lamp (its own night hours); a night tent past midnight.
    const auto objects = nlohmann::json::parse(R"({
        "stall": {"schedule": {"from": 6, "to": 20},
                  "components": {"hasslots": {"state": {"slots": {"s1": {"objectId": "Basket"},
                                                                  "s2": {"objectId": "lamp"}}}}}},
        "lamp": {"schedule": {"from": 19, "to": 23}},
        "tent": {"schedule": {"from": 20, "to": 6}},
        "always": {"schedule": {"from": 5, "to": 5}},
        "odd": {"schedule": {"from": "six"}}
    })");
    std::vector<std::string> problems;
    CHECK(storm::location::AbsentPlacements(objects, 12.0f, problems) == std::set<std::string>{"lamp", "tent"});
    CHECK(storm::location::AbsentPlacements(objects, 20.0f, problems) == std::set<std::string>{"stall", "basket"});
    CHECK(storm::location::AbsentPlacements(objects, 5.5f, problems) ==
          std::set<std::string>{"stall", "basket", "lamp"});
    CHECK(storm::location::AbsentPlacements(objects, 6.0f, problems) == std::set<std::string>{"lamp", "tent"});
    CHECK_FALSE(problems.empty());
}

TEST_CASE("a placement's saved state is laid over its prefab's behaviour, and a script behaviour offers its action")
{
    storm::test::Codec codec;
    Host host;
    const auto library = Library();
    DynamicObjects objects(codec, "Test_Hall", library, host);
    const auto state = nlohmann::json::parse(R"({"texture_preset": "red",
        "components": {"hasscript": {"config": {"canUse": "Wardrobe_CanUse", "onUse": "Wardrobe_Open",
                                                "textFile": "Wardrobe.txt", "textKey": "Open", "distance": 1.0}},
                       "hasseats": {"canSit": false}}})");
    const char *uuid = "0f0e6e3a-1111-4222-8333-944455556666";
    objects.AddPlacement(kContainer, At("bench", "Bench_01", uuid, {}), entid_t{1}, &state);
    ATTRIBUTES *record = objects.Record(uuid, nullptr);
    REQUIRE(record != nullptr);
    CHECK(Text(*record, "texture_preset") == "red");
    CHECK(Text(*record, "components.hasseats.canSit") == "0");
    CHECK(Text(*record, "components.hasseats.sit") == "Bench_Sit");
    CHECK(Text(*record, "components.interaction.actions.hasscript_use.command") == "hasscript.use");
    CHECK(Text(*record, "components.interaction.actions.hasscript_use.onUse") == "Wardrobe_Open");
    CHECK(Text(*record, "components.interaction.actions.hasscript_use.canUse") == "Wardrobe_CanUse");
    CHECK(Text(*record, "components.interaction.actions.hasscript_use.distance") == "1");
    CHECK(Text(*record, "components.interaction.actions.hasscript_use.scriptEnabled") == "1");
    CHECK(record->FindAClass(record, "components.hasscript.config.icon") == nullptr); // an instance takes no defaults

    ATTRIBUTES data(codec);
    host.heroAt = {0.5f, 0.0f, 0.5f};
    REQUIRE(objects.Request("interaction", data, nullptr) == 1);
    CHECK(Text(data, "hasScriptOffer") == "1");
    CHECK(Text(data, "items.item0.behavior") == "hasscript");
    CHECK(Text(data, "items.item0.action") == "hasscript_use");
    CHECK(Text(data, "items.item0.textFile") == "Wardrobe.txt");
    CHECK(Text(data, "items.item0.textKey") == "Open");
    CHECK(Text(data, "items.item0.icon") == "-1");
    host.heroAt = {1.5f, 0.0f, 0.0f}; // beyond the wardrobe's 1 m
    CHECK(objects.Request("interaction", data, nullptr) == 0);
}

TEST_CASE("a walker claims the nearest free seat to rest on, walks up and sits, as Caribbean Legend allows")
{
    storm::test::Codec codec;
    Host host;
    const auto library = Library();
    DynamicObjects objects(codec, "Test_Hall", library, host);
    const auto seat = [](const char *name, float x) {
        glm::mat4 local(1.0f);
        local[3] = glm::vec4(x, 0.5f, 0.0f, 1.0f);
        return storm::location::ContainerLocator{"seats", name, local};
    };
    host.locators[entid_t{1}] = {seat("a", -0.5f), seat("b", 0.5f)};
    objects.AddPlacement(kContainer, At("bench", "Bench_01", "l1", {}), entid_t{1});
    const std::string bench = storm::location::DynamicObjectId("Test_Hall", kContainer, "Bench_01", "l1");
    const auto request = [&](const char *action, int32_t token = 0) {
        ATTRIBUTES data(codec);
        data.CreateAttribute("actor").SetReference(&host.hero);
        if (token != 0)
            data.SetAttribute("claimToken", std::to_string(token));
        const int32_t answer = objects.Request(action, data, nullptr);
        return std::pair{answer, data.Copy()};
    };

    host.heroAt = {0.4f, 1.5f, 3.0f}; // more than 1 m above the seats' floor
    CHECK(request("seat_rest_claim").first == 0);
    host.now += 1.0f;
    host.heroAt = {0.4f, 0.0f, 9.0f}; // more than 8 m away
    CHECK(request("seat_rest_claim").first == 0);
    host.now += 1.0f;
    host.heroAt = {0.4f, 0.0f, 3.0f};
    auto [claimed, claim] = request("seat_rest_claim");
    REQUIRE(claimed == 1);
    const int32_t token = std::stoi(Text(claim, "claimToken"));
    CHECK(Text(claim, "ownerId") == bench);
    CHECK(Text(claim, "seatId") == "b");
    CHECK(Text(claim, "approach.z") == "0.8");
    CHECK(request("seat_rest_claim").first == 0); // one claim a walker
    CHECK(request("seat_rest_query", token).first == 1);
    CHECK(request("seat_rest_query", token + 1).first == 0);

    // Another seat than the claimed one is refused without a reason.
    ATTRIBUTES other(codec);
    other.CreateAttribute("actor").SetReference(&host.hero);
    other.SetAttribute("ambientRest", std::string_view("1"));
    other.SetAttribute("claimToken", std::to_string(token));
    other.SetAttribute("seatId", std::string_view("a"));
    CHECK(objects.Request("seats_can_sit", other, objects.Record(bench, nullptr)) == 0);
    CHECK(Text(other, "error").empty());

    CHECK(request("seat_rest_arrive", token).first == 0); // still 2.2 m from the seat: the claim lapses
    CHECK(request("seat_rest_query", token).first == 0);
    CHECK(request("seat_rest_claim").first == 0); // the next search waits a second
    host.now += 1.0f;
    auto secondClaim = request("seat_rest_claim");
    const int32_t second = std::stoi(Text(secondClaim.second, "claimToken"));
    CHECK(second == token + 1);
    host.now += 20.0f; // unused for 20 s
    CHECK(request("seat_rest_query", second).first == 0);

    host.now += 1.0f;
    auto thirdClaim = request("seat_rest_claim");
    const int32_t third = std::stoi(Text(thirdClaim.second, "claimToken"));
    host.heroAt = {0.5f, 0.0f, 1.4f}; // 0.6 m from the point in front of the seat
    host.calls.clear();
    CHECK(request("seat_rest_arrive", third).first == 1);
    CHECK(host.calls == std::vector<std::string>{"DynamicObject_HasSeatsCanSit", "DynamicObject_HasSeatsSit"});
    CHECK(request("seat_rest_query", third).first == 0); // the claim ends with the sitting down
    ATTRIBUTES held(codec);
    held.CreateAttribute("actor").SetReference(&host.hero);
    held.SetAttribute("seatId", std::string_view("b"));
    CHECK(objects.Request("seat_query", held, objects.Record(bench, nullptr)) == 1);
}

namespace
{
// A creation request as the scripts send it (DynamicObject_Create): the prefab definition, then the place.
void CreateRequest(ATTRIBUTES &data, const char *prefab, const glm::vec3 &position, const glm::vec3 &rotation)
{
    data.SetAttribute("prefab", std::string_view(prefab));
    const auto vector = [&](const char *name, const glm::vec3 &v) {
        ATTRIBUTES &child = *data.CreateSubAClass(&data, name);
        child.SetAttributeUseFloat("x", v.x);
        child.SetAttributeUseFloat("y", v.y);
        child.SetAttributeUseFloat("z", v.z);
    };
    vector("position", position);
    vector("rotation", rotation);
    vector("scale", glm::vec3(1.0f));
    storm::location::ConfigureDynamicObjectComponents(data, 4); // DYNAMIC_OBJECT_BASE_UNTIL_LOAD
}
} // namespace

TEST_CASE("a created object is placed where the scripts ask, its record among the location's created records")
{
    Host host;
    auto &codec = host.scripts.codec;
    const auto library = Library();
    DynamicObjects objects(codec, "Test_Cabin", library, host);
    ATTRIBUTES data(codec);
    // Turned a quarter round to the right, its front tipped 30 degrees down.
    CreateRequest(data, "Desk_01", {1.0f, 2.0f, 3.0f}, {30.0f, 90.0f, 0.0f});
    REQUIRE(objects.Request("create", data, nullptr) == 1);
    const std::string id = Text(data, "id");
    CHECK(id.size() == 36);
    CHECK(id[14] == '4');
    CHECK(host.calls == std::vector<std::string>{"Prepare"});

    ATTRIBUTES *record = host.created.GetAttributeClass(id);
    REQUIRE(record != nullptr);
    CHECK(objects.Record(id, nullptr) == record);
    CHECK(Text(*record, "id") == id);
    CHECK(Text(*record, "model") == "desk");
    CHECK(Text(*record, "location") == "Test_Cabin");
    CHECK(Text(*record, "loaded") == "1");
    CHECK(Text(*record, "components.lifetime.config.mode") == "load");
    CHECK(Text(*record, "components.interaction.actions.use.priority") == "3");

    // The model stands at the place, its front (+z) facing +x and tipped down.
    REQUIRE(host.models.size() == 1);
    const glm::mat4 &at = host.models.begin()->second;
    CHECK(glm::all(glm::epsilonEqual(glm::vec3(at[3]), glm::vec3(1.0f, 2.0f, 3.0f), 1e-5f)));
    const glm::vec3 front = glm::normalize(glm::vec3(at[2]));
    CHECK(glm::all(glm::epsilonEqual(front, glm::vec3(std::cos(glm::radians(30.0f)), -0.5f, 0.0f), 1e-5f)));
    CHECK(std::abs(glm::vec3(at[0]).y) < 1e-5f); // no roll

    // Found as any instance: the nearest target, its record by request.
    host.heroAt = {1.5f, 2.0f, 3.0f};
    ATTRIBUTES nearest(codec);
    REQUIRE(objects.Request("interaction", nearest, nullptr) == 1);
    CHECK(Text(nearest, "ownerId") == id);
    ATTRIBUTES described(codec);
    REQUIRE(objects.Request("get", described, record) == 1);
    CHECK(Text(described, "rotation.y") == "90");
    CHECK(Text(described, "rotation.x") == "30");
}

TEST_CASE("a creation the scripts' Prepare refuses, or with a bad place or prefab, leaves nothing behind")
{
    Host host;
    auto &codec = host.scripts.codec;
    const auto library = Library();
    DynamicObjects objects(codec, "Test_Cabin", library, host);
    ATTRIBUTES data(codec);
    CreateRequest(data, "Desk_01", {}, {});
    host.prepares = false;
    CHECK(objects.Request("create", data, nullptr) == 0);
    CHECK(Text(data, "error") == "instance_expired");
    host.prepares = std::nullopt;
    CHECK(objects.Request("create", data, nullptr) == 0);
    CHECK(Text(data, "error") == "handler_missing");
    host.prepares = true;

    data.CreateSubAClass(&data, "scale")->SetAttribute("y", std::string_view("big"));
    CHECK(objects.Request("create", data, nullptr) == 0);
    CHECK(Text(data, "error") == "invalid_transform");
    CHECK(Text(data, "errorDetails") == "scale");
    data.CreateSubAClass(&data, "scale")->SetAttributeUseFloat("y", 0.0f);
    CHECK(objects.Request("create", data, nullptr) == 0);
    CHECK(Text(data, "errorDetails") == "scale");
    data.CreateSubAClass(&data, "scale")->SetAttributeUseFloat("y", 1.0f);

    host.modelLoads = false;
    CHECK(objects.Request("create", data, nullptr) == 0);
    CHECK(Text(data, "error") == "model_create_failed");
    host.modelLoads = true;
    data.SetAttribute("prefab", std::string_view("Chair_01"));
    CHECK(objects.Request("create", data, nullptr) == 0);
    CHECK(Text(data, "error") == "prefab_not_found");

    CHECK(host.created.GetAttributesNum() == 0);
    CHECK(objects.Count() == 0);
    CHECK(host.models.empty());
}

TEST_CASE("a location's next load drops the created records that live until it, and only those")
{
    Host host;
    auto &codec = host.scripts.codec;
    const auto library = Library();
    {
        DynamicObjects first(codec, "Test_Cabin", library, host);
        ATTRIBUTES data(codec);
        CreateRequest(data, "Lamp_01", {}, {});
        REQUIRE(first.Request("create", data, nullptr) == 1);
    }
    ATTRIBUTES &kept = host.created.CreateAttribute("0f0e6e3a-1111-4222-8333-944455556666");
    kept.CreateSubAClass(&kept, "components.lifetime.config")->SetAttribute("mode", std::string_view("days"));
    REQUIRE(host.created.GetAttributesNum() == 2);

    DynamicObjects second(codec, "Test_Cabin", library, host);
    second.DropLoadLifetimeRecords();
    REQUIRE(host.created.GetAttributesNum() == 1);
    CHECK(host.created.GetAttributeClass("0f0e6e3a-1111-4222-8333-944455556666") != nullptr);
}

TEST_CASE("a placement's saved look is found by its id in any case, one that is not a name is none")
{
    const auto state = nlohmann::json::parse(
        R"({"ab12-x":{"texture_preset":"blue"},"plain":{},"wrong":{"texture_preset":3},"list":[]})");
    using storm::location::PlacementPreset;
    CHECK(PlacementPreset(state, "town", "AB12-X") == "blue");
    CHECK_FALSE(PlacementPreset(state, "town", "plain"));
    CHECK_FALSE(PlacementPreset(state, "town", "wrong"));
    CHECK_FALSE(PlacementPreset(state, "town", "list"));
    CHECK_FALSE(PlacementPreset(state, "town", "nobody"));
}

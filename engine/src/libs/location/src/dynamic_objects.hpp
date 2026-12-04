// Caribbean Legend's dynamic objects: the props a location's object containers place, with the behaviour of their
// prefab (resource/models/object/<model>.json, behavior.components), as the game's scripts reach them through
// MSG_LOCATION_DYNAMIC_OBJECT. Each placement is an instance with a record (an attribute tree the scripts read and
// write); the scripts hold the policy (conditions, callbacks, AI), the engine the instances, their places and the
// nearest target.
#pragma once

#include "attributes.h"
#include "entity.h"
#include "object_library.hpp"
#include "storm_glm.h"

#include <nlohmann/json_fwd.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace storm::location
{

// The id of a placement whose locator is not named by a UUID: a version-8 UUID of the location, the container (models
// path + name, without ".gm"), the group and the locator, the same in every session (records and saves name it).
std::string DynamicObjectId(std::string_view location, std::string_view container, std::string_view group,
                            std::string_view locator);

// JSON into attributes: objects and arrays (children "0", "1", ...) become children, values text; null has no value.
void JsonToAttributes(const nlohmann::json &json, ATTRIBUTES &attributes);

// DynamicObject_ConfigureComponentsNative: the lifetime mode of the base type (PERMANENT 0, DAYS 1, VISIT 2,
// UNTIL_LOAD 4; any other keeps it), the interaction actions of the seat and item behaviours, and the missing
// defaults of each component. A behaviour definition (a prefab) keeps its definition fields; an instance loses them
// and reads them from its prefab.
void ConfigureDynamicObjectComponents(ATTRIBUTES &instance, int32_t baseType, bool definition = false);

// A character the scripts name: its script variable (an element of Characters) and where it stands.
struct DynamicObjectActor
{
    DATA *variable = nullptr;
    glm::vec3 position{};
    // The character's height: how far above or below a point it may stand and still be there (Caribbean Legend's
    // approach.heightTolerance is this character field).
    float height = 1.8f;
};

// DynamicObject_SetActorNative: context.actor becomes a script reference to `actor`, a character (an object variable);
// anything else (missing, a value on the script stack) is refused with actor_unavailable in the context.
bool SetDynamicObjectActor(ATTRIBUTES &context, DATA *actor);

// MSG_LOCATION_DYNAMIC_OBJECT after its code: the action, then its arguments, which differ by action ("ls" for
// abort_seat_sessions, "lssea"/"lsseaa" for record/entity, "lsa"/"lsaa" for the requests). `registry` is null in a
// location without object containers.
class DynamicObjects;
uint64_t DynamicObjectMessage(DynamicObjects *registry, MESSAGE &message);

// What the registry needs from the location and the scripts.
class DynamicObjectsHost
{
  public:
    virtual ~DynamicObjectsHost() = default;
    // The text of resource/models/object/<model>.json; nullopt when there is none.
    virtual std::optional<std::string> ReadPrefab(const std::string &model) = 0;
    virtual bool ModelAlive(entid_t model) = 0;
    virtual std::optional<DynamicObjectActor> Player() = 0;
    // A character the scripts name, when it is in this location.
    virtual std::optional<DynamicObjectActor> Actor(DATA *actor) = 0;
    // The locators of a prop's model (a seat is the locator named by its id), in the model's own space.
    virtual std::vector<ContainerLocator> ModelLocators(entid_t model) = 0;
    // The lowest world height of the prop's bounding box: the floor under the furniture.
    virtual std::optional<float> ModelFloor(entid_t model) = 0;
    // Whether the actor can walk to `point` over the walking patch; `point.y` becomes the patch height there.
    virtual bool Reachable(const DynamicObjectActor &actor, glm::vec3 &point) = 0;
    // Whether both the actor and `point` stand on the walking patch, `point` near its height there (`point.y` becomes
    // that height): the part of Reachable without the path.
    virtual bool OnPatch(const DynamicObjectActor &actor, glm::vec3 &point) = 0;
    virtual float Time() = 0;
    // DynamicObject_CanOfferInteractionAt(owner, action, actor, x, y, z, result); nullopt: the scripts have none.
    virtual std::optional<bool> CanOfferInteractionAt(ATTRIBUTES &owner, const std::string &action,
                                                      const DynamicObjectActor &actor, ATTRIBUTES &result) = 0;
    // A script check of an owner and a context (DynamicObject_HasSeatsCanSit ...); nullopt: the scripts have none.
    virtual std::optional<bool> Check(const char *function, ATTRIBUTES &owner, ATTRIBUTES &context) = 0;
    // DynamicObject_HasSeats_UpdateActor(actor, time): whether the actor's seat session is still in a transition.
    virtual std::optional<bool> UpdateSeatSession(DATA *actor, float time) = 0;
    // The location's loc.dynamic_objects.objects: the records of the objects the scripts created, saved with it.
    virtual ATTRIBUTES &CreatedRecords() = 0;
    // DynamicObject_Prepare(record, loc): whether a created object may be placed; nullopt: the scripts have none.
    virtual std::optional<bool> Prepare(ATTRIBUTES &record) = 0;
    // A prop of `model` drawn and collided with at `transform`; nullopt when the model cannot be loaded.
    virtual std::optional<entid_t> CreateModel(const std::string &prefab, const std::string &model,
                                               const glm::mat4 &transform) = 0;
};

class DynamicObjects
{
  public:
    DynamicObjects(VSTRING_CODEC &codec, std::string location, const ObjectLibrary &library, DynamicObjectsHost &host);
    ~DynamicObjects();

    // A prop an object container placed; `container` is the folded models path + container name. `state` is what the
    // container's state (ReadContainerState) gives this placement to start with, over its prefab's behaviour.
    void AddPlacement(std::string_view container, const ObjectInstance &placement, entid_t model,
                      const nlohmann::json *state = nullptr);
    // The instances of a container's props, when the container goes.
    void RemoveModels(const std::vector<entid_t> &models);
    // A location loads: the records of created objects that live until the next load ("load" lifetime) go. Created
    // objects of other lifetimes are not placed again (no shipped script creates them); each is reported.
    void DropLoadLifetimeRecords();

    // MSG_LOCATION_DYNAMIC_OBJECT "lsa" / "lsaa": the request's answer (0 or 1); data.error says why not.
    int32_t Request(std::string_view action, ATTRIBUTES &data, ATTRIBUTES *instance);
    // Every seat session ends and every seat is free (a location unloads).
    void AbortSeatSessions();
    // "lssea" record: the record of the instance with this id, nullptr (and data.error) when there is none.
    ATTRIBUTES *Record(std::string_view id, ATTRIBUTES *data);
    // "lsseaa" entity: the model of the instance (by record when given, else by id).
    std::optional<entid_t> Entity(std::string_view id, ATTRIBUTES *instance, ATTRIBUTES *data);

    // The prefab's light type ("light_group": a lights.ini section), else the one its point light objects give;
    // empty when it has none.
    std::string LightGroup(const std::string &model);

    // Every frame: the seat sessions in a transition (sitting down, standing up) advance; with `seated` (every quarter
    // second) the seated ones as well.
    void Tick(bool seated);

    [[nodiscard]] size_t Count() const
    {
        return instances_.size();
    }

  private:
    struct Instance
    {
        std::string id, prefab, model;
        glm::vec3 position{}, rotation{}, scale{1.0f};
        entid_t entity{};
        glm::mat4 transform{1.0f};
        std::unordered_map<std::string, glm::mat4> locators; // by name, in the model's space
        std::optional<float> floor;                          // see DynamicObjectsHost::ModelFloor
        ATTRIBUTES *record = nullptr;
        std::unordered_map<std::string, DATA *> occupants; // by seat id
    };
    struct Seat
    {
        Instance *instance = nullptr;
        std::string seat;
    };

    const nlohmann::json *Prefab(const std::string &model);
    Instance *Find(ATTRIBUTES *instance, ATTRIBUTES &data);
    Instance *FindById(std::string_view id);
    void Describe(const Instance &instance, ATTRIBUTES &into) const;
    bool Interactions(Instance &owner, const DynamicObjectActor &actor, ATTRIBUTES &data);
    bool OfferCheck(Instance &owner, ATTRIBUTES &action, const DynamicObjectActor &actor, ATTRIBUTES &result);
    int32_t Nearest(ATTRIBUTES &data);
    // "create": an instance of data.prefab at data.position / rotation (degrees) / scale, its record a new child of
    // the location's created records named by a random UUID, which data.id receives.
    int32_t Create(ATTRIBUTES &data);
    int32_t Execute(Instance &owner, ATTRIBUTES &data);
    int32_t Command(Instance &owner, ATTRIBUTES &data);
    bool SitOrStand(Instance &owner, ATTRIBUTES &data, bool stand);
    // Ambient rest (the scripts' walkers resting on a free seat): seat_rest_claim / query / arrive / release.
    int32_t Rest(std::string_view action, ATTRIBUTES &data);
    int32_t Claim(const DynamicObjectActor &actor, float now);
    struct RestClaim;
    const RestClaim *Claimed(DATA *actor, int32_t token, float now);
    void Release(DATA *actor);
    const nlohmann::json *SeatConfig(const Instance &instance);
    bool SeatWithin(Instance &instance, const glm::vec3 &at, float radius);
    bool ChooseSeat(Instance &instance, ATTRIBUTES &data, bool stand);
    bool Approach(Instance &instance, const nlohmann::json &config, const glm::mat4 &world,
                  const DynamicObjectActor &actor, ATTRIBUTES &data, ATTRIBUTES &context);
    bool SeatCandidate(Instance &instance, const std::string &seat, const glm::mat4 &world,
                       const DynamicObjectActor &actor, bool stand, ATTRIBUTES &data, ATTRIBUTES &chosen);

    VSTRING_CODEC &codec_;
    std::string location_;
    const ObjectLibrary &library_;
    DynamicObjectsHost &host_;
    ATTRIBUTES records_; // the records of the placed instances: the engine's, not a script variable's
    std::vector<std::unique_ptr<Instance>> instances_;
    // Who sits where (runtime only: the scripts keep their sessions in DynamicObject_SeatSessions), and the sessions
    // whose transition the scripts advance every frame.
    std::unordered_map<DATA *, Seat> seated_;
    std::vector<DATA *> transitions_;
    // The seats walkers are on their way to rest on, by walker; a claim lapses unused after kRestClaimLife.
    struct RestClaim
    {
        int32_t token = 0;
        std::string owner, seat;
        glm::vec3 approach{};
        float expires = 0.0f;
    };
    std::unordered_map<DATA *, RestClaim> claims_;
    int32_t lastToken_ = 0;
    float nextSearch_ = 0.0f;
    std::unordered_map<std::string, std::unique_ptr<nlohmann::json>> prefabs_; // by folded model; null: none
};

} // namespace storm::location

#include "dynamic_objects.hpp"

#include "message.h"
#include "v_data.h"

#include "istring.hpp"
#include "land_protocol.hpp"
#include "string_compare.hpp"

#include <fmt/format.h>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <limits>
#include <random>
#include <tuple>

namespace storm::location
{
namespace
{
using json = nlohmann::json;

// Ambient rest, Caribbean Legend's numbers: one seat search a second for all walkers, at most three walkers on
// their way at once, a seat within 8 m and 1 m up or down, a claim kept 20 s, the sitting down from within 0.75 m.
constexpr float kRestSearchPeriod = 1.0f;
constexpr size_t kRestClaimsAtOnce = 3;
constexpr float kRestReach = 8.0f;
constexpr float kRestLevel = 1.0f;
constexpr float kRestClaimLife = 20.0f;
constexpr float kRestArrival = 0.75f;

// The base types of DynamicObject_ConfigureComponentsNative and the lifetime modes they choose.
constexpr std::array<std::pair<int32_t, const char *>, 4> kLifetimeModes{
    {{0, "permanent"}, {1, "days"}, {2, "visit"}, {4, "load"}}};

// How a component's field is kept: in the prefab only, on the instance as a setting, or as the instance's state.
enum class Field
{
    Definition,
    Setting,
    State,
};

struct ComponentType
{
    const char *key;
    const char *dependency; // a component this one needs available, or nullptr
    std::vector<std::pair<const char *, Field>> fields;
    json defaults;
};

const std::vector<ComponentType> &ComponentTypes()
{
    static const std::vector<ComponentType> types = [] {
        const json blend = {
            {"animation", ""}, {"blendIn", 0.15}, {"blendOut", 0.15}, {"alignStart", 0.0}, {"alignEnd", 1.0}};
        return std::vector<ComponentType>{
            {"hasslots",
             nullptr,
             {{"enabled", Field::Definition},
              {"config", Field::Definition},
              {"state.slots", Field::State},
              {"state.slotLocators", Field::State}},
             {{"state", {{"slots", json::object()}}}}},
            {"hasitems",
             "hasslots",
             {{"enabled", Field::Setting},
              {"config", Field::Definition},
              {"canPlaceItem", Field::Setting},
              {"placeItem", Field::Setting},
              {"canTakeItem", Field::Setting},
              {"takeItem", Field::Setting}},
             {{"enabled", true},
              {"canPlaceItem", true},
              {"placeItem", nullptr},
              {"canTakeItem", true},
              {"takeItem", nullptr}}},
            {"hasseats",
             nullptr,
             {{"enabled", Field::Setting},
              {"config", Field::Definition},
              {"canSit", Field::Setting},
              {"sit", Field::Setting},
              {"canStand", Field::Setting},
              {"stand", Field::Setting},
              {"state.seats", Field::State}},
             {{"enabled", true},
              {"config",
               {{"distance", 2.0},
                {"approachDistance", 0.8},
                {"sitStartDistance", 0.25},
                {"enter", blend},
                {"exit", blend},
                {"animations",
                 {"Sit_Bench_Idle01", "Sit_Bench_Idle02", "Sit_Bench_Idle03", "Sit_Bench_Idle04", "Sit_Bench_Idle05",
                  "Sit_Bench_Idle06"}},
                {"seats", json::object()}}},
              {"canSit", true},
              {"sit", nullptr},
              {"canStand", true},
              {"stand", nullptr},
              {"state", {{"seats", json::object()}}}}},
            {"haswater", nullptr, {{"enabled", Field::Definition}, {"config", Field::Definition}}, json::object()},
            {"hasscript",
             nullptr,
             {{"config", Field::Setting}, {"enabled", Field::Setting}},
             {{"enabled", true},
              {"config",
               {{"distance", 2.0},
                {"canUse", true},
                {"onUse", nullptr},
                {"icon", -1},
                {"textFile", nullptr},
                {"textKey", nullptr}}}}},
            {"interaction", nullptr, {}, {{"enabled", true}, {"actions", json::object()}}},
            {"lifetime",
             nullptr,
             {},
             {{"enabled", true}, {"config", {{"mode", "permanent"}}}, {"state", json::object()}}},
        };
    }();
    return types;
}

const ComponentType *FindComponentType(std::string_view key)
{
    for (const auto &type : ComponentTypes())
        if (key == type.key)
            return &type;
    return nullptr;
}

void SetText(ATTRIBUTES &attributes, const char *name, std::string_view value)
{
    attributes.SetAttribute(name, value);
}

std::string Text(const ATTRIBUTES *attributes, const char *path, std::string_view fallback = {})
{
    if (attributes == nullptr)
        return std::string(fallback);
    const ATTRIBUTES *found =
        const_cast<ATTRIBUTES *>(attributes)->FindAClass(const_cast<ATTRIBUTES *>(attributes), path);
    return found && found->HasValue() ? found->GetValue() : std::string(fallback);
}

float Number(const ATTRIBUTES *attributes, const char *path, float fallback)
{
    const std::string text = Text(attributes, path);
    if (text.empty())
        return fallback;
    return static_cast<float>(std::atof(text.c_str()));
}

bool Flag(const ATTRIBUTES *attributes, const char *path, bool fallback)
{
    const std::string text = Text(attributes, path);
    if (text.empty())
        return fallback;
    if (iEquals(text, "true"))
        return true;
    if (iEquals(text, "false"))
        return false;
    return std::atof(text.c_str()) != 0.0;
}

ATTRIBUTES &Child(ATTRIBUTES &parent, const char *path)
{
    return *parent.CreateSubAClass(&parent, path);
}

void DeleteChild(ATTRIBUTES &parent, const char *name)
{
    if (ATTRIBUTES *child = parent.GetAttributeClass(name))
        parent.DeleteAttributeClassX(child);
}

void SetVector(ATTRIBUTES &record, const char *name, const glm::vec3 &value)
{
    ATTRIBUTES &vector = Child(record, name);
    vector.SetAttributeUseFloat("x", value.x);
    vector.SetAttributeUseFloat("y", value.y);
    vector.SetAttributeUseFloat("z", value.z);
}

// Writes `value` over `into`: its objects merge into the children of the same names, its values replace theirs.
void OverlayJson(const json &value, ATTRIBUTES &into)
{
    if (!value.is_object())
    {
        JsonToAttributes(value, into);
        return;
    }
    for (const auto &[key, child] : value.items())
        OverlayJson(child, *into.VerifyAttributeClass(key));
}

// Adds the keys of `defaults` that `into` does not have, recursively.
void MergeMissing(ATTRIBUTES &into, const json &defaults)
{
    for (const auto &[key, value] : defaults.items())
    {
        ATTRIBUTES *existing = into.GetAttributeClass(key);
        if (existing == nullptr)
            JsonToAttributes(value, into.CreateAttribute(key));
        else if (value.is_object())
            MergeMissing(*existing, value);
    }
}

void Fail(ATTRIBUTES &data, std::string_view code, std::string_view details = {})
{
    data.SetAttribute("error", code);
    data.SetAttribute("errorDetails", details);
}

void ClearError(ATTRIBUTES &data)
{
    Fail(data, "", "");
}

std::string Hex(const std::array<uint8_t, 16> &bytes)
{
    std::string text;
    for (size_t i = 0; i < bytes.size(); ++i)
    {
        if (i == 4 || i == 6 || i == 8 || i == 10)
            text += '-';
        text += fmt::format("{:02x}", bytes[i]);
    }
    return text;
}

bool IsUuid(std::string_view text)
{
    if (text.size() != 36)
        return false;
    for (size_t i = 0; i < text.size(); ++i)
    {
        const bool dash = i == 8 || i == 13 || i == 18 || i == 23;
        if (dash != (text[i] == '-') || (!dash && !std::isxdigit(static_cast<unsigned char>(text[i]))))
            return false;
    }
    return true;
}

// Euler angles in degrees and the scale of a locator matrix (rows: the axes, as the engine's matrices are).
void Decompose(const glm::mat4 &m, glm::vec3 &rotation, glm::vec3 &scale)
{
    const glm::vec3 x(m[0]), y(m[1]), z(m[2]);
    scale = {glm::length(x), glm::length(y), glm::length(z)};
    const glm::vec3 nx = x / scale.x, ny = y / scale.y, nz = z / scale.z;
    rotation = glm::degrees(glm::vec3(std::atan2(-nz.y, std::sqrt(nx.y * nx.y + ny.y * ny.y)), std::atan2(nz.x, nz.z),
                                      std::atan2(nx.y, ny.y)));
}
// The inverse of Decompose: the matrix of a place, Euler angles in degrees (yaw about y, then pitch, then roll about
// the front) and a scale.
glm::mat4 Compose(const glm::vec3 &position, const glm::vec3 &rotation, const glm::vec3 &scale)
{
    const glm::vec3 radians = glm::radians(rotation);
    glm::mat4 m = glm::translate(glm::mat4(1.0f), position);
    m = glm::rotate(m, radians.y, glm::vec3(0.0f, 1.0f, 0.0f));
    m = glm::rotate(m, radians.x, glm::vec3(1.0f, 0.0f, 0.0f));
    m = glm::rotate(m, radians.z, glm::vec3(0.0f, 0.0f, 1.0f));
    return glm::scale(m, scale);
}

// A vector the scripts give as name.x, name.y, name.z; nullopt unless all three are numbers.
std::optional<glm::vec3> ReadVector(const ATTRIBUTES &data, const char *name)
{
    const ATTRIBUTES *vector = data.GetAttributeClass(name);
    if (vector == nullptr)
        return std::nullopt;
    glm::vec3 value;
    for (int i = 0; i < 3; ++i)
    {
        const ATTRIBUTES *axis = vector->GetAttributeClass(std::string_view("xyz" + i, 1));
        if (axis == nullptr || !axis->HasValue())
            return std::nullopt;
        const std::string &text = axis->GetValue();
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value[i]);
        if (error != std::errc{} || end != text.data() + text.size() || !std::isfinite(value[i]))
            return std::nullopt;
    }
    return value;
}

// A random (version 4) UUID: the id of an object the scripts create.
std::string RandomUuid()
{
    thread_local std::mt19937_64 random{std::random_device{}()};
    std::array<uint8_t, 16> bytes{};
    for (size_t i = 0; i < bytes.size(); i += 8)
    {
        const uint64_t bits = random();
        for (size_t k = 0; k < 8; ++k)
            bytes[i + k] = static_cast<uint8_t>(bits >> (8 * k));
    }
    bytes[6] = static_cast<uint8_t>((bytes[6] & 0x0f) | 0x40);
    bytes[8] = static_cast<uint8_t>((bytes[8] & 0x3f) | 0x80);
    return Hex(bytes);
}
} // namespace

bool SetDynamicObjectActor(ATTRIBUTES &context, DATA *actor)
{
    // A reference outlives the call: only a variable may be its target, and only a character can be an actor.
    if (actor == nullptr || !reinterpret_cast<VDATA *>(actor)->IsObject())
    {
        context.SetAttribute("error", std::string_view("actor_unavailable"));
        context.SetAttribute("errorDetails", std::string_view());
        return false;
    }
    context.VerifyAttributeClass("actor")->SetReference(actor);
    return true;
}

uint64_t DynamicObjectMessage(DynamicObjects *registry, MESSAGE &message)
{
    const std::string action = message.String();
    // Sent with no arguments when any location unloads ("ls"): no registry has no session to abort.
    if (action == "abort_seat_sessions" && message.GetCurrentFormatType() == '\0')
    {
        if (registry != nullptr)
            registry->AbortSeatSessions();
        return 1;
    }
    if (registry == nullptr)
    {
        spdlog::warn("Dynamic objects: '{}' asked of a location without object containers", action);
        return 0;
    }
    if (message.GetCurrentFormatType() == 's') // "lssea" record, "lsseaa" entity
    {
        const std::string id = message.String();
        auto *result = message.ScriptVariablePointer();
        ATTRIBUTES *instance = action == "entity" ? message.AttributePointer() : nullptr;
        ATTRIBUTES *data = message.GetCurrentFormatType() == 'a' ? message.AttributePointer() : nullptr;
        if (action == "record")
        {
            ATTRIBUTES *record = registry->Record(id, data);
            result->SetAReference(record);
            return record != nullptr;
        }
        if (action == "entity")
        {
            const auto entity = registry->Entity(id, instance, data);
            result->Set(entity.value_or(entid_t{}));
            return entity.has_value();
        }
        ReportUnknownCommand("MSG_LOCATION_DYNAMIC_OBJECT", action);
        return 0;
    }
    if (message.GetCurrentFormatType() != 'a')
    {
        spdlog::error("Dynamic objects: '{}' sent without its data", action);
        return 0;
    }
    ATTRIBUTES *data = message.AttributePointer();
    ATTRIBUTES *instance = message.GetCurrentFormatType() == 'a' ? message.AttributePointer() : nullptr;
    const int32_t answer = registry->Request(action, *data, instance);
    if (answer == 0 && action != "interaction" && action != "exists" && data->GetAttribute("error") &&
        !data->GetAttribute("error")[0])
        data->SetAttribute("error", std::string_view("failed"));
    return answer;
}

void DynamicObjects::AbortSeatSessions()
{
    for (const auto &instance : instances_)
        instance->occupants.clear();
    seated_.clear();
    transitions_.clear();
    claims_.clear();
}

std::string DynamicObjectId(std::string_view location, std::string_view container, std::string_view group,
                            std::string_view locator)
{
    uint64_t h1 = 0xcbf29ce484222325ull, h2 = 0x6c62272e07bb0142ull;
    const auto absorb = [&](uint8_t byte) {
        h1 = (h1 ^ byte) * 0x100000001b3ull;
        h2 = (h2 ^ byte) * 0xc2b2ae3d27d4eb4full;
    };
    for (const std::string_view part : {location, container, group, locator})
    {
        for (const char c : ResourceKey(std::string(part)))
            absorb(static_cast<uint8_t>(c));
        absorb(0xff);
    }
    std::array<uint8_t, 16> bytes{};
    for (int i = 0; i < 8; ++i)
    {
        bytes[i] = static_cast<uint8_t>(h1 >> (8 * i));
        bytes[8 + i] = static_cast<uint8_t>(h2 >> (8 * i));
    }
    bytes[6] = static_cast<uint8_t>((bytes[6] & 0x0f) | 0x80);
    bytes[8] = static_cast<uint8_t>((bytes[8] & 0x3f) | 0x80);
    return Hex(bytes);
}

void JsonToAttributes(const json &value, ATTRIBUTES &attributes)
{
    switch (value.type())
    {
    case json::value_t::object:
        for (const auto &[key, child] : value.items())
            JsonToAttributes(child, attributes.CreateAttribute(key));
        break;
    case json::value_t::array:
        for (size_t i = 0; i < value.size(); ++i)
            JsonToAttributes(value[i], attributes.CreateAttribute(std::to_string(i)));
        break;
    case json::value_t::string:
        attributes.SetValue(value.get_ref<const std::string &>());
        break;
    case json::value_t::boolean:
        attributes.SetValue(std::string_view(value.get<bool>() ? "1" : "0"));
        break;
    case json::value_t::number_integer:
    case json::value_t::number_unsigned:
        attributes.SetValue(std::to_string(value.get<int64_t>()));
        break;
    case json::value_t::number_float:
        attributes.SetValue(fmt::format("{}", value.get<double>()));
        break;
    default:
        break;
    }
}

void ConfigureDynamicObjectComponents(ATTRIBUTES &instance, int32_t baseType, bool definition)
{
    ATTRIBUTES &components = Child(instance, "components");
    for (const auto &[type, mode] : kLifetimeModes)
        if (type == baseType)
            Child(components, "lifetime.config").SetAttribute("mode", std::string_view(mode));

    // The seat and item behaviours offer their actions; an action the scripts changed keeps its distance.
    const auto offer = [&](const char *behavior, std::initializer_list<const char *> actions, float distance,
                           bool targetRange) {
        ATTRIBUTES *component = components.GetAttributeClass(behavior);
        if (component == nullptr)
            return;
        distance = Number(component, "config.distance", distance);
        ATTRIBUTES &list = Child(components, "interaction.actions");
        for (const char *name : actions)
        {
            const std::string command = fmt::format("{}.{}", behavior, name);
            json defaults = {{"enabled", true}, {"command", command}};
            if (targetRange)
                defaults["targetRange"] = true;
            MergeMissing(list, json{{name, defaults}});
            ATTRIBUTES &action = *list.GetAttributeClass(name);
            if (Text(&action, "command") == command)
                action.SetAttributeUseFloat("distance", distance);
        }
    };
    offer("hasitems", {"place", "take"}, 0.0f, false);
    offer("hasseats", {"sit", "stand"}, 2.0f, true);
    // A script behaviour offers one action that runs its onUse handler, with the settings its config names.
    if (ATTRIBUTES *script = components.GetAttributeClass("hasscript"))
    {
        ATTRIBUTES &use = Child(components, "interaction.actions.hasscript_use");
        SetText(use, "command", "hasscript.use");
        SetText(use, "scriptEnabled", Flag(script, "enabled", true) ? "1" : "0");
        for (const char *field : {"distance", "canUse", "onUse", "icon", "textFile", "textKey"})
            if (const ATTRIBUTES *value = script->FindAClass(script, fmt::format("config.{}", field).c_str());
                value && value->HasValue())
                SetText(use, field, value->GetValue());
    }

    for (const auto &type : ComponentTypes())
    {
        ATTRIBUTES *component = components.GetAttributeClass(type.key);
        if (component == nullptr)
            continue;
        json defaults = type.defaults;
        if (!definition)
            for (const auto &[field, policy] : type.fields)
            {
                if (policy == Field::State)
                    continue;
                defaults.erase(field);
                if (policy == Field::Definition)
                    DeleteChild(*component, field);
            }
        MergeMissing(*component, defaults);
    }
}

DynamicObjects::DynamicObjects(VSTRING_CODEC &codec, std::string location, const ObjectLibrary &library,
                               DynamicObjectsHost &host)
    : codec_(codec), location_(std::move(location)), library_(library), host_(host), records_(codec)
{
}

DynamicObjects::~DynamicObjects() = default;

std::string DynamicObjects::LightGroup(const std::string &model)
{
    const json *prefab = Prefab(model);
    if (prefab == nullptr)
        return {};
    const auto group = prefab->find("light_group");
    if (group != prefab->end())
    {
        if (!group->is_string())
        {
            spdlog::error("Dynamic objects: resource\\models\\object\\{}.json: light_group is not a text", model);
            return {};
        }
        return group->get<std::string>();
    }
    // A prefab without one: the light type its point light objects give in their glow ("PointLight" with
    // "fonar": {"light_type"}), as a chandelier names its candles' type on its candle object.
    std::set<std::string> types;
    if (const auto models = prefab->find("models"); models != prefab->end() && models->is_object())
        for (const auto &[name, object] : models->items())
            if (object.is_object() && object.value("PointLight", false))
                if (const json::json_pointer type("/fonar/light_type");
                    object.contains(type) && object.at(type).is_string())
                    types.insert(object.at(type).get<std::string>());
    if (types.size() > 1)
    {
        spdlog::error("Dynamic objects: resource\\models\\object\\{}.json: its point lights give {} light types "
                      "and no light_group chooses",
                      model, types.size());
        return {};
    }
    return types.empty() ? std::string() : *types.begin();
}

const json *DynamicObjects::Prefab(const std::string &model)
{
    const std::string key = AsciiLower(model);
    auto found = prefabs_.find(key);
    if (found == prefabs_.end())
    {
        std::unique_ptr<json> parsed;
        if (const auto text = host_.ReadPrefab(model))
        {
            json value = json::parse(*text, nullptr, false);
            if (value.is_object())
            {
                // The engine reads a seat behaviour's settings from its prefab, with the defaults it does not set.
                const json::json_pointer config("/behavior/components/hasseats/config");
                if (value.contains(config) && value.at(config).is_object())
                    for (const auto &[key, fallback] : FindComponentType("hasseats")->defaults.at("config").items())
                        if (!value.at(config).contains(key))
                            value.at(config)[key] = fallback;
                parsed = std::make_unique<json>(std::move(value));
            }
            else
                spdlog::error("Dynamic objects: resource\\models\\object\\{}.json is not a JSON object", model);
        }
        found = prefabs_.emplace(key, std::move(parsed)).first;
    }
    return found->second.get();
}

void DynamicObjects::AddPlacement(std::string_view container, const ObjectInstance &placement, entid_t model,
                                  const json *state)
{
    auto instance = std::make_unique<Instance>();
    instance->id = IsUuid(placement.locator)
                       ? AsciiLower(placement.locator)
                       : DynamicObjectId(location_, container, placement.group, placement.locator);
    if (FindById(instance->id) != nullptr)
    {
        spdlog::error("Dynamic objects: '{}:{}' of '{}' has the id {} of another object; left out", placement.group,
                      placement.locator, container, instance->id);
        return;
    }
    instance->prefab = placement.group;
    instance->model = placement.model;
    instance->entity = model;
    instance->transform = placement.transform;
    instance->position = glm::vec3(placement.transform[3]);
    Decompose(placement.transform, instance->rotation, instance->scale);
    for (const auto &locator : host_.ModelLocators(model))
        instance->locators.emplace(locator.name, locator.transform);
    instance->floor = host_.ModelFloor(model);

    ATTRIBUTES &record = records_.CreateAttribute(instance->id);
    SetText(record, "id", instance->id);
    SetText(record, "prefab", instance->prefab);
    SetVector(record, "position", instance->position);
    SetVector(record, "rotation", instance->rotation);
    SetVector(record, "scale", instance->scale);
    SetText(record, "model", instance->model);
    SetText(record, "location", location_);
    SetText(record, "runtimeOnlyPlacement", "1");
    SetText(record, "loaded", "1");
    SetText(record, "busy", "0");
    if (const json *prefab = Prefab(instance->model))
        if (const auto components = prefab->find("behavior"); components != prefab->end() && components->is_object())
            if (const auto found = components->find("components"); found != components->end())
                JsonToAttributes(*found, Child(record, "components"));
    if (state != nullptr)
        OverlayJson(*state, record);
    ConfigureDynamicObjectComponents(record, -1);
    DeleteChild(Child(record, "components"), "lifetime"); // a placement lives as long as its container
    instance->record = &record;
    instances_.push_back(std::move(instance));
}

void DynamicObjects::RemoveModels(const std::vector<entid_t> &models)
{
    std::erase_if(instances_, [&](const std::unique_ptr<Instance> &instance) {
        if (std::ranges::find(models, instance->entity) == models.end())
            return false;
        for (const auto &[seat, actor] : instance->occupants)
        {
            seated_.erase(actor);
            std::erase(transitions_, actor);
        }
        records_.DeleteAttributeClassX(instance->record);
        return true;
    });
}

void DynamicObjects::DropLoadLifetimeRecords()
{
    ATTRIBUTES &records = host_.CreatedRecords();
    std::vector<ATTRIBUTES *> dropped;
    for (size_t n = 0; n < records.GetAttributesNum(); ++n)
    {
        ATTRIBUTES *record = records.GetAttributeClass(static_cast<uint32_t>(n));
        if (Flag(record, "components.lifetime.enabled", true) &&
            Text(record, "components.lifetime.config.mode") == "load")
            dropped.push_back(record);
        else if (!Flag(record, "removed", false))
            spdlog::warn("Dynamic objects: created object {} ('{}', lifetime '{}') is not placed again",
                         record->GetThisName(), Text(record, "prefab"),
                         Text(record, "components.lifetime.config.mode"));
    }
    for (ATTRIBUTES *record : dropped)
        records.DeleteAttributeClassX(record);
}

int32_t DynamicObjects::Create(ATTRIBUTES &data)
{
    const std::string prefab = Text(&data, "prefab");
    if (prefab.empty())
    {
        Fail(data, "invalid_request", "prefab");
        return 0;
    }
    const auto model = library_.models.find(AsciiLower(prefab));
    if (model == library_.models.end())
    {
        Fail(data, "prefab_not_found", prefab);
        return 0;
    }
    std::array<glm::vec3, 3> place;
    const std::array<const char *, 3> names{"position", "rotation", "scale"};
    for (size_t i = 0; i < names.size(); ++i)
    {
        const auto vector = ReadVector(data, names[i]);
        if (!vector)
        {
            Fail(data, "invalid_transform", names[i]);
            return 0;
        }
        place[i] = *vector;
    }
    // Caribbean Legend's limits of a dynamic object's scale.
    if (glm::any(glm::lessThan(place[2], glm::vec3(0.001f))) ||
        glm::any(glm::greaterThan(place[2], glm::vec3(1000.0f))))
    {
        Fail(data, "invalid_transform", "scale");
        return 0;
    }

    const std::string id = RandomUuid();
    ATTRIBUTES &records = host_.CreatedRecords();
    ATTRIBUTES &record = records.CreateAttribute(id);
    record = data.Copy();
    for (const char *transient : {"error", "errorDetails", "placement", "behaviorDefinition"})
        DeleteChild(record, transient);
    SetText(record, "id", id);
    SetText(record, "location", location_);
    const auto prepared = host_.Prepare(record);
    if (!prepared || !*prepared)
    {
        const std::string error = Text(&record, "error");
        records.DeleteAttributeClassX(&record);
        if (!prepared)
            Fail(data, "handler_missing", "DynamicObject_Prepare");
        else
            Fail(data, error.empty() ? "condition_rejected" : error);
        return 0;
    }
    auto instance = std::make_unique<Instance>();
    instance->id = id;
    instance->prefab = prefab;
    instance->model = model->second;
    instance->position = place[0];
    instance->rotation = place[1];
    instance->scale = place[2];
    instance->transform = Compose(place[0], place[1], place[2]);
    const auto entity = host_.CreateModel(prefab, instance->model, instance->transform);
    if (!entity)
    {
        records.DeleteAttributeClassX(&record);
        Fail(data, "model_create_failed", instance->model);
        return 0;
    }
    instance->entity = *entity;
    for (const auto &locator : host_.ModelLocators(*entity))
        instance->locators.emplace(locator.name, locator.transform);
    instance->floor = host_.ModelFloor(*entity);

    SetText(record, "prefab", prefab);
    SetVector(record, "position", instance->position);
    SetVector(record, "rotation", instance->rotation);
    SetVector(record, "scale", instance->scale);
    SetText(record, "model", instance->model);
    SetText(record, "loaded", "1");
    SetText(record, "busy", "0");
    if (const json *definition = Prefab(instance->model))
        if (const auto behavior = definition->find("behavior"); behavior != definition->end() && behavior->is_object())
            if (const auto found = behavior->find("components"); found != behavior->end())
                MergeMissing(Child(record, "components"), *found);
    ConfigureDynamicObjectComponents(record, -1);
    instance->record = &record;
    instances_.push_back(std::move(instance));
    SetText(data, "id", id);
    return 1;
}

DynamicObjects::Instance *DynamicObjects::FindById(std::string_view id)
{
    for (const auto &instance : instances_)
        if (iEquals(instance->id, id))
            return instance.get();
    return nullptr;
}

DynamicObjects::Instance *DynamicObjects::Find(ATTRIBUTES *record, ATTRIBUTES &data)
{
    if (record != nullptr)
    {
        for (const auto &instance : instances_)
            if (instance->record == record)
                return instance.get();
        return nullptr;
    }
    return FindById(Text(&data, "id"));
}

void DynamicObjects::Describe(const Instance &instance, ATTRIBUTES &into) const
{
    SetText(into, "id", instance.id);
    SetText(into, "prefab", instance.prefab);
    SetVector(into, "position", instance.position);
    SetVector(into, "rotation", instance.rotation);
    SetVector(into, "scale", instance.scale);
}

ATTRIBUTES *DynamicObjects::Record(std::string_view id, ATTRIBUTES *data)
{
    if (data)
        ClearError(*data);
    if (Instance *instance = FindById(id))
        return instance->record;
    if (data)
        Fail(*data, "object_not_found", id);
    return nullptr;
}

std::optional<entid_t> DynamicObjects::Entity(std::string_view id, ATTRIBUTES *record, ATTRIBUTES *data)
{
    ATTRIBUTES scratch(codec_);
    ATTRIBUTES &errors = data ? *data : scratch;
    ClearError(errors);
    Instance *instance = nullptr;
    if (record)
        instance = Find(record, errors);
    else if (!id.empty())
        instance = FindById(id);
    else
    {
        Fail(errors, "invalid_request", "id");
        return std::nullopt;
    }
    if (instance && host_.ModelAlive(instance->entity))
        return instance->entity;
    Fail(errors, "object_not_found", id);
    return std::nullopt;
}

bool DynamicObjects::OfferCheck(Instance &owner, ATTRIBUTES &action, const DynamicObjectActor &actor,
                                ATTRIBUTES &result)
{
    const std::string command = Text(&action, "command");
    if (const auto dot = command.find('.'); dot != std::string::npos)
    {
        const std::string behavior = command.substr(0, dot);
        const ATTRIBUTES *components = owner.record->GetAttributeClass("components");
        const ComponentType *type = FindComponentType(behavior);
        const auto available = [&](const char *key) {
            const ATTRIBUTES *component = components ? components->GetAttributeClass(key) : nullptr;
            return component != nullptr && Flag(component, "enabled", true);
        };
        if (!available(behavior.c_str()) || (type && type->dependency && !available(type->dependency)))
        {
            Fail(result, "behavior_unavailable", behavior);
            return false;
        }
    }
    if (owner.record->GetAttributeClass("position") == nullptr)
    {
        Fail(result, "invalid_transform", "Missing vector: position");
        return false;
    }
    const glm::vec3 position(Number(owner.record, "position.x", 0.0f), Number(owner.record, "position.y", 0.0f),
                             Number(owner.record, "position.z", 0.0f));
    const float distance = Number(&action, "distance", 2.0f);
    const glm::vec3 offset = actor.position - position;
    if (!Flag(&action, "targetRange", false) && (distance < 0.0f || glm::dot(offset, offset) > distance * distance))
    {
        Fail(result, "out_of_range");
        return false;
    }
    const auto offered = host_.CanOfferInteractionAt(*owner.record, action.GetThisName(), actor, result);
    if (!offered)
    {
        Fail(result, "handler_missing", "DynamicObject_CanOfferInteractionAt");
        return false;
    }
    if (!*offered)
    {
        if (Text(&result, "error").empty())
            Fail(result, "condition_rejected");
        return false;
    }
    ClearError(result);
    return true;
}

const json *DynamicObjects::SeatConfig(const Instance &instance)
{
    const json *prefab = Prefab(instance.model);
    if (prefab == nullptr)
        return nullptr;
    const json::json_pointer path("/behavior/components/hasseats/config");
    return prefab->contains(path) && prefab->at(path).is_object() ? &prefab->at(path) : nullptr;
}

namespace
{
// The point `distance` in front of a seat (its +Z, level), on the floor under the furniture: where one walks to before
// sitting down, or where the sitting down starts.
std::optional<glm::vec3> InFrontOfSeat(const glm::mat4 &seat, float distance, float floor)
{
    const glm::vec2 facing(seat[2].x, seat[2].z);
    const float length = glm::length(facing);
    if (!std::isfinite(length) || length <= 1e-4f || !std::isfinite(distance) || distance < 0.0f)
        return std::nullopt;
    const glm::vec2 step = facing * (distance / length);
    const glm::vec3 point(seat[3].x + step.x, floor, seat[3].z + step.y);
    if (!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z))
        return std::nullopt;
    return point;
}
} // namespace

bool DynamicObjects::SeatWithin(Instance &instance, const glm::vec3 &at, float radius)
{
    const json *config = SeatConfig(instance);
    if (config == nullptr || !config->contains("seats") || !config->at("seats").is_object())
        return false;
    for (const auto &[seat, description] : config->at("seats").items())
        if (const auto locator = instance.locators.find(seat); locator != instance.locators.end())
        {
            const glm::vec3 offset = glm::vec3((instance.transform * locator->second)[3]) - at;
            if (glm::dot(offset, offset) <= radius * radius)
                return true;
        }
    return false;
}

bool DynamicObjects::Approach(Instance &instance, const json &config, const glm::mat4 &world,
                              const DynamicObjectActor &actor, ATTRIBUTES &data, ATTRIBUTES &context)
{
    const float floor = instance.floor.value_or(instance.position.y);
    auto approach = InFrontOfSeat(world, config.value("approachDistance", 0.8f), floor);
    if (!approach)
        return false;
    const bool initial = Flag(&data, "initialPlacement", false);
    // A walker who claimed this seat is already in front of it: on the patch and near enough, no path asked.
    const bool ambient = Flag(&data, "ambientRest", false);
    const bool reachable =
        !initial &&
        (ambient ? host_.OnPatch(actor, *approach) &&
                       glm::dot(*approach - actor.position, *approach - actor.position) <= kRestArrival * kRestArrival
                 : host_.Reachable(actor, *approach));
    if (!initial && !reachable)
        return false;
    ATTRIBUTES &way = Child(context, "approach");
    way.SetAttributeUseFloat("time", host_.Time());
    way.SetAttributeUseFloat("stopRadius", 0.3f);
    way.SetAttributeUseFloat("heightTolerance", actor.height);
    SetText(way, "reachable", reachable ? "1" : "0");
    SetVector(way, "position", *approach);
    const auto start = InFrontOfSeat(world, config.value("sitStartDistance", 0.25f), floor);
    if (!start)
        return false;
    SetVector(Child(context, "sitStart"), "position", *start);
    return true;
}

bool DynamicObjects::SeatCandidate(Instance &instance, const std::string &seat, const glm::mat4 &world,
                                   const DynamicObjectActor &actor, bool stand, ATTRIBUTES &data, ATTRIBUTES &chosen)
{
    // Sitting down takes a free seat and an actor who sits nowhere; standing up, the actor's own seat.
    const auto occupant = instance.occupants.find(seat);
    if (stand ? occupant == instance.occupants.end() || occupant->second != actor.variable
              : occupant != instance.occupants.end() || seated_.contains(actor.variable))
        return false;
    ATTRIBUTES context = data.Copy();
    SetText(context, "seatId", seat);
    glm::vec3 rotation, scale;
    Decompose(world, rotation, scale);
    SetVector(context, "position", glm::vec3(world[3]));
    SetVector(context, "rotation", rotation);
    const json &config = *SeatConfig(instance);
    if (!stand && !Approach(instance, config, world, actor, data, context))
        return false;
    if (const json::json_pointer name("/seats/" + seat + "/name"); config.contains(name))
        SetText(context, "seatName", config.at(name).get<std::string>());
    const auto accepted = host_.Check(stand ? "DynamicObject_HasSeatsCanStand" : "DynamicObject_HasSeatsCanSit",
                                      *instance.record, context);
    if (!accepted.value_or(false))
        return false;
    chosen = std::move(context);
    return true;
}

bool DynamicObjects::ChooseSeat(Instance &instance, ATTRIBUTES &data, bool stand)
{
    ClearError(data);
    const ATTRIBUTES *component = instance.record->FindAClass(instance.record, "components.hasseats");
    if (component == nullptr || !Flag(component, "enabled", true))
    {
        Fail(data, "behavior_unavailable", "hasseats");
        return false;
    }
    const ATTRIBUTES *actorAttribute = data.GetAttributeClass("actor");
    DATA *variable = actorAttribute ? actorAttribute->GetReference() : nullptr;
    const auto found = variable ? host_.Actor(variable) : std::nullopt;
    if (!found)
    {
        Fail(data, "actor_unavailable");
        return false;
    }
    // A walker resting sits only on the seat he claimed; any other answer is a plain no.
    const bool ambient = Flag(&data, "ambientRest", false);
    if (ambient)
    {
        const RestClaim *claim =
            Claimed(variable, static_cast<int32_t>(Number(&data, "claimToken", 0.0f)), host_.Time());
        if (claim == nullptr || claim->owner != instance.id || claim->seat != Text(&data, "seatId"))
            return false;
    }
    const json *config = SeatConfig(instance);
    if (config == nullptr || !config->contains("seats") || !config->at("seats").is_object())
    {
        Fail(data, "slot_not_found");
        return false;
    }
    const json &seats = config->at("seats");
    const std::string wanted = Text(&data, "seatId");
    if (!wanted.empty() && !seats.contains(wanted))
    {
        Fail(data, "slot_not_found", wanted);
        return false;
    }

    if (const json *animations = config->contains("animations") ? &config->at("animations") : nullptr)
        JsonToAttributes(*animations, Child(data, "animations"));
    for (const char *blend : {"enter", "exit"})
        if (config->contains(blend))
            JsonToAttributes(config->at(blend), Child(data, blend));
    for (const char *key : stand ? std::initializer_list<const char *>{"canStand", "stand"}
                                 : std::initializer_list<const char *>{"canSit", "sit"})
    {
        std::string value = Text(component, key);
        if (value.empty() && (key == std::string_view("sit") || key == std::string_view("stand")))
            value = stand ? "DynamicObject_HasSeats_DefaultStand" : "DynamicObject_HasSeats_DefaultSit";
        if (!value.empty())
            SetText(data, key, value);
    }

    const float radius = !stand && !ambient && !Flag(&data, "initialPlacement", false)
                             ? config->value("distance", 2.0f)
                             : std::numeric_limits<float>::max();
    const DynamicObjectActor &actor = *found;
    std::optional<ATTRIBUTES> best;
    std::string bestSeat;
    float bestDistance = 0.0f;
    for (const auto &[seat, description] : seats.items())
    {
        if (!wanted.empty() && seat != wanted)
            continue;
        const auto locator = instance.locators.find(seat);
        if (locator == instance.locators.end())
            continue;
        if (instance.record->FindAClass(instance.record,
                                        fmt::format("components.hasseats.state.seats.{}.offset", seat).c_str()))
            ReportNotImplemented("seat offsets of dynamic objects", kWithoutDynamicObjects);
        const glm::mat4 world = instance.transform * locator->second;
        const glm::vec3 offset = glm::vec3(world[3]) - actor.position;
        const float distance = glm::dot(offset, offset);
        if (distance > radius * radius ||
            (best && (distance > bestDistance || (distance == bestDistance && seat > bestSeat))))
            continue;
        ATTRIBUTES chosen(codec_);
        if (!SeatCandidate(instance, seat, world, actor, stand, data, chosen))
            continue;
        best = std::move(chosen);
        bestSeat = seat;
        bestDistance = distance;
    }
    if (!best)
    {
        Fail(data, "no_suitable_slot");
        return false;
    }
    data = std::move(*best);
    ClearError(data);
    return true;
}

bool DynamicObjects::Interactions(Instance &owner, const DynamicObjectActor &actor, ATTRIBUTES &data)
{
    ClearError(data);
    SetText(data, "count", "0");
    SetText(data, "ownerId", owner.id);
    DeleteChild(data, "items");
    ATTRIBUTES &items = data.CreateAttribute("items");
    if (!host_.ModelAlive(owner.entity))
    {
        Fail(data, "object_not_found", owner.id);
        return false;
    }
    ATTRIBUTES *actions = owner.record->FindAClass(owner.record, "components.interaction.actions");
    size_t count = 0;
    for (size_t n = 0; actions && n < actions->GetAttributesNum(); ++n)
    {
        ATTRIBUTES &action = *actions->GetAttributeClass(static_cast<uint32_t>(n));
        const std::string command = Text(&action, "command");
        ATTRIBUTES check(codec_);
        ATTRIBUTES context(codec_);
        if (command == "hasseats.sit" || command == "hasseats.stand")
        {
            const json *config = SeatConfig(owner);
            const float radius = config ? config->value("distance", 2.0f) : 2.0f;
            if (command == "hasseats.sit" && !SeatWithin(owner, actor.position, radius))
                continue;
            if (!OfferCheck(owner, action, actor, check))
                continue;
            context.CreateAttribute("actor").SetReference(actor.variable);
            if (!ChooseSeat(owner, context, command == "hasseats.stand"))
                continue;
        }
        else if (command.starts_with("hasitems."))
        {
            ReportNotImplemented(fmt::format("dynamic object action '{}'", command), kWithoutDynamicObjects);
            continue;
        }
        else if (!OfferCheck(owner, action, actor, check))
            continue;
        ATTRIBUTES &item = items.CreateAttribute(fmt::format("item{}", count++));
        const auto dot = command.find('.');
        SetText(item, "ownerId", owner.id);
        SetText(item, "behavior", command.empty() ? "interaction" : command.substr(0, dot));
        SetText(item, "action", action.GetThisName());
        SetText(item, "command", command);
        if (command == "hasscript.use")
        {
            SetText(data, "hasScriptOffer", "1");
            SetText(item, "icon", std::to_string(static_cast<int32_t>(Number(&action, "icon", -1.0f))));
            for (const char *field : {"textFile", "textKey"})
                if (const std::string text = Text(&action, field); !text.empty())
                    SetText(item, field, text);
        }
        if (action.GetAttributeClass("priority"))
            SetText(item, "priority", std::to_string(static_cast<int32_t>(Number(&action, "priority", 0.0f))));
        for (const char *field : {"slotId", "slotName", "objectId", "seatId", "seatName"})
            if (const ATTRIBUTES *value = context.GetAttributeClass(field); value && value->HasValue())
                SetText(item, field, value->GetValue());
    }
    SetText(data, "count", std::to_string(count));
    return true;
}

int32_t DynamicObjects::Nearest(ATTRIBUTES &data)
{
    SetText(data, "ownerId", "");
    ClearError(data);
    SetText(data, "count", "0");
    DeleteChild(data, "items");
    const auto actor = host_.Player();
    if (!actor)
    {
        Fail(data, "actor_unavailable");
        return 0;
    }
    if (const auto seated = seated_.find(actor->variable); seated != seated_.end())
    {
        // A seated actor is offered what his seat offers (standing up), wherever the nearest object is.
        ATTRIBUTES offers(codec_);
        if (!Interactions(*seated->second.instance, *actor, offers) || Number(&offers, "count", 0.0f) <= 0.0f)
            return 0;
        data = std::move(offers);
        return 1;
    }
    std::optional<ATTRIBUTES> best;
    float bestDistance = 0.0f;
    for (const auto &instance : instances_)
    {
        const glm::vec3 offset = actor->position - instance->position;
        const float distance = glm::dot(offset, offset);
        if (best && distance >= bestDistance)
            continue;
        const ATTRIBUTES *actions = instance->record->FindAClass(instance->record, "components.interaction.actions");
        if (actions == nullptr || actions->GetAttributesNum() == 0)
            continue;
        ATTRIBUTES candidate(codec_);
        if (!Interactions(*instance, *actor, candidate) || Number(&candidate, "count", 0.0f) <= 0.0f)
            continue;
        best = candidate.Copy();
        bestDistance = distance;
    }
    if (!best)
        return 0;
    for (size_t n = 0; n < best->GetAttributesNum(); ++n)
    {
        const ATTRIBUTES *child = best->GetAttributeClass(static_cast<uint32_t>(n));
        DeleteChild(data, child->GetThisName());
        data.CreateAttribute(child->GetThisName()) = child->Copy();
    }
    return 1;
}

void DynamicObjects::Release(DATA *actor)
{
    const auto seated = seated_.find(actor);
    if (seated == seated_.end())
        return;
    seated->second.instance->occupants.erase(seated->second.seat);
    seated_.erase(seated);
    std::erase(transitions_, actor);
}

bool DynamicObjects::SitOrStand(Instance &owner, ATTRIBUTES &data, bool stand)
{
    if (!ChooseSeat(owner, data, stand))
        return false;
    DATA *actor = data.GetAttributeClass("actor")->GetReference();
    if (!stand)
    {
        const std::string seat = Text(&data, "seatId");
        owner.occupants[seat] = actor;
        seated_[actor] = {&owner, seat};
    }
    const auto done =
        host_.Check(stand ? "DynamicObject_HasSeatsStand" : "DynamicObject_HasSeatsSit", *owner.record, data);
    if (!done.value_or(false))
    {
        // Standing up keeps the seat: the scripts release it at the end of their transition (seat_release).
        if (!stand)
            Release(actor);
        if (Text(&data, "error").empty())
            Fail(data, done ? "handler_rejected" : "handler_missing");
        return false;
    }
    if (std::ranges::find(transitions_, actor) == transitions_.end())
        transitions_.push_back(actor);
    return true;
}

int32_t DynamicObjects::Command(Instance &owner, ATTRIBUTES &data)
{
    const std::string command = Text(&data, "command");
    const auto dot = command.find('.');
    bool accepted = false;
    if (dot == std::string::npos)
        Fail(data, "invalid_command", command);
    else if (command == "hasseats.sit" || command == "hasseats.stand")
        accepted = SitOrStand(owner, data, command == "hasseats.stand");
    else
    {
        ReportNotImplemented(fmt::format("dynamic object command '{}'", command), kWithoutDynamicObjects);
        Fail(data, "unknown_command", command);
    }
    SetText(data, "status", accepted ? "completed" : "rejected");
    SetText(data, "reason", accepted ? std::string() : Text(&data, "error"));
    SetText(data, "operation", accepted ? "1" : "0");
    return accepted ? 1 : 0;
}

int32_t DynamicObjects::Execute(Instance &owner, ATTRIBUTES &data)
{
    ATTRIBUTES *selection = data.GetAttributeClass("selection");
    if (selection == nullptr)
    {
        Fail(data, "selection_missing");
        return 0;
    }
    const std::string actionName = Text(selection, "action");
    if (Text(selection, "ownerId") != owner.id || actionName.empty())
    {
        Fail(data, "stale_selection");
        return 0;
    }
    ATTRIBUTES *action =
        owner.record->FindAClass(owner.record, ("components.interaction.actions." + actionName).c_str());
    if (action == nullptr)
    {
        Fail(data, "action_not_found", actionName);
        return 0;
    }
    const std::string command = Text(action, "command");
    const std::string behavior = command.empty() ? "interaction" : command.substr(0, command.find('.'));
    if (Text(selection, "command") != command || Text(selection, "behavior") != behavior)
    {
        Fail(data, "stale_selection");
        return 0;
    }
    const ATTRIBUTES *actorAttribute = data.GetAttributeClass("actor");
    DATA *actor = actorAttribute ? actorAttribute->GetReference() : nullptr;
    if (actor == nullptr)
    {
        Fail(data, "actor_unavailable");
        return 0;
    }
    if (data.GetAttributeClass("actorPosition") == nullptr)
    {
        Fail(data, "actor_position_unavailable");
        return 0;
    }
    const DynamicObjectActor who{actor,
                                 {Number(&data, "actorPosition.x", 0.0f), Number(&data, "actorPosition.y", 0.0f),
                                  Number(&data, "actorPosition.z", 0.0f)}};
    if (!OfferCheck(owner, *action, who, data))
        return 0;

    ATTRIBUTES context(codec_);
    if (const ATTRIBUTES *args = data.GetAttributeClass("args"))
        context = args->Copy();
    SetText(context, "action", actionName);
    SetText(context, "behavior", behavior);
    context.CreateAttribute("actor").SetReference(actor);
    if (command == "hasseats.sit" || command == "hasseats.stand")
    {
        const std::string seat = Text(selection, "seatId");
        if (seat.empty())
        {
            Fail(data, "slot_not_found");
            return 0;
        }
        SetText(context, "seatId", seat);
    }
    else if (command.starts_with("hasitems."))
    {
        ReportNotImplemented(fmt::format("dynamic object action '{}'", command), kWithoutDynamicObjects);
        Fail(data, "behavior_unavailable", "hasitems");
        return 0;
    }
    SetText(*owner.record, "busy", "1");
    const auto ran = host_.Check("DynamicObject_RunInteraction", *owner.record, context);
    SetText(*owner.record, "busy", "0");
    if (!ran)
    {
        Fail(data, "handler_missing", "DynamicObject_RunInteraction");
        return 0;
    }
    if (!*ran)
    {
        const std::string error = Text(&context, "error");
        Fail(data, error.empty() ? "handler_rejected" : error, Text(&context, "errorDetails"));
        return 0;
    }
    ClearError(data);
    return 1;
}

const DynamicObjects::RestClaim *DynamicObjects::Claimed(DATA *actor, int32_t token, float now)
{
    const auto found = claims_.find(actor);
    if (found == claims_.end() || token == 0 || found->second.token != token || now >= found->second.expires)
        return nullptr;
    // The seat must still be there and free.
    Instance *owner = FindById(found->second.owner);
    if (owner == nullptr || !host_.ModelAlive(owner->entity) || owner->occupants.contains(found->second.seat))
        return nullptr;
    return &found->second;
}

int32_t DynamicObjects::Claim(const DynamicObjectActor &actor, float now)
{
    std::erase_if(claims_, [&](const auto &entry) { return entry.second.expires <= now; });
    if (!std::isfinite(now) || now < nextSearch_ || claims_.contains(actor.variable) ||
        claims_.size() >= kRestClaimsAtOnce)
        return 0;
    nextSearch_ = now + kRestSearchPeriod;
    std::optional<RestClaim> best;
    float bestDistance = kRestReach * kRestReach;
    for (const auto &instance : instances_)
    {
        const ATTRIBUTES *component = instance->record->FindAClass(instance->record, "components.hasseats");
        const json *config = SeatConfig(*instance);
        if (component == nullptr || !Flag(component, "enabled", true) || !host_.ModelAlive(instance->entity) ||
            config == nullptr || !config->contains("seats") || !config->at("seats").is_object())
            continue;
        for (const auto &[seat, description] : config->at("seats").items())
        {
            const auto locator = instance->locators.find(seat);
            if (locator == instance->locators.end() || instance->occupants.contains(seat))
                continue;
            const auto approach =
                InFrontOfSeat(instance->transform * locator->second, config->value("approachDistance", 0.8f),
                              instance->floor.value_or(instance->position.y));
            if (!approach || std::fabs(actor.position.y - approach->y) > kRestLevel)
                continue;
            const float distance = glm::dot(*approach - actor.position, *approach - actor.position);
            if (!std::isfinite(distance) || distance > bestDistance)
                continue;
            if (best && distance == bestDistance && std::tie(best->owner, best->seat) < std::tie(instance->id, seat))
                continue;
            if (std::ranges::any_of(claims_, [&](const auto &entry) {
                    return entry.second.owner == instance->id && entry.second.seat == seat;
                }))
                continue;
            best = RestClaim{0, instance->id, seat, *approach, now + kRestClaimLife};
            bestDistance = distance;
        }
    }
    if (!best)
        return 0;
    if (++lastToken_ == 0)
        lastToken_ = 1;
    best->token = lastToken_;
    claims_[actor.variable] = *best;
    return best->token;
}

int32_t DynamicObjects::Rest(std::string_view action, ATTRIBUTES &data)
{
    const ATTRIBUTES *actorAttribute = data.GetAttributeClass("actor");
    DATA *variable = actorAttribute ? actorAttribute->GetReference() : nullptr;
    const auto actor = variable ? host_.Actor(variable) : std::nullopt;
    if (!actor)
    {
        Fail(data, "actor_unavailable");
        return 0;
    }
    const float now = host_.Time();
    int32_t token = static_cast<int32_t>(Number(&data, "claimToken", 0.0f));
    if (action == "seat_rest_release")
    {
        if (const auto found = claims_.find(variable); found != claims_.end() && found->second.token == token)
            claims_.erase(found);
        return 1;
    }
    if (action == "seat_rest_claim")
    {
        token = Claim(*actor, now);
        if (token == 0)
            return 0;
        SetText(data, "claimToken", std::to_string(token));
    }
    const RestClaim *claim = Claimed(variable, token, now);
    if (claim == nullptr)
        return 0;
    SetText(data, "ownerId", claim->owner);
    SetText(data, "seatId", claim->seat);
    SetVector(data, "approach", claim->approach);
    if (action != "seat_rest_arrive")
        return 1;
    Instance *owner = FindById(claim->owner);
    const glm::vec3 offset = actor->position - claim->approach;
    int32_t seated = 0;
    if (glm::dot(offset, offset) <= kRestArrival * kRestArrival)
    {
        ATTRIBUTES context(codec_);
        context.CreateAttribute("actor").SetReference(variable);
        SetText(context, "seatId", claim->seat);
        SetText(context, "ambientRest", "1");
        SetText(context, "claimToken", std::to_string(token));
        seated = SitOrStand(*owner, context, false) ? 1 : 0;
    }
    claims_.erase(variable);
    return seated;
}

void DynamicObjects::Tick(bool seated)
{
    // A session the scripts no longer advance (seated, or ended) leaves the list; the scripts release its seat. Their
    // update may change the list itself (seat_release, a new sit, abort_seat_sessions): the tick walks a copy. The
    // seated ones are ticked too when `seated` (Caribbean Legend's idle-seat tick: a resting walker's time runs out).
    std::vector<DATA *> ticking = transitions_;
    if (seated)
        for (const auto &[actor, seat] : seated_)
            if (std::ranges::find(ticking, actor) == ticking.end())
                ticking.push_back(actor);
    for (DATA *actor : ticking)
    {
        if (std::ranges::find(transitions_, actor) == transitions_.end() && !seated_.contains(actor))
            continue; // released by an earlier update of this tick
        const bool moving = host_.UpdateSeatSession(actor, host_.Time()).value_or(false);
        const bool listed = std::ranges::find(transitions_, actor) != transitions_.end();
        if (!moving)
            std::erase(transitions_, actor);
        else if (!listed)
            transitions_.push_back(actor);
    }
}

int32_t DynamicObjects::Request(std::string_view action, ATTRIBUTES &data, ATTRIBUTES *record)
{
    ClearError(data);
    if (action == "status")
    {
        SetText(data, "ready", "1");
        SetText(data, "blocked", "0");
        SetText(data, "busy", "0");
        SetText(data, "dirty", "0");
        SetText(data, "location", location_);
        SetText(data, "path", "");
        SetText(data, "status", "");
        return 1;
    }
    if (action == "library")
    {
        size_t n = 0;
        for (const auto &[id, model] : library_.entries)
        {
            ATTRIBUTES &item = data.CreateAttribute(fmt::format("item{}", n++));
            SetText(item, "id", id);
            SetText(item, "model", model);
        }
        SetText(data, "count", std::to_string(n));
        return 1;
    }
    if (action == "prefab")
    {
        const std::string id = Text(&data, "prefab");
        if (id.empty())
        {
            Fail(data, "invalid_request", "prefab");
            return 0;
        }
        const auto model = library_.models.find(AsciiLower(id));
        const json *prefab = model == library_.models.end() ? nullptr : Prefab(model->second);
        if (prefab == nullptr)
        {
            Fail(data, "prefab_not_found", id);
            return 0;
        }
        SetText(data, "id", id);
        SetText(data, "model", model->second);
        SetText(data, "behaviorDefinition", "1");
        if (const auto behavior = prefab->find("behavior"); behavior != prefab->end() && behavior->is_object())
            if (const auto found = behavior->find("components"); found != behavior->end())
                JsonToAttributes(*found, Child(data, "components"));
        ConfigureDynamicObjectComponents(data, -1, true);
        return 1;
    }
    if (action == "list_loaded")
    {
        size_t n = 0;
        for (const auto &instance : instances_)
            Describe(*instance, data.CreateAttribute(fmt::format("item{}", n++)));
        SetText(data, "count", std::to_string(n));
        return 1;
    }
    if (action == "interaction")
        return Nearest(data);
    if (action == "create")
        return Create(data);
    if (action == "abort_seat_sessions")
    {
        AbortSeatSessions();
        return 1;
    }
    if (action == "seat_rest_claim" || action == "seat_rest_query" || action == "seat_rest_arrive" ||
        action == "seat_rest_release")
        return Rest(action, data);
    if (action == "execute_interaction" || action == "command" || action == "seat_query" || action == "seat_release")
    {
        Instance *instance = Find(record, data);
        if (instance == nullptr || !host_.ModelAlive(instance->entity))
        {
            Fail(data, "object_not_found", Text(&data, "id"));
            return 0;
        }
        if (action == "execute_interaction")
            return Execute(*instance, data);
        if (action == "command")
            return Command(*instance, data);
        const ATTRIBUTES *actorAttribute = data.GetAttributeClass("actor");
        DATA *actor = actorAttribute ? actorAttribute->GetReference() : nullptr;
        const auto occupant = instance->occupants.find(Text(&data, "seatId"));
        const bool held = actor != nullptr && occupant != instance->occupants.end() && occupant->second == actor;
        if (action == "seat_release" && held)
            Release(actor);
        return action == "seat_release" || held ? 1 : 0;
    }
    if (action.starts_with("seats_"))
    {
        Instance *instance = Find(record, data);
        if (instance == nullptr || !host_.ModelAlive(instance->entity))
        {
            Fail(data, "object_not_found", Text(&data, "id"));
            return 0;
        }
        if (action == "seats_can_sit" || action == "seats_can_stand")
            return ChooseSeat(*instance, data, action == "seats_can_stand") ? 1 : 0;
        const json *config = SeatConfig(*instance);
        if (action == "seats_animations")
        {
            if (config == nullptr || !config->contains("animations"))
            {
                Fail(data, "behavior_unavailable", "hasseats");
                return 0;
            }
            JsonToAttributes(config->at("animations"), Child(data, "animations"));
            return 1;
        }
        if (action == "seats_describe")
        {
            if (config == nullptr || !config->contains("seats") || !config->at("seats").is_object())
            {
                Fail(data, "behavior_unavailable", "hasseats");
                return 0;
            }
            size_t n = 0;
            for (const auto &[seat, description] : config->at("seats").items())
            {
                const auto locator = instance->locators.find(seat);
                if (locator == instance->locators.end())
                    continue;
                const glm::mat4 world = instance->transform * locator->second;
                const auto approach = InFrontOfSeat(world, config->value("approachDistance", 0.8f),
                                                    instance->floor.value_or(instance->position.y));
                if (!approach)
                    continue;
                ATTRIBUTES &item = data.CreateAttribute(fmt::format("item{}", n++));
                SetText(item, "seatId", seat);
                SetText(item, "occupied", instance->occupants.contains(seat) ? "1" : "0");
                SetVector(item, "position", glm::vec3(world[3]));
                SetVector(item, "approach", *approach);
            }
            SetText(data, "count", std::to_string(n));
            return 1;
        }
    }
    if (action == "get" || action == "exists" || action == "interactions")
    {
        Instance *instance = Find(record, data);
        const bool alive = instance != nullptr && host_.ModelAlive(instance->entity);
        if (action == "exists")
            return alive ? 1 : 0;
        if (!alive)
        {
            Fail(data, "object_not_found", instance ? instance->id : Text(&data, "id"));
            return 0;
        }
        if (action == "get")
        {
            Describe(*instance, data);
            return 1;
        }
        ATTRIBUTES *actorAttribute = data.GetAttributeClass("actor");
        DATA *actor = actorAttribute ? actorAttribute->GetReference() : nullptr;
        if (actor == nullptr)
        {
            Fail(data, "actor_unavailable");
            return 0;
        }
        if (data.GetAttributeClass("actorPosition") == nullptr)
        {
            Fail(data, "actor_position_unavailable");
            return 0;
        }
        const DynamicObjectActor who{actor,
                                     {Number(&data, "actorPosition.x", 0.0f), Number(&data, "actorPosition.y", 0.0f),
                                      Number(&data, "actorPosition.z", 0.0f)}};
        return Interactions(*instance, who, data) ? 1 : 0;
    }
    ReportNotImplemented(fmt::format("dynamic object request '{}'", action), kWithoutDynamicObjects);
    Fail(data, "unknown_operation", action);
    return 0;
}

} // namespace storm::location

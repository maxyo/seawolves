#include "island_town.hpp"

#include "core.h"
#include "geometry.h"
#include "loading_transaction.hpp"
#include "object_container.hpp"
#include "shared/messages.h"
#include "string_compare.hpp"

#include <spdlog/spdlog.h>

#include <optional>

namespace storm::island
{
namespace
{
constexpr const char *kGroup = "island_town";
constexpr const char *kContainer = "island_town_object";
// The nearest a town comes to the eye, metres: a ship keeps some 100 m off its quays, and the glasses bring them nearer
// (one of 4 from 200 m, one of 7 from 350 m). The textures of San Juan's town take 0.13 GB so, whole 1.7 GB.
constexpr float kNearest = 50.0f;

// Where the island's model wants its town: its one locator of the group, on the root node.
std::optional<glm::mat4> TownPlace(const NODE &root, const std::string &folder)
{
    std::optional<glm::mat4> place;
    int32_t found = 0;
    GEOS::INFO info;
    root.geo->GetInfo(info);
    for (int32_t i = 0; i < info.nlabels; i++)
    {
        GEOS::LABEL label;
        root.geo->GetLabel(i, label);
        if (!label.group_name || !storm::iEquals(label.group_name, kGroup))
            continue;
        ++found;
        if (label.name && storm::iEquals(label.name, kContainer))
            place = root.loc_mtx * *reinterpret_cast<const glm::mat4 *>(label.m);
    }
    if (found == 0)
        return std::nullopt;
    if (found != 1 || !place)
    {
        spdlog::error("island {}: the group '{}' must hold one locator '{}' ({} found): no town", folder, kGroup,
                      kContainer, found);
        return std::nullopt;
    }
    return place;
}
} // namespace

Town::~Town()
{
    Clear();
}

void Town::Clear()
{
    if (name_.empty())
        return;
    core.EraseEntity(model_);
    if (auto *geometry = static_cast<VGEOMETRY *>(core.GetService("geometry")))
        geometry->ForgetComposed(name_);
    name_.clear();
}

void Town::Load(MODEL &island, const std::string &folder)
{
    Clear();
    const NODE *root = island.GetNode(0);
    if (!root || !root->geo)
        return;
    const auto place = TownPlace(*root, folder);
    if (!place)
        return;
    const auto library = location::LoadObjectLibrary();
    for (const auto &error : library.errors)
        spdlog::error("island {}: {}: {}", folder, location::kObjectLibraryFile, error);
    if (!library.valid)
        return;
    auto *geometry = static_cast<VGEOMETRY *>(core.GetService("geometry"));
    const std::string container = folder + "\\" + kContainer;
    GEOS *labels = geometry->CreateGeometry(container.c_str(), "", LOAD_LABELS_ONLY);
    if (!labels)
    {
        spdlog::error("island {}: its town's container cannot be loaded: no town", folder);
        return;
    }
    const auto expansion = location::ExpandContainer(location::ContainerLocators(*labels), library);
    geometry->DeleteGeometry(labels);
    for (const auto &problem : expansion.problems)
        spdlog::error("island {}: town: {}", folder, problem);
    const auto state = location::LoadContainerState(container);
    std::vector<geometry::ModelPart> parts;
    for (const auto &instance : expansion.instances)
        parts.push_back({"object\\" + instance.model, *place * instance.transform,
                         location::PlacementPreset(state, container, instance.locator).value_or("")});
    name_ = geometry->ComposeModel(container, std::move(parts), kNearest);
    model_ = core.CreateEntity("MODELR");
    if (!core.Send_Message(model_, "ls", MSG_MODEL_LOAD_GEO, name_.c_str()))
    {
        spdlog::error("island {}: its town cannot be loaded", folder);
        Clear();
    }
}

void Town::Draw(const glm::mat4 &island, uint32_t delta) const
{
    if (name_.empty())
        return;
    if (auto *model = static_cast<MODEL *>(core.GetEntityPointer(model_)))
    {
        model->mtx = island;
        model->ProcessStage(storm::loading::active ? Entity::Stage::loading_realize : Entity::Stage::realize, delta);
    }
}

void Town::SetMaxViewDistance(float distance) const
{
    if (!name_.empty())
        core.Send_Message(model_, "lf", MSG_MODEL_SET_MAX_VIEW_DIST, distance);
}

} // namespace storm::island

#include "ship_fittings.hpp"

#include "istring.hpp"
#include "model.h"
#include "object_library.hpp"
#include "ship_paint.hpp"
#include "v_file_service.h"

#include <fmt/format.h>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>
#include <storm/scene_data/scene_data.hpp>

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace storm::ship
{
namespace
{

constexpr std::string_view kFitting = "fitting";
constexpr std::string_view kFittingHiddenInAim = "fitting:aim";
constexpr std::string_view kPropFolder = "object\\"; // of resource\models

std::optional<std::string> ReadText(const std::string &file)
{
    char *data = nullptr;
    uint32_t size = 0;
    if (!fio->_FileOrDirectoryExists(file.c_str()) || !fio->LoadFile(file.c_str(), &data, &size))
        return std::nullopt;
    const std::unique_ptr<char[]> owned(data);
    return std::string(data, size);
}

bool HiddenInAim(const std::string &prop)
{
    const std::string file = "resource\\models\\object\\" + prop + ".json";
    const auto text = ReadText(file);
    if (!text)
        return false; // a prop without settings of its own
    const auto root = nlohmann::json::parse(*text, nullptr, false);
    if (!root.is_object())
    {
        spdlog::error("ship fittings: {} is not a JSON object", file);
        return false;
    }
    const auto hide = root.find("hide_in_broadside_aim");
    if (hide == root.end())
        return false;
    if (!hide->is_boolean())
    {
        spdlog::error("ship fittings: {}: hide_in_broadside_aim is not true or false", file);
        return false;
    }
    return hide->get<bool>();
}

void AttachContainer(NODE &node, const location::ObjectLibrary &library,
                     const std::map<std::string, scene_data::HullDecor> &decor, const char *ship)
{
    GEOS::INFO info;
    node.geo->GetInfo(info);
    if (info.nobjects != 0)
    {
        spdlog::error("ship fittings: '{}' of {} is a container by its name and has geometry of its own",
                      node.GetName(), ship);
        return;
    }
    std::vector<location::ContainerLocator> locators;
    for (int32_t i = 0; i < info.nlabels; i++)
    {
        GEOS::LABEL label;
        node.geo->GetLabel(i, label);
        if (label.group_name && label.group_name[0])
            locators.push_back(location::PlacedLocator(label.group_name, label.name ? label.name : "",
                                                       *reinterpret_cast<const glm::mat4 *>(label.m)));
    }
    const auto expansion = location::ExpandContainer(locators, library);
    for (const auto &problem : expansion.problems)
        spdlog::error("ship fittings: '{}' of {}: {}", node.GetName(), ship, problem);
    for (const auto &instance : expansion.instances)
    {
        const auto name = HiddenInAim(instance.model) ? kFittingHiddenInAim : kFitting;
        NODE *prop =
            node.AddChild((std::string(kPropFolder) + instance.model).c_str(), name.data(), instance.transform);
        if (!prop)
        {
            spdlog::error("ship fittings: '{}' of {}: cannot load model '{}'", node.GetName(), ship, instance.model);
            continue;
        }
        if (const auto painted = decor.find(instance.model); painted != decor.end())
            prop->SetDecor(painted->second);
        // Seen, not hit: the ship's own model is what balls and people meet.
        prop->flags &= ~(NODE::CLIP_ENABLE | NODE::CLIP_ENABLE_TREE | NODE::TRACE_ENABLE | NODE::TRACE_ENABLE_TREE);
    }
}

bool IsContainer(const char *nodeName)
{
    const std::string name = AsciiLower(nodeName);
    return name == "object" || name.ends_with("_object");
}

} // namespace

void AttachFittings(MODEL &model)
{
    std::vector<NODE *> containers;
    for (int32_t i = 1; NODE *node = model.GetNode(i); i++) // 0: the ship itself
        if (IsContainer(node->GetName()))
            containers.push_back(node);
    if (containers.empty())
        return;
    const char *ship = model.GetNode(0)->GetName();
    constexpr const char *file = "resource\\ini\\location_objects.json";
    const auto text = ReadText(file);
    if (!text)
    {
        spdlog::error("ship fittings: {} has containers and there is no {}", ship, file);
        return;
    }
    const auto library = location::ParseObjectLibrary(*text);
    for (const auto &error : library.errors)
        spdlog::error("ship fittings: {}: {}", file, error);
    const auto decor = ReadHullDecor(model.GetNode(0)->Textures().folder);
    for (NODE *container : containers)
        AttachContainer(*container, library, decor, ship);
}

std::string FittingModel(NODE &node)
{
    const std::string_view name = node.GetName();
    return name == kFitting || name == kFittingHiddenInAim ? node.ModelName().substr(kPropFolder.size())
                                                           : std::string();
}

void HideFittingsInAim(MODEL &model, bool hide)
{
    for (int32_t i = 1; NODE *node = model.GetNode(i); i++)
        if (node->GetName() == kFittingHiddenInAim)
            node->flags = hide ? node->flags & ~(NODE::VISIBLE | NODE::VISIBLE_TREE)
                               : node->flags | NODE::VISIBLE | NODE::VISIBLE_TREE;
}

} // namespace storm::ship

#include "object_library.hpp"

#include "istring.hpp"

#include <fmt/format.h>
#include <nlohmann/json.hpp>

#include <cmath>
#include <cstring>
#include <functional>
#include <set>
#include <utility>

namespace storm::location
{

ObjectLibrary ParseObjectLibrary(std::string_view json)
{
    ObjectLibrary library;
    // nlohmann keeps the last of two equal keys: the callback sees every key of the top object first.
    std::set<std::string> seen, duplicates;
    const auto spotDuplicates = [&](int depth, nlohmann::json::parse_event_t event, nlohmann::json &parsed) {
        if (depth == 1 && event == nlohmann::json::parse_event_t::key)
            if (const auto key = AsciiLower(parsed.get<std::string>()); !seen.insert(key).second)
                duplicates.insert(key);
        return true;
    };
    const auto root = nlohmann::json::parse(json, spotDuplicates, false);
    if (!root.is_object())
    {
        library.errors.push_back(root.is_discarded() ? "invalid object library JSON"
                                                     : "the object library is not an object");
        return library;
    }
    library.valid = true;
    for (const auto &[group, model] : root.items())
    {
        const auto key = AsciiLower(group);
        if (duplicates.contains(key))
        {
            library.errors.push_back(fmt::format("duplicate object group '{}'", group));
            continue;
        }
        if (!model.is_string())
        {
            library.errors.push_back(fmt::format("model for group '{}' must be a string", group));
            continue;
        }
        if (group.empty() || model.get_ref<const std::string &>().empty())
        {
            library.errors.push_back(fmt::format("empty group or model name ('{}')", group));
            continue;
        }
        library.models.emplace(key, model.get<std::string>());
        library.entries.emplace_back(group, model.get<std::string>());
    }
    return library;
}

ContainerLocator PlacedLocator(std::string_view group, std::string_view name, const glm::mat4 &transform)
{
    constexpr size_t kUuidLength = 36;
    if (AsciiLower(std::string(group)) == "decor" && name.size() > kUuidLength + 1 && name[kUuidLength] == '@')
        return {std::string(name.substr(kUuidLength + 1)), std::string(name.substr(0, kUuidLength)), transform};
    return {std::string(group), std::string(name), transform};
}

ContainerExpansion ExpandContainer(std::span<const ContainerLocator> locators, const ObjectLibrary &library)
{
    ContainerExpansion result;
    std::set<std::string> missingGroups, placed;
    for (const auto &locator : locators)
    {
        const auto found = library.models.find(AsciiLower(locator.group));
        if (found == library.models.end())
        {
            if (missingGroups.insert(locator.group).second)
                result.problems.push_back(fmt::format("group '{}' is not in location_objects.json", locator.group));
            continue;
        }
        if (!placed.insert(AsciiLower(locator.group) + ':' + AsciiLower(locator.name)).second)
        {
            result.problems.push_back(fmt::format("duplicate locator '{}:{}'", locator.group, locator.name));
            continue;
        }
        bool finite = true;
        for (int column = 0; column < 4; ++column)
            for (int row = 0; row < 4; ++row)
                finite = finite && std::isfinite(locator.transform[column][row]);
        if (!finite)
        {
            result.problems.push_back(fmt::format("invalid transform of locator '{}:{}'", locator.group, locator.name));
            continue;
        }
        result.instances.push_back({found->second, locator.group, locator.name, locator.transform});
    }
    return result;
}

std::string_view Describe(ContainerStateError error)
{
    switch (error)
    {
    case ContainerStateError::badSize:
        return "the size of the appended placement state does not fit the file";
    case ContainerStateError::badContent:
        return "the appended placement state is not a version this engine reads";
    case ContainerStateError::none:
        break;
    }
    return {};
}

nlohmann::json ReadContainerState(std::string_view file, ContainerStateError &error)
{
    constexpr std::string_view kMarker = "DYNOBJ01";
    constexpr uint64_t kLargest = 0x1000000;
    error = ContainerStateError::none;
    if (file.size() < 16 || file.substr(file.size() - kMarker.size()) != kMarker)
        return nlohmann::json::object();
    uint64_t size = 0;
    for (size_t i = 0; i < 8; ++i)
        size |= static_cast<uint64_t>(static_cast<uint8_t>(file[file.size() - 16 + i])) << (8 * i);
    if (size == 0 || size > kLargest || size > file.size() - 16)
    {
        error = ContainerStateError::badSize;
        return nlohmann::json::object();
    }
    const auto root = nlohmann::json::parse(file.substr(file.size() - 16 - size, size), nullptr, false);
    if (!root.is_object() || root.value("version", nlohmann::json()) != 1 || !root.contains("objects") ||
        !root.at("objects").is_object())
    {
        error = ContainerStateError::badContent;
        return nlohmann::json::object();
    }
    nlohmann::json objects = nlohmann::json::object();
    for (const auto &[id, state] : root.at("objects").items())
        objects[AsciiLower(id)] = state;
    return objects;
}

bool PlacementHours::Present(float hour) const
{
    if (to <= from)
        return from <= hour || hour < to;
    return from <= hour && hour < to;
}

std::set<std::string> AbsentPlacements(const nlohmann::json &objects, float hour, std::vector<std::string> &problems)
{
    std::set<std::string> absent;
    const auto hoursOf = [&](const std::string &id, const nlohmann::json &state) -> std::optional<PlacementHours> {
        const auto schedule = state.find("schedule");
        if (schedule == state.end())
            return std::nullopt;
        const auto from = schedule->is_object() ? schedule->find("from") : schedule->end();
        const auto to = schedule->is_object() ? schedule->find("to") : schedule->end();
        if (!schedule->is_object() || from == schedule->end() || to == schedule->end() || !from->is_number() ||
            !to->is_number())
        {
            problems.push_back(fmt::format("placement {}: schedule is not {{\"from\": hour, \"to\": hour}}", id));
            return std::nullopt;
        }
        return PlacementHours{from->get<float>(), to->get<float>()};
    };
    std::vector<std::string> path; // the holders being visited: a slot naming one of them is not followed again
    const std::function<void(const std::string &, std::optional<PlacementHours>)> visit =
        [&](const std::string &id, std::optional<PlacementHours> inherited) {
            if (std::ranges::find(path, id) != path.end())
                return;
            const auto found = objects.find(id);
            const nlohmann::json &state = found == objects.end() ? nlohmann::json::object() : *found;
            auto hours = state.is_object() ? hoursOf(id, state) : std::nullopt;
            if (!hours)
                hours = inherited;
            if (hours && !hours->Present(hour))
                absent.insert(id);
            const nlohmann::json::json_pointer slotsPath("/components/hasslots/state/slots");
            if (!state.is_object() || !state.contains(slotsPath) || !state.at(slotsPath).is_object())
                return;
            path.push_back(id);
            for (const auto &[slot, held] : state.at(slotsPath).items())
                if (held.is_object() && held.contains("objectId") && held.at("objectId").is_string())
                    visit(AsciiLower(held.at("objectId").get<std::string>()), hours);
            path.pop_back();
        };
    for (const auto &[id, state] : objects.items())
        visit(id, std::nullopt);
    return absent;
}

} // namespace storm::location

#include "effect_table.hpp"

#include "istring.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <optional>
#include <set>

namespace storm::effects
{
namespace
{
constexpr std::string_view kSmokeLighting = "_smoke_lighting";

bool ends_with(std::string_view text, std::string_view suffix)
{
    return text.size() >= suffix.size() && AsciiLower(std::string(text.substr(text.size() - suffix.size()))) == suffix;
}

std::string named(std::string_view id)
{
    return "'" + std::string(id) + "'";
}

// The settings block, or an error.
std::optional<std::string> parse_smoke_lighting(const nlohmann::json &value, SmokeLighting &out)
{
    if (!value.is_object())
        return "is not an object";
    SmokeLighting parsed;
    for (const auto &[key, item] : value.items())
    {
        if (key == "night_ambient_scale" && item.is_number())
            parsed.night_ambient_scale = std::clamp(item.get<float>(), 0.0f, 1.0f);
        else if (key == "files" && item.is_array())
        {
            for (const nlohmann::json &file : item)
            {
                if (!file.is_string() || !ends_with(file.get_ref<const std::string &>(), ".efkefc"))
                    return "names " + file.dump() + ", not an .efkefc file";
                parsed.files.push_back(std::string(kEffectsDirectory) + file.get<std::string>());
            }
        }
        else
            return "has '" + key + "': " + item.dump() + ", not night_ambient_scale (number) or files (list)";
    }
    out = std::move(parsed);
    return std::nullopt;
}

// An entry, or an error.
std::optional<std::string> parse_entry(const nlohmann::json &value, EffectEntry &out)
{
    if (!value.is_object())
        return "is not an object";
    EffectEntry entry;
    bool has_file = false;
    bool subframe_update = false;
    for (const auto &[key, item] : value.items())
    {
        if (key == "file" && item.is_string())
        {
            entry.file = item.get<std::string>();
            has_file = true;
        }
        else if (key == "speed" && item.is_number())
            entry.speed = item.get<float>();
        else if (key == "subframe_update" && item.is_boolean())
            subframe_update = item.get<bool>();
        else
            return "has '" + key + "': " + item.dump() + ", not file (name), speed (number) or subframe_update (bool)";
    }
    if (!has_file)
        return "names no file";
    if (ends_with(entry.file, ".efkefc"))
        entry.kind = EffectEntry::Kind::Effekseer;
    else if (ends_with(entry.file, ".xps"))
        entry.kind = EffectEntry::Kind::ParticleSystem;
    else
        return "names " + entry.file + ", neither .efkefc nor .xps";
    if (subframe_update && entry.kind != EffectEntry::Kind::Effekseer)
        return "asks subframe_update of a particle system";
    out = std::move(entry);
    return std::nullopt;
}
} // namespace

const EffectEntry *EffectTable::Find(std::string_view id) const
{
    const auto it = entries.find(AsciiLower(std::string(id)));
    return it == entries.end() ? nullptr : &it->second;
}

std::vector<const EffectEntry *> EffectTable::EffekseerWithPrefixes(std::span<const std::string_view> prefixes) const
{
    std::vector<const EffectEntry *> found;
    std::set<std::string> files;
    for (const std::string_view prefix : prefixes)
        for (auto it = entries.lower_bound(std::string(prefix)); it != entries.end() && it->first.starts_with(prefix);
             ++it)
            if (it->second.kind == EffectEntry::Kind::Effekseer && files.insert(it->second.EffectPath()).second)
                found.push_back(&it->second);
    return found;
}

EffectTable ParseEffectTable(std::string_view json)
{
    EffectTable table;
    const nlohmann::json root = nlohmann::json::parse(json, nullptr, false);
    if (!root.is_object())
    {
        table.errors.push_back("not a JSON object");
        return table;
    }
    for (const auto &[id, value] : root.items())
    {
        if (value.is_string() && value.get_ref<const std::string &>().empty())
            continue;
        if (id == kSmokeLighting)
        {
            if (const std::optional<std::string> error = parse_smoke_lighting(value, table.smoke_lighting))
                table.errors.push_back(named(id) + " " + *error);
            continue;
        }
        EffectEntry entry;
        if (const std::optional<std::string> error = parse_entry(value, entry))
        {
            table.errors.push_back(named(id) + " " + *error);
            continue;
        }
        if (!table.entries.emplace(AsciiLower(id), std::move(entry)).second)
            table.errors.push_back(named(id) + " repeats an id that differs only in case; the first one is used");
    }
    return table;
}

} // namespace storm::effects

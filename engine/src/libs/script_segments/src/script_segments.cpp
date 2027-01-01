#include "script_segments.hpp"

#include "core.h"
#include "game_profile.hpp"
#include "istring.hpp"
#include "string_compare.hpp"
#include "v_data.h"
#include "v_file_service.h"

#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <filesystem>
#include <optional>
#include <stdexcept>

namespace storm::ui_scripts
{
namespace
{
using Json = nlohmann::json;

Requirement ParseRequirement(const std::string &text, const std::string &where)
{
    const auto colon = text.find(':');
    const std::string kind = text.substr(0, colon == std::string::npos ? 0 : colon);
    std::string name = colon == std::string::npos ? std::string() : text.substr(colon + 1);
    if (name.empty())
        throw std::runtime_error(where + ": requirement '" + text + "' is not <kind>:<name>");
    Requirement requirement;
    requirement.text = text;
    if (kind == "fn")
    {
        const auto slash = name.rfind('/');
        const char *first = name.data() + (slash == std::string::npos ? name.size() : slash + 1);
        const char *last = name.data() + name.size();
        const auto [end, error] = std::from_chars(first, last, requirement.arguments);
        if (slash == 0 || error != std::errc() || end != last)
            throw std::runtime_error(where + ": requirement '" + text + "' is not fn:<name>/<arguments>");
        requirement.kind = Requirement::Kind::Function;
        name.resize(slash);
    }
    else if (kind == "var")
        requirement.kind = Requirement::Kind::Global;
    else if (kind == "ev")
        requirement.kind = Requirement::Kind::Event;
    else if (kind == "interface")
        requirement.kind = Requirement::Kind::Interface;
    else if (kind == "file")
        requirement.kind = Requirement::Kind::File;
    else if (kind == "node")
    {
        const auto hash = name.find('#');
        if (hash == 0 || hash == std::string::npos || hash + 1 == name.size())
            throw std::runtime_error(where + ": requirement '" + text + "' is not node:<interface>#<node>");
        requirement.kind = Requirement::Kind::Node;
        requirement.node = name.substr(hash + 1);
        name.resize(hash);
    }
    else
        throw std::runtime_error(where + ": requirement '" + text + "' has an unknown kind");
    requirement.name = std::move(name);
    return requirement;
}

using NodeSets = std::unordered_map<std::string, std::vector<storm::ui::ScriptNode>>;

// A node is [node, type] or [node, type, required]; "@name" stands for the list's node set of that name.
std::vector<storm::ui::ScriptNode> ParseNodes(const Json &nodes, const NodeSets &sets, const std::string &where)
{
    std::vector<storm::ui::ScriptNode> parsed;
    for (const Json &node : nodes)
    {
        if (node.is_string() && node.get<std::string>().starts_with('@'))
        {
            const auto set = sets.find(node.get<std::string>().substr(1));
            if (set == sets.end())
                throw std::runtime_error(where + ": no node set " + node.get<std::string>());
            parsed.insert(parsed.end(), set->second.begin(), set->second.end());
            continue;
        }
        if (!node.is_array() || node.size() < 2 || node.size() > 3)
            throw std::runtime_error(where + ": node " + node.dump() +
                                     " is not [node, type], [node, type, required] or @set");
        parsed.push_back(
            {node[0].get<std::string>(), node[1].get<std::string>(), node.size() == 3 && node[2].get<bool>()});
    }
    return parsed;
}

// An entry's "look" or "data" object as the script reads it: leaves as text, a bool as "1" / "0".
storm::ui::ViewTree ParseTree(const std::string &name, const Json &value, const std::string &where)
{
    storm::ui::ViewTree tree{name, "", {}};
    if (value.is_object())
        for (const auto &[key, child] : value.items())
            tree.children.push_back(ParseTree(key, child, where));
    else if (value.is_string())
        tree.value = value.get<std::string>();
    else if (value.is_boolean())
        tree.value = value.get<bool>() ? "1" : "0";
    else if (value.is_number_integer())
        tree.value = value.dump();
    else
        throw std::runtime_error(where + ": " + name + " is " + value.dump() +
                                 ", not an object, text, bool or integer");
    return tree;
}

// A screen entry: capability, component and look, with the interface and nodes when the segment is its own adapter.
storm::ui::ScriptScreen ParseScreen(const Json &entry, const NodeSets &sets, const std::string &file,
                                    const std::string &where)
{
    storm::ui::ScriptScreen screen;
    screen.capability = entry.at("capability").get<std::string>();
    screen.component = entry.at("component").get<std::string>();
    screen.script = std::filesystem::path(file).stem().string();
    screen.look = ParseTree("look", entry.contains("look") ? entry.at("look") : Json::object(),
                            where + " screen " + screen.capability);
    if (entry.contains("interface") != entry.contains("nodes"))
        throw std::runtime_error(where + " screen " + screen.capability + ": interface and nodes come together");
    if (entry.contains("interface"))
    {
        screen.interface = entry.at("interface").get<std::string>();
        screen.nodes = ParseNodes(entry.at("nodes"), sets, where + " screen " + screen.capability);
    }
    return screen;
}

storm::ui::ScriptScreen ParseBinding(const Json &entry, const NodeSets &sets, const std::string &where)
{
    storm::ui::ScriptScreen binding;
    binding.capability = entry.at("capability").get<std::string>();
    binding.interface = entry.at("interface").get<std::string>();
    const std::string at = where + " binding " + binding.capability;
    binding.nodes = ParseNodes(entry.at("nodes"), sets, at);
    binding.data = ParseTree("data", entry.contains("data") ? entry.at("data") : Json::object(), at);
    binding.engine = entry.value("engine", false);
    binding.openedBy = entry.value("openedBy", std::string());
    return binding;
}

std::vector<std::string> ParseContracts(const Json &entry, const char *key, const std::string &where)
{
    std::vector<std::string> contracts = entry.value(key, std::vector<std::string>());
    for (const std::string &contract : contracts)
        if (!contract.starts_with("adapter:") || contract.size() == 8)
            throw std::runtime_error(where + ": " + key + " '" + contract + "' is not adapter:<family>");
    return contracts;
}
} // namespace

namespace
{
// The sets from `set` to the common one, `set` first.
std::vector<std::string> Chain(const SegmentList &list, std::string set)
{
    std::vector<std::string> chain;
    for (; !set.empty(); set = list.sets.at(set))
        chain.push_back(set);
    return chain;
}

// The common set: the one with no base ("" when the list declares no sets).
std::string Common(const SegmentList &list)
{
    for (const auto &[name, base] : list.sets)
        if (base.empty())
            return name;
    return {};
}

std::vector<Segment> Resolved(const SegmentList &list, const std::string &set)
{
    const std::vector<std::string> chain = Chain(list, set);
    const auto in_chain = [&](const Segment &segment) {
        return segment.set.empty() || std::ranges::find(chain, segment.set) != chain.end();
    };
    std::unordered_set<std::string> replaced;
    for (const Segment &segment : list.segments)
        if (in_chain(segment) && !segment.replaces.empty())
            replaced.insert(segment.replaces);
    std::vector<Segment> segments;
    std::unordered_map<std::string, std::string> providers;
    for (const Segment &segment : list.segments)
    {
        if (!in_chain(segment) || replaced.contains(segment.file))
            continue;
        // A contract has one adapter in a set: requirements check a window, they choose nothing.
        for (const std::string &contract : segment.provides)
            if (const auto [first, added] = providers.emplace(contract, segment.file); !added)
                throw std::runtime_error("scripts.json set " + (set.empty() ? std::string("(common)") : set) + ": " +
                                         contract + " is provided by both " + first->second + " and " + segment.file);
        segments.push_back(segment);
        std::erase_if(segments.back().binds, [&](const Segment::Binding &binding) {
            return !binding.set.empty() && std::ranges::find(chain, binding.set) == chain.end();
        });
    }
    return segments;
}
} // namespace

SegmentList ParseSegments(std::string_view text)
{
    SegmentList parsed;
    std::vector<Segment> &segments = parsed.segments;
    const Json list = Json::parse(text);
    const Json declared = list.value("sets", Json::object());
    for (const auto &[name, set] : declared.items())
        parsed.sets[name] = set.value("base", std::string());
    std::string common;
    for (const auto &[name, base] : parsed.sets)
    {
        if (base.empty() && !common.empty())
            throw std::runtime_error("scripts.json sets " + common + " and " + name + " both have no base");
        if (base.empty())
            common = name;
        else if (!parsed.sets.contains(base))
            throw std::runtime_error("scripts.json set " + name + ": its base " + base + " is not a set");
        std::string at = name;
        for (size_t steps = 0; !at.empty(); at = parsed.sets.at(at))
            if (++steps > parsed.sets.size())
                throw std::runtime_error("scripts.json set " + name + ": its bases run in a circle");
    }
    NodeSets sets;
    const Json named = list.value("nodeSets", Json::object());
    for (const auto &[name, nodes] : named.items())
        sets[name] = ParseNodes(nodes, {}, "scripts.json node set " + name);
    for (const Json &entry : list.at("segments"))
    {
        Segment segment;
        segment.file = entry.at("file").get<std::string>();
        const std::string where = "scripts.json segment " + segment.file;
        try
        {
            segment.core = entry.value("core", false);
            for (const Json &requirement : entry.value("requires", Json::array()))
                segment.needs.push_back(ParseRequirement(requirement.get<std::string>(), where));
            segment.provides = ParseContracts(entry, "provides", where);
            segment.uses = ParseContracts(entry, "uses", where);
            segment.optional = ParseContracts(entry, "optional", where);
            for (const Json &binding : entry.value("binds", Json::array()))
                segment.binds.push_back({ParseBinding(binding, sets, where), binding.value("set", std::string())});
            for (const Json &screen : entry.value("screens", Json::array()))
                segment.screens.push_back(ParseScreen(screen, sets, segment.file, where));
            const Json stands_in = entry.value("standsIn", Json::object());
            for (const auto &[game, ours] : stands_in.items())
                segment.stands_in.emplace_back(game, ours.get<std::string>());
            segment.set = entry.value("set", std::string());
            segment.replaces = entry.value("replaces", std::string());
            segment.with = entry.value("with", std::string());
        }
        catch (const Json::exception &error)
        {
            throw std::runtime_error(where + ": " + error.what());
        }
        if (segment.core &&
            (!segment.needs.empty() || !segment.uses.empty() || !segment.provides.empty() || !segment.set.empty()))
            throw std::runtime_error(where + ": a core segment cannot have requirements, contracts or a set");
        if (!segment.with.empty() && (segment.core || !segment.uses.empty() || !segment.provides.empty() ||
                                      !segment.binds.empty() || !segment.screens.empty()))
            throw std::runtime_error(where + ": a segment that comes with one of the game's cannot be core or have "
                                             "contracts, bindings or screens");
        if (!segment.set.empty() && (!parsed.sets.contains(segment.set) || segment.set == common))
            throw std::runtime_error(where + ": set " + segment.set +
                                     " is not a game's set (the common one's "
                                     "segments name none)");
        for (const Segment::Binding &binding : segment.binds)
            if (!binding.set.empty() && (!parsed.sets.contains(binding.set) || binding.set == common))
                throw std::runtime_error(where + " binding " + binding.window.capability + ": set " + binding.set +
                                         " is not a game's set");
        if (!segment.replaces.empty())
        {
            const std::vector<std::string> bases =
                Chain(parsed, parsed.sets.at(segment.set.empty() ? common : segment.set));
            const auto replaced = std::ranges::find_if(segments, [&](const Segment &s) {
                return s.file == segment.replaces && (s.set.empty() || std::ranges::find(bases, s.set) != bases.end());
            });
            if (segment.set.empty() || replaced == segments.end())
                throw std::runtime_error(where + ": replaces " + segment.replaces +
                                         ", which is no segment of its set's bases listed before it");
        }
        segments.push_back(std::move(segment));
    }
    // A screen takes its window from a binding: one no segment binds in any set is a defect of the list.
    std::unordered_set<std::string> bound;
    for (const Segment &segment : segments)
        for (const Segment::Binding &binding : segment.binds)
            bound.insert(binding.window.capability);
    for (const Segment &segment : segments)
        for (const storm::ui::ScriptScreen &screen : segment.screens)
            if (screen.interface.empty() && !bound.contains(screen.capability))
                throw std::runtime_error("scripts.json segment " + segment.file + " screen " + screen.capability +
                                         ": no segment binds it");
    Resolved(parsed, common);
    for (const auto &[name, base] : parsed.sets)
        Resolved(parsed, name);
    return parsed;
}

std::vector<Segment> ResolveSet(const SegmentList &list, std::string_view game)
{
    std::string set(game);
    if (!list.sets.contains(set))
    {
        set = Common(list);
        spdlog::warn("UI scripts: no adapter set for {}: the common set is used", game);
    }
    std::vector<Segment> segments = Resolved(list, set);
    const auto replaced = std::ranges::count_if(list.segments, [&](const Segment &s) {
        return !s.replaces.empty() && std::ranges::find(segments, s.file, &Segment::file) != segments.end();
    });
    spdlog::info("UI scripts: adapter set {} ({} segments of its own replace the common ones)",
                 set.empty() ? "(common)" : set, replaced);
    return segments;
}

GameSurface Probe(const storm::script::Program &program, std::function<bool(const std::string &)> file_exists)
{
    GameSurface surface;
    surface.file_exists = std::move(file_exists);
    program.ForEachFunction([&](const storm::script::Function &function) {
        surface.functions[AsciiLower(std::string(function.name))] = function.arguments;
    });
    program.ForEachGlobal([&](std::string_view name) { surface.globals.insert(AsciiLower(std::string(name))); });
    program.ForEachEvent([&](std::string_view name) { surface.events.insert(AsciiLower(std::string(name))); });
    // The interface table of the game's xinterface scripts: an interface's id is its ini file's name.
    if (auto *table = static_cast<VDATA *>(core.GetScriptVariable("Interfaces")); table && table->IsArray())
        for (uint32_t n = 0; n < table->GetElementsNum(); n++)
        {
            const char *ini = nullptr;
            if (!table->Get("IniFile", ini, n) || ini == nullptr)
                continue;
            std::string_view stem(ini);
            stem = stem.substr(stem.find_last_of("\\/") == std::string_view::npos ? 0 : stem.find_last_of("\\/") + 1);
            surface.interfaces.emplace(AsciiLower(std::string(stem.substr(0, stem.rfind('.')))), ini);
        }
    return surface;
}

std::string Unmet(const GameSurface &surface, const Requirement &requirement)
{
    using Kind = Requirement::Kind;
    switch (requirement.kind)
    {
    case Kind::Function: {
        const auto found = surface.functions.find(AsciiLower(requirement.name));
        if (found == surface.functions.end())
            return requirement.name + " is not a function of the game";
        if (found->second != requirement.arguments)
            return requirement.name + " takes " + std::to_string(found->second) + " arguments, not " +
                   std::to_string(requirement.arguments);
        return {};
    }
    case Kind::Global:
        return surface.globals.contains(AsciiLower(requirement.name))
                   ? std::string()
                   : requirement.name + " is not a global of the game";
    case Kind::Event:
        return surface.events.contains(AsciiLower(requirement.name)) ? std::string()
                                                                     : requirement.name + " has no handler in the game";
    case Kind::Interface:
        return surface.interfaces.contains(AsciiLower(requirement.name))
                   ? std::string()
                   : requirement.name + " is not an interface of the game";
    case Kind::Node: {
        const auto found = surface.interfaces.find(AsciiLower(requirement.name));
        if (found == surface.interfaces.end())
            return requirement.name + " is not an interface of the game";
        const auto ini = fio->OpenIniFile(found->second.c_str());
        if (!ini)
            return found->second + " cannot be read";
        return ini->TestSection(requirement.node.c_str()) ? std::string()
                                                          : found->second + " has no node " + requirement.node;
    }
    case Kind::File:
        return surface.file_exists(requirement.name) ? std::string() : requirement.name + " is not in the game";
    }
    return "unknown requirement";
}

namespace
{
// Why the game cannot give a binding its interface and required nodes; empty when it can. A binding is off on its own:
// its provider and the other bindings stay.
std::string Unbound(const GameSurface &surface, const storm::ui::ScriptScreen &binding)
{
    if (binding.engine)
        return {};
    const std::string &listed = binding.openedBy.empty() ? binding.interface : binding.openedBy;
    if (std::string unmet = Unmet(surface, {Requirement::Kind::Interface, listed}); !unmet.empty())
        return unmet;
    // A layout beside the listed interface's own is looked up as an interface of that file.
    GameSurface beside;
    if (!binding.openedBy.empty())
    {
        const std::string &own = surface.interfaces.at(AsciiLower(binding.openedBy));
        beside.interfaces.emplace(AsciiLower(binding.interface),
                                  own.substr(0, own.find_last_of("\\/") + 1) + binding.interface + ".ini");
    }
    std::string reason;
    for (const storm::ui::ScriptNode &node : binding.nodes)
        if (node.required)
            if (const std::string unmet = Unmet(binding.openedBy.empty() ? surface : beside,
                                                {Requirement::Kind::Node, binding.interface, node.node});
                !unmet.empty())
                reason += (reason.empty() ? "" : "; ") + unmet;
    return reason;
}
} // namespace

std::string Attacher::AttachOne(const Segment &segment, const GameSurface &surface)
{
    std::string reason;
    for (const Requirement &requirement : segment.needs)
        if (const std::string unmet = Unmet(surface, requirement); !unmet.empty())
            reason += (reason.empty() ? "" : "; ") + requirement.text + ": " + unmet;
    if (!reason.empty())
        return reason;
    switch (program_->Attach(segment.file.c_str()))
    {
    case storm::script::Attached::Yes:
        break;
    case storm::script::Attached::NoFile:
        // The interface scripts are read from the installed application itself (its layer), which nothing trims: a
        // file scripts.json names and it lacks is a broken build or installation.
        return "is missing from the installed application";
    case storm::script::Attached::NotCompiled:
        return "does not compile (see the compile log)";
    }
    for (const auto &[game, ours] : segment.stands_in)
        if (std::string unmet = program_->StandIn(game, ours); !unmet.empty())
        {
            program_->Detach(segment.file.c_str());
            return unmet;
        }
    return {};
}

void Attacher::Attach(storm::script::Program &program)
{
    if (!listed_)
    {
        // The running game decides the set once, at the first program (gameProfile: detected at start).
        segments_ = ResolveSet(ParseSegments(hooks_.read_list()), storm::gameProfileFacts().key);
        listed_ = true;
    }
    program_ = &program;
    const auto started = std::chrono::steady_clock::now();
    const GameSurface surface = Probe(program, hooks_.file_exists);
    spdlog::info("UI scripts: the game offers {} functions, {} globals, {} events, {} interfaces (probed in {:.2f} ms)",
                 surface.functions.size(), surface.globals.size(), surface.events.size(), surface.interfaces.size(),
                 std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count());

    std::vector<storm::ui::ScriptScreen> screens;
    std::string offered, missing;
    std::unordered_map<std::string, std::string> providers;            // contract -> its attached segment
    std::unordered_map<std::string, storm::ui::ScriptScreen> bindings; // capability -> its adapter's binding
    const auto off = [&](const Segment &segment, const std::string &reason) {
        std::string names;
        for (const auto &screen : segment.screens)
        {
            names += (names.empty() ? "" : ", ") + screen.capability;
            missing += (missing.empty() ? "" : ", ") + screen.capability;
        }
        spdlog::error("UI script {} is off: {}; its screens ({}) are not drawn by scripts", segment.file, reason,
                      names.empty() ? "none" : names);
    };
    std::unordered_set<std::string> in_set; // the capabilities the running set binds
    for (const Segment &segment : segments_)
        for (const Segment::Binding &binding : segment.binds)
            in_set.insert(binding.window.capability);
    for (const Segment &segment : segments_)
    {
        if (!segment.with.empty())
            continue; // Loaded
        std::string reason;
        for (const std::string &contract : segment.uses)
            if (!providers.contains(contract))
                reason += (reason.empty() ? "" : "; ") + contract + ": no attached script provides it";
        if (reason.empty())
            reason = AttachOne(segment, surface);
        if (!reason.empty() && segment.core)
            throw std::runtime_error("The interface's script " + segment.file + " " + reason +
                                     ". Reinstall the application.");
        if (!reason.empty())
        {
            off(segment, reason);
            continue;
        }
        for (const std::string &contract : segment.provides)
            providers.emplace(contract, segment.file);
        storm::ui::ViewTree optional{"optional", "", {}};
        for (const std::string &contract : segment.optional)
        {
            const bool provided = providers.contains(contract);
            if (!provided)
                spdlog::warn("UI script {}: {} is not provided; what it gives the screens is not offered", segment.file,
                             contract);
            optional.children.push_back({contract.substr(8), provided ? "1" : "0", {}});
        }
        for (Segment::Binding listed : segment.binds)
        {
            storm::ui::ScriptScreen &binding = listed.window;
            if (const std::string unmet = Unbound(surface, binding); unmet.empty())
            {
                if (!optional.children.empty())
                    binding.data.children.push_back(optional);
                bindings.emplace(binding.capability, std::move(binding));
            }
            else
                spdlog::error("UI script {}: binding {} is off: {}", segment.file, binding.capability, unmet);
        }
        for (storm::ui::ScriptScreen screen : segment.screens)
        {
            if (screen.interface.empty())
            {
                const auto bound = bindings.find(screen.capability);
                if (bound == bindings.end() && !in_set.contains(screen.capability))
                    continue; // a window this set's games do not have
                if (bound == bindings.end())
                {
                    spdlog::error("UI script {}: screen {} has no binding from an attached adapter; not drawn by "
                                  "scripts",
                                  segment.file, screen.capability);
                    missing += (missing.empty() ? "" : ", ") + screen.capability;
                    continue;
                }
                screen.interface = bound->second.interface;
                screen.nodes = bound->second.nodes;
                screen.data = bound->second.data;
            }
            offered += (offered.empty() ? "" : ", ") + screen.capability;
            screens.push_back(std::move(screen));
        }
    }
    spdlog::info("UI scripts: capabilities offered: {}; missing: {}", offered.empty() ? "none" : offered,
                 missing.empty() ? "none" : missing);
    hooks_.attached(screens);
}

namespace
{
// Script files as the scripts and the list name them: either slash, any case.
bool SameFile(std::string named, const std::string &listed)
{
    std::ranges::replace(named, '\\', '/');
    return storm::iEquals(listed, named);
}
} // namespace

void Attacher::Loaded(const std::string &loaded)
{
    if (!program_)
        return;                         // the game's Main still runs: nothing is attached yet
    std::optional<GameSurface> surface; // of the program with the segment in it
    for (const Segment &segment : segments_)
    {
        if (segment.with.empty() || !SameFile(loaded, segment.with))
            continue;
        if (!surface)
            surface = Probe(*program_, hooks_.file_exists);
        if (const std::string reason = AttachOne(segment, *surface); reason.empty())
            spdlog::info("UI script {} is attached with {}", segment.file, segment.with);
        else
            spdlog::error("UI script {} is off: {}", segment.file, reason);
    }
}

void Attacher::Unloaded(const std::string &unloaded)
{
    if (program_)
        for (const Segment &segment : segments_)
            if (!segment.with.empty() && SameFile(unloaded, segment.with))
                program_->Detach(segment.file.c_str());
    hooks_.unloaded(unloaded);
}

void Attacher::Released()
{
    program_ = nullptr;
    hooks_.released();
}

bool Attacher::Ours(const std::string &file) const
{
    return std::ranges::any_of(segments_, [&](const Segment &segment) { return SameFile(file, segment.file); });
}
} // namespace storm::ui_scripts

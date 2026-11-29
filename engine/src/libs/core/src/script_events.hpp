#pragma once

// The event handlers and posted events of the script state as data (core README "Attribute values and saved
// events"): what a save of the HighSeas state model keeps of them and gives back at a load. Variables are named, not
// numbered, as the game's own engine names them.

#include "attributes.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace storm::script
{
// A global variable by its name ("#new n": a saved `new` array), or one element of it.
struct NamedVariable
{
    std::string variable;
    std::optional<uint32_t> element;
};

// An attribute of a global object: the names of the steps below the object's root (none: the root).
struct NamedAttribute
{
    NamedVariable owner;
    std::vector<std::string> path;
};

// A copy of an attribute and its children (an attribute of no global object: a local object's, an entity's).
using AttributeTree = std::shared_ptr<ATTRIBUTES>;

// 'a': the attribute; empty when it was deleted before the save (the event then hands on an empty aref).
struct EventAttribute
{
    std::variant<std::monostate, NamedAttribute, AttributeTree> target;
};

// 'i': the global object the entity belongs to (its entity at the load). 'e': the variable. Empty: none was found.
struct EventEntity
{
    std::optional<NamedVariable> object;
};
struct EventVariable
{
    std::optional<NamedVariable> variable;
};

// One argument, by the letter of its format: l int64, f double, s text, p pointer, a, i, e. (A vector, c, only the
// game's own engine posts.)
using EventParameter = std::variant<int64_t, double, std::string, uint64_t, EventAttribute, EventEntity, EventVariable>;

struct PostedEvent
{
    std::string name;
    uint32_t remaining = 0; // milliseconds until it runs
    // PostEventNoTimeScale: the game's own engine runs such an event by real time and saves the mark (bNoTimeScale);
    // ours scaled the delay once at the post, so `remaining` is already in its clock
    bool noTimeScale = false;
    std::optional<std::string> format; // nullopt: posted without arguments
    std::vector<EventParameter> parameters;
};

struct EventHandler
{
    std::string event;
    std::string function;
};

struct EventState
{
    std::vector<EventHandler> handlers;
    std::vector<PostedEvent> posted;
};
} // namespace storm::script

#pragma once

// A script state written by Caribbean Legend's own engine (read by save_highseas at the entry, CoreImpl::ReadStateFile)
// put into the freshly loaded program as that engine puts it:
//
// - variables by their names: one the program does not declare is reported and its value left; one saved with
//   another type than declared is refused at the entry (a declared bool, which is this VM's int, takes a saved bool,
//   int and uint);
// - an array takes its saved size; then the values; then the references (ref, aref, and an attribute holding one),
//   so that a reference meets the final storage of its target;
// - a value written inside a reference (a "wild" value: a `new` array, a value no global owns) becomes a value of
//   the program's pool of `new` arrays, made where it is first needed; a later mention of its wild id is the same
//   value; a value an attribute holds becomes the attribute's (ATTRIBUTES::Hold), and its wild id names it there;
// - attribute names go through the saved name table into this program's codec.
//
// What this VM cannot take is refused before the running game is touched (checkHighSeasState). A reference whose target
// the program or the state no longer has loads empty and is counted; so does an aref to itself, which the game's own
// engine writes for an aref whose object no global owns.

#include "attributes.h"
#include "data.h"
#include "load_watch.hpp"
#include "s_vartab.h"
#include "save_file.hpp"
#include "save_state.hpp"
#include "script_events.hpp"
#include "string_codec.h"
#include "storm/save_highseas/save_file.hpp"
#include "storm/save_highseas/sea_state.hpp"

#include <spdlog/spdlog.h>

#include <charconv>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace storm::save
{
namespace highseas = storm::save_highseas;

// The state the game's own engine wrote, read and checked at the entry.
struct HighSeasState
{
    highseas::State state;
    highseas::Events events;
    std::vector<std::string> segments; // the state's, bound to the running program (COMPILER::BindStateProgram)
    script::EventState restored;       // its event table as this VM's (eventsOf)
};

// A record read for a load: this engine's state (`raw` and `ours`) or the game's own engine's (`theirs`).
struct LoadedState
{
    Bytes raw;
    ParsedState ours;
    std::unique_ptr<HighSeasState> theirs;
};

// What applyHighSeasState did, for the load's one summary line.
struct HighSeasSummary
{
    size_t applied = 0; // variables restored
    size_t unknown = 0; // variables the program does not declare: their values left
    size_t emptied = 0; // references whose target is not in the state or the program: left empty
};

namespace detail
{
// The VM type a value of the game's own engine is restored as: the VM's int takes their int, bool and uint.
inline S_TOKEN_TYPE vmType(highseas::Type type)
{
    switch (type)
    {
    case highseas::Type::Int:
    case highseas::Type::Bool:
    case highseas::Type::Uint:
        return VAR_INTEGER;
    case highseas::Type::Float:
        return VAR_FLOAT;
    case highseas::Type::String:
        return VAR_STRING;
    case highseas::Type::FRef:
        return VAR_FREF;
    case highseas::Type::Object:
        return VAR_OBJECT;
    case highseas::Type::Ref:
        return VAR_REFERENCE;
    case highseas::Type::ARef:
        return VAR_AREFERENCE;
    }
    throw std::logic_error("save_highseas gave an unknown type");
}

inline size_t elementCount(const highseas::Value &value)
{
    return std::visit([](const auto &elements) { return elements.size(); }, value.elements);
}

inline bool isReference(highseas::Type type)
{
    return type == highseas::Type::Ref || type == highseas::Type::ARef;
}

// A global of the loaded program, nullptr for one it does not declare.
inline const VarInfo *declared(const VarTable &table, std::string_view name)
{
    const size_t code = table.FindVar(name);
    const VarInfo *info = code == INVALID_VAR_CODE ? nullptr : table.GetVarX(code);
    return info != nullptr && info->value != nullptr ? info : nullptr;
}

// The form the game's engine writes for an aref whose object no global owns.
inline bool namesItself(const highseas::State &state, uint32_t inlineValue)
{
    const auto &references = std::get<std::vector<highseas::Reference>>(state.inlineValues[inlineValue].elements);
    return references.size() == 1 &&
           (references.front().kind == highseas::Reference::Kind::Inline ||
            references.front().kind == highseas::Reference::Kind::Earlier) &&
           state.wild[references.front().wild].inlineValue == inlineValue;
}
} // namespace detail

// Whether this VM and the running program can take the variables of a state, asked at the entry. Two kinds of refusal:
//
// - ForeignEngine, a form this build does not load: a uint above the int64 range (the VM has no uint type); an
//   attribute holding an object, an array or an element of one, or a value another attribute holds too (the VM's
//   attribute owns the one value it holds); a reference to a reference an attribute holds; an aref to another aref,
//   but for the form the game's engine writes for an aref whose object no global owns (the value names itself: it
//   loads empty); more names than a bucket of the VM's name table takes; arrays beyond the reader's memory budget;
// - Damaged, what the game's own engine never writes: a variable of another type or shape than the program declares
//   (its loader reads only the declared type), an aref to anything but an object. A variable the program does not
//   declare is no refusal: that engine leaves it too (an older save's globals the newer program dropped).
class HighSeasCheck
{
  public:
    HighSeasCheck(const highseas::State &state, const VarTable &table, const STRING_CODEC &codec)
        : state_(state), table_(table), codec_(codec), holders_(state.inlineValues.size(), 0)
    {
    }

    LoadProblem Run()
    {
        Names();
        Memory();
        // The holders first: a reference may name a value an attribute further on holds.
        EveryValue([this](const highseas::Value &value) { Objects(value); });
        EveryValue([this](const highseas::Value &value) { Numbers(value); });
        EveryValue([this](const highseas::Value &value) { References(value); });
        Declarations();
        return problem_;
    }

  private:
    // The first refusal stands.
    void Refuse(LoadRefusal kind, std::string text)
    {
        if (problem_.empty())
            problem_ = {kind, variable_.empty() ? std::move(text) : text + " (variable '" + variable_ + "')"};
    }

    template <typename Visit> void EveryValue(Visit visit)
    {
        for (const auto &variable : state_.variables)
        {
            variable_ = variable.name.view();
            visit(variable.value);
        }
        variable_.clear();
        for (const auto &value : state_.inlineValues)
            visit(value);
    }

    // The load registers the saved names, then compiles the program, whose own names are among the running one's.
    void Names()
    {
        std::vector<std::string_view> names;
        names.reserve(state_.names.size());
        for (const auto &name : state_.names)
            names.push_back(name.view());
        if (!codec_.HasRoomFor(names))
            Refuse(LoadRefusal::ForeignEngine, "its name table has more names of one hash than this VM's takes");
    }

    // An element takes a whole script value in the VM, whatever it takes in the file (a null string: one byte).
    void Memory()
    {
        size_t elements = 0;
        EveryValue([&](const highseas::Value &value) { elements += detail::elementCount(value); });
        if (elements > highseas::valueBudget(state_.bytes.size()) / sizeof(DATA))
            Refuse(LoadRefusal::ForeignEngine, "its " + std::to_string(elements) + " values need more memory than a " +
                                                   "state of its size may take");
    }

    void Numbers(const highseas::Value &value)
    {
        if (const auto *uints = std::get_if<std::vector<uint64_t>>(&value.elements))
            for (const uint64_t element : *uints)
                if (element > static_cast<uint64_t>(std::numeric_limits<int64_t>::max()))
                    Refuse(LoadRefusal::ForeignEngine,
                           "it holds the uint " + std::to_string(element) + ", beyond this VM's 64-bit int");
    }

    void Objects(const highseas::Value &value)
    {
        if (const auto *objects = std::get_if<std::vector<highseas::Object>>(&value.elements))
            for (const auto &object : *objects)
                Attribute(object.root);
    }

    void Attribute(const highseas::Attribute &attribute)
    {
        if (attribute.held)
            Held(*attribute.held);
        for (const auto &child : attribute.children)
            Attribute(child);
    }

    // An attribute's held value: Inline or Earlier (save_highseas).
    void Held(const highseas::Reference &held)
    {
        const highseas::WildSlot &slot = state_.wild[held.wild];
        const highseas::Value &value = state_.inlineValues[slot.inlineValue];
        if (value.array || value.type == highseas::Type::Object)
            Refuse(LoadRefusal::ForeignEngine,
                   std::string("an attribute holds ") +
                       (value.type == highseas::Type::Object       ? "an object"
                        : slot.element == highseas::kWholeVariable ? "an array"
                                                                   : "an element of an array") +
                       ", which this VM's attributes cannot hold");
        if (++holders_[slot.inlineValue] > 1)
            Refuse(LoadRefusal::ForeignEngine, "two attributes hold one value, which this VM's attributes cannot");
        if (detail::isReference(value.type) && held.kind == highseas::Reference::Kind::Earlier)
            Refuse(LoadRefusal::ForeignEngine, "an attribute holds a reference that another reference names");
    }

    void References(const highseas::Value &value)
    {
        if (const auto *references = std::get_if<std::vector<highseas::Reference>>(&value.elements))
            for (const auto &reference : *references)
                Reference(reference, value.type == highseas::Type::ARef);
    }

    void Reference(const highseas::Reference &reference, bool aref)
    {
        if (reference.kind == highseas::Reference::Kind::Empty)
            return;
        if (reference.kind == highseas::Reference::Kind::Variable)
        {
            const VarInfo *info = detail::declared(table_, reference.variable.view());
            if (aref && info != nullptr && info->type != VAR_OBJECT)
                Refuse(LoadRefusal::Damaged,
                       "an aref names '" + std::string(reference.variable.view()) + "', which is no object");
            return;
        }
        const uint32_t target = state_.wild[reference.wild].inlineValue;
        const highseas::Value &value = state_.inlineValues[target];
        if (aref && value.type == highseas::Type::ARef)
        {
            if (!detail::namesItself(state_, target))
                Refuse(LoadRefusal::ForeignEngine, "an aref names another aref, which this VM's arefs cannot");
        }
        else if (aref && value.type != highseas::Type::Object)
            Refuse(LoadRefusal::Damaged, std::string("an aref names a value of type ") +
                                             highseas::typeName(value.type) + ", which is no object");
        else if (detail::isReference(value.type) && holders_[target] != 0)
            Refuse(LoadRefusal::ForeignEngine, "a reference names a reference that an attribute holds");
    }

    void Declarations()
    {
        for (const auto &variable : state_.variables)
        {
            const VarInfo *info = detail::declared(table_, variable.name.view());
            if (info == nullptr)
                continue;
            if (info->type != detail::vmType(variable.value.type) || variable.value.array != info->value->IsArray())
                Refuse(LoadRefusal::Damaged, "variable '" + std::string(variable.name.view()) + "' is declared " +
                                                 (info->value->IsArray() ? "an array of " : "") + typeName(info->type) +
                                                 " but saved as " + (variable.value.array ? "an array of " : "") +
                                                 highseas::typeName(variable.value.type));
        }
    }

  private:
    const highseas::State &state_;
    const VarTable &table_;
    const STRING_CODEC &codec_;
    std::vector<uint32_t> holders_; // by inline value: the attributes that hold it
    std::string variable_;          // the one being asked about, for the refusal
    LoadProblem problem_;
};

// Puts the variables of `loaded` into `table` (the program the state was saved from, just loaded; `compiler` its,
// whose codec takes the saved names). `warn` receives one line for each value left; `newValue` makes an empty value in
// the program's pool of `new` arrays. The game's event table (`__eventsData`) is not a variable of this VM: left.
class HighSeasApplier
{
  public:
    HighSeasApplier(const HighSeasState &loaded, VarTable &table, VIRTUAL_COMPILER &compiler,
                    std::function<void(const std::string &)> warn, std::function<DATA *()> newValue)
        : state_(loaded.state), table_(table), compiler_(compiler), warn_(std::move(warn)),
          newValue_(std::move(newValue)), wild_(state_.inlineValues.size(), nullptr)
    {
    }

    HighSeasSummary Run()
    {
        codes_.reserve(state_.names.size());
        for (const auto &name : state_.names)
            codes_.push_back(compiler_.GetVSC()->Convert(std::string(name.view()).c_str()));

        // 1. Where each variable goes, and the saved array sizes.
        struct Target
        {
            const highseas::Variable *saved;
            DATA *value;
        };
        std::vector<Target> targets;
        for (const auto &variable : state_.variables)
        {
            const std::string name(variable.name.view());
            if (name == kEventsVariable)
                continue;
            const VarInfo *info = detail::declared(table_, name);
            if (info == nullptr)
            {
                ++summary_.unknown;
                warn_("variable '" + name + "' is not declared by the program; its saved value is left");
                continue;
            }
            DATA *value = info->value.get();
            if (info->type != detail::vmType(variable.value.type) || variable.value.array != value->IsArray())
                throw std::logic_error("Load: variable '" + name +
                                       "' is of another type than declared, which the entry refuses (HighSeasCheck)");
            const auto elements = static_cast<uint32_t>(detail::elementCount(variable.value));
            if (value->IsArray() && elements != value->GetArraySize())
            {
                value->SetElementsNum(elements);
                table_.SetElementsNum(table_.FindVar(name), elements);
            }
            ++summary_.applied;
            targets.push_back({&variable, value});
        }

        // 2. The values, then the objects written inside references: every value an attribute holds has its place
        // before a reference names it.
        const auto fill = [&](bool references) {
            for (const auto &[saved, value] : targets)
                if (detail::isReference(saved->value.type) == references)
                    Fill(*value, saved->value, std::string(saved->name.view()));
        };
        fill(false);
        for (uint32_t index = 0; index < state_.inlineValues.size(); ++index)
            if (state_.inlineValues[index].type == highseas::Type::Object)
                InlineValue(index, "a written object");
        // 3. The references, now that every array has its saved size and every object its attributes.
        fill(true);
        for (const auto &held : heldReferences_)
            Hold(*held.attribute, state_.wild[held.reference->wild].inlineValue, held.label);
        return summary_;
    }

  private:
    static constexpr char kEventsVariable[] = "__eventsData";

    struct HeldReference
    {
        ATTRIBUTES *attribute;
        const highseas::Reference *reference;
        std::string label;
    };

    // `target`: a variable, or a value of the pool, already of the value's type and size.
    void Fill(DATA &target, const highseas::Value &value, const std::string &label)
    {
        const auto element = [&](size_t n) -> DATA & {
            return target.IsArray() ? *target.GetArrayElement(static_cast<uint32_t>(n)) : target;
        };
        std::visit(
            [&](const auto &elements) {
                using Elements = std::decay_t<decltype(elements)>;
                for (size_t n = 0; n < elements.size(); ++n)
                {
                    DATA &into = element(n);
                    if constexpr (std::is_same_v<Elements, std::vector<int64_t>>)
                        into.SetInteger(elements[n]);
                    else if constexpr (std::is_same_v<Elements, std::vector<uint64_t>>)
                        into.SetInteger(static_cast<int64_t>(elements[n])); // HighSeasCheck: within the int64 range
                    else if constexpr (std::is_same_v<Elements, std::vector<bool>>)
                        into.SetInteger(elements[n] ? 1 : 0);
                    else if constexpr (std::is_same_v<Elements, std::vector<double>>)
                        into.SetFloat(elements[n]);
                    else if constexpr (std::is_same_v<Elements, std::vector<highseas::Text>>)
                    {
                        if (value.type == highseas::Type::FRef)
                            into.SetFref(std::string(elements[n].view()));
                        else
                            into.Set(elements[n].null() ? nullptr : std::string(elements[n].view()).c_str());
                    }
                    else if constexpr (std::is_same_v<Elements, std::vector<highseas::Object>>)
                    {
                        // The entity id is the saving process's: the game's OnLoad makes its entities again.
                        into.Set(invalid_entity);
                        if (into.AttributesClass == nullptr)
                            into.AttributesClass = new ATTRIBUTES(*compiler_.GetVSC());
                        Root(*into.AttributesClass, elements[n].root, label);
                    }
                    else
                        Reference(into, elements[n], value.type, label);
                }
            },
            value.elements);
    }

    void Root(ATTRIBUTES &root, const highseas::Attribute &saved, const std::string &label)
    {
        root.SetNameCode(codes_[saved.name]);
        root.SetValue(saved.text.null() ? nullptr : std::string(saved.text.view()).c_str());
        Contents(root, saved, label);
    }

    void Contents(ATTRIBUTES &node, const highseas::Attribute &saved, const std::string &label)
    {
        if (saved.held)
            Held(node, *saved.held, label);
        for (const auto &child : saved.children)
        {
            const uint32_t code = codes_[child.name];
            node.SetAttribute(code, child.text.null() ? nullptr : std::string(child.text.view()).c_str());
            Contents(*node.GetAttributeClassByCode(code), child, label);
        }
    }

    // An attribute's held value (Inline or Earlier): a reference waits for step 3, anything else is held now. The
    // value the attribute holds is the one its wild id names: no other attribute holds it (HighSeasCheck).
    void Held(ATTRIBUTES &node, const highseas::Reference &held, const std::string &label)
    {
        if (detail::isReference(*WildType(held)))
            heldReferences_.push_back({&node, &held, label});
        else
            Hold(node, state_.wild[held.wild].inlineValue, label);
    }

    void Hold(ATTRIBUTES &node, uint32_t index, const std::string &label)
    {
        const highseas::Value &saved = state_.inlineValues[index];
        DATA value(detail::vmType(saved.type));
        value.SetVCompiler(&compiler_);
        Fill(value, saved, label);
        if (saved.type == highseas::Type::Ref && value.IsNull())
            return; // a ref whose target is gone (counted where it was resolved): the attribute stays plain
        node.Hold(value);
        wild_[index] = static_cast<DATA *>(node.GetHeld());
    }

    // The type of the wild value an Inline or Earlier reference names (nullopt for the others).
    std::optional<highseas::Type> WildType(const highseas::Reference &reference) const
    {
        if (reference.kind == highseas::Reference::Kind::Inline)
            return state_.inlineValues[reference.inlineValue].type;
        if (reference.kind == highseas::Reference::Kind::Earlier)
            return state_.inlineValues[state_.wild[reference.wild].inlineValue].type;
        return std::nullopt;
    }

    // The value a wild id stands for: its inline value (made in the pool when no attribute holds it), or one element.
    DATA *Wild(uint32_t id, const std::string &label)
    {
        const highseas::WildSlot &slot = state_.wild[id];
        DATA *value = InlineValue(slot.inlineValue, label);
        if (slot.element == highseas::kWholeVariable)
            return value;
        return value->GetArrayElement(slot.element);
    }

    DATA *InlineValue(uint32_t index, const std::string &label)
    {
        if (wild_[index] != nullptr)
            return wild_[index];
        const highseas::Value &saved = state_.inlineValues[index];
        DATA *value = newValue_();
        value->SetType(detail::vmType(saved.type));
        if (saved.array)
            value->SetArraySize(static_cast<uint32_t>(detail::elementCount(saved)));
        wild_[index] = value; // before its contents: a reference inside may name it
        Fill(*value, saved, label);
        return value;
    }

    // A ref or an aref (`type`) into `into`.
    void Reference(DATA &into, const highseas::Reference &saved, highseas::Type type, const std::string &label)
    {
        // An aref names the attribute of an object; the game's own engine writes one whose object no global owns as
        // an aref to an aref value (that names itself): nothing to name.
        if (type == highseas::Type::ARef && WildType(saved) == highseas::Type::ARef)
        {
            ++summary_.emptied;
            warn_("aref '" + label + "' was saved without its object; it is left empty");
            return;
        }
        DATA *target = nullptr;
        switch (saved.kind)
        {
        case highseas::Reference::Kind::Empty:
            return;
        case highseas::Reference::Kind::Variable:
            target = Global(saved, label);
            break;
        case highseas::Reference::Kind::Inline:
            target = InlineValue(saved.inlineValue, label);
            break;
        case highseas::Reference::Kind::Earlier:
            target = Wild(saved.wild, label);
            break;
        }
        if (target == nullptr)
            return;
        if (type == highseas::Type::Ref)
        {
            into.SetReference(target);
            return;
        }
        ATTRIBUTES *attribute = target->AttributesClass; // of an object (HighSeasCheck)
        const std::string path(saved.path.view());
        if (attribute == nullptr)
            attribute = target->AttributesClass = new ATTRIBUTES(*compiler_.GetVSC());
        if (!path.empty())
            attribute = attribute->FindAClass(attribute, path.c_str());
        if (attribute == nullptr)
        {
            ++summary_.emptied;
            warn_("aref '" + label + "' names attribute '" + path +
                  "', which its object does not have; it is left empty");
            return;
        }
        into.SetAReference(attribute);
    }

    DATA *Global(const highseas::Reference &saved, const std::string &label)
    {
        const std::string name(saved.variable.view());
        const VarInfo *info = detail::declared(table_, name);
        if (info == nullptr)
        {
            ++summary_.emptied;
            warn_("reference '" + label + "' names variable '" + name +
                  "', which the program does not declare; it is left empty");
            return nullptr;
        }
        DATA *value = info->value.get();
        if (saved.element == highseas::kWholeVariable)
            return value;
        if (!value->IsArray() || saved.element >= value->GetArraySize())
        {
            ++summary_.emptied;
            warn_("reference '" + label + "' names element " + std::to_string(saved.element) + " of '" + name +
                  "', which has " + std::to_string(value->GetArraySize()) + "; it is left empty");
            return nullptr;
        }
        return value->GetArrayElement(saved.element);
    }

    const highseas::State &state_;
    VarTable &table_;
    VIRTUAL_COMPILER &compiler_;
    std::function<void(const std::string &)> warn_;
    std::function<DATA *()> newValue_;
    std::vector<uint32_t> codes_; // this program's code of each saved name
    std::vector<DATA *> wild_;    // by inline value: the value made or held for it
    std::vector<HeldReference> heldReferences_;
    HighSeasSummary summary_;
};

// The event table of the state (`__eventsData`, save_highseas) as this VM's handlers and posted events
// (script_events.hpp), or why it cannot be taken ("" in `problem` when it can), asked at the entry. Ported: handlers
// (flags 0), posted events without arguments and with arguments of the letters l, f, s and a, i, e naming a global (an
// element of it at most one index deep, an attribute path for a), the real-time mark (bNoTimeScale). Refused until they
// are ported: the letters b, w, p, c (the game's scripts post none), an argument holding a copy of an attribute no
// global owns, handler flags other than 0 and a message of an object (isThisObject).
inline script::EventState eventsOf(const HighSeasState &loaded, std::string &problem)
{
    script::EventState state;
    problem.clear();
    const auto fail = [&](const std::string &what) {
        problem = "its event table holds " + what + ", which this build does not restore yet";
        return script::EventState{};
    };
    for (const auto &event : loaded.events.handlers)
        for (const auto &handler : event.handlers)
        {
            if (handler.flags.view() != "0")
                return fail("a handler with the flags '" + std::string(handler.flags.view()) + "'");
            state.handlers.push_back({std::string(event.name.view()), std::string(handler.function.view())});
        }
    for (const auto &posted : loaded.events.posted)
    {
        const std::string name(posted.name.view());
        double period = 0;
        const auto text = posted.period.view();
        if (const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), period);
            error != std::errc() || end != text.data() + text.size() || !std::isfinite(period) ||
            period > std::numeric_limits<uint32_t>::max())
            return fail("the delay '" + std::string(text) + "' of event '" + name + "'");
        const auto realTime = posted.noTimeScale.null() ? "0" : posted.noTimeScale.view(); // null: older files
        if (realTime != "0" && realTime != "1")
            return fail("the real-time mark '" + std::string(realTime) + "' of event '" + name + "'");
        auto &out = state.posted.emplace_back();
        out.name = name;
        out.noTimeScale = realTime == "1";
        // Milliseconds left; one already due (a negative remainder) runs at the next frame, as in the game's engine.
        out.remaining = period <= 0 ? 0u : static_cast<uint32_t>(std::lround(period));
        if (!posted.hasMessage)
            continue;
        if (posted.isThisObject.view() != "0")
            return fail("a message of an object (event '" + name + "')");
        out.format = std::string(posted.format.view());
        for (size_t n = 0; n < posted.parameters.size(); ++n)
        {
            const auto &parameter = posted.parameters[n];
            const char letter = (*out.format)[n];
            const auto argument = [&] { return "argument " + std::to_string(n + 1) + " of event '" + name + "'"; };
            const auto value = parameter.value.view();
            const auto place = [&]() -> std::optional<script::NamedVariable> {
                script::NamedVariable variable{std::string(parameter.variable.view()), std::nullopt};
                if (parameter.indexes.size() > 1)
                    return std::nullopt;
                if (!parameter.indexes.empty())
                {
                    uint32_t element = 0;
                    const auto digits = parameter.indexes.front().view();
                    if (const auto [end, error] =
                            std::from_chars(digits.data(), digits.data() + digits.size(), element);
                        error != std::errc() || end != digits.data() + digits.size())
                        return std::nullopt;
                    variable.element = element;
                }
                return variable;
            };
            switch (letter)
            {
            case 'l': {
                int64_t number = 0;
                if (const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
                    error != std::errc() || end != value.data() + value.size())
                    return fail("the number '" + std::string(value) + "' as " + argument());
                out.parameters.emplace_back(number);
                break;
            }
            case 'f': {
                double number = 0;
                if (const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
                    error != std::errc() || end != value.data() + value.size())
                    return fail("the number '" + std::string(value) + "' as " + argument());
                out.parameters.emplace_back(number);
                break;
            }
            case 's':
                out.parameters.emplace_back(std::string(value));
                break;
            case 'a':
            case 'i':
            case 'e': {
                if (parameter.tree != nullptr)
                    return fail("a copy of an attribute no global owns as " + argument());
                const auto variable = place();
                if (!variable)
                    return fail("a place more than one index deep as " + argument());
                if (letter == 'a')
                {
                    script::NamedAttribute attribute{*variable, {}};
                    for (const auto &step : parameter.attributes)
                        attribute.path.emplace_back(step.view());
                    out.parameters.emplace_back(script::EventAttribute{std::move(attribute)});
                }
                else if (letter == 'i')
                    out.parameters.emplace_back(script::EventEntity{*variable});
                else
                    out.parameters.emplace_back(script::EventVariable{*variable});
                break;
            }
            default:
                return fail(std::string("an argument of the letter '") + letter + "' (" + argument() + ")");
            }
        }
    }
    return state;
}

// Why the running program (`table`, `codec`) cannot take the state (empty when it can), asked at the entry: from here
// on nothing of the state can fail. Sets `loaded.restored`.
inline LoadProblem checkHighSeasState(HighSeasState &loaded, const VarTable &table, const STRING_CODEC &codec)
{
    if (auto problem = HighSeasCheck(loaded.state, table, codec).Run(); !problem.empty())
        return problem;
    std::string events;
    loaded.restored = eventsOf(loaded, events);
    return {LoadRefusal::ForeignEngine, events};
}
} // namespace storm::save

#pragma once

// The script state of a save (COMPILER::SaveState): written by StateWriter (below), read in two steps.
//
// parseState reads the whole state and checks its structure before anything of the running
// game is touched: CoreImpl refuses a state that does not parse while the game is still there
// (StateFileProblem, ProcessStateLoading). Every value is consumed by the type the save wrote,
// so one variable the program cannot take no longer shifts the reading of all later ones.
//
// applyVariables then puts the values into the freshly loaded program in three passes: the
// arrays take their saved sizes, then the values, then the `ref` / `aref` variables. A reference
// is therefore bound to an array that already has its final storage (a resize reallocates the
// elements), and to an element index that exists.
//
// A saved variable the program cannot take (no longer declared, an object saved where the
// program declares a number, an array where it declares a single value, a reference to an
// element that does not exist) is reported and keeps its declared initial value; the other
// variables are restored. A scalar saved with another scalar type than declared is restored
// as saved: the script language changes a variable's type at run time (`int i; i += 0.5;`
// makes i a float, DATA::Plus), and the save wrote that run-time type.
//
// Layout (the original engine's; sizes are those of the arm64 and x86-64 builds):
//   string            vdword n (0 = null string), n bytes including the terminating zero
//   state             string program directory, vdword n + n strings (name codec),
//                     vdword n + n strings (segments), vdword n + n variables
//   variable          string name, uint32 type, uint32 elements, `elements` values of `type` (an emptied array: 0)
//   value             int32 | float | uintptr_t | string | object | ref | aref
//   object            uint64 legacy entity handle, attribute
//   attribute         vdword children, vdword name code, string value, `children` attributes
//   ref               vdword variable (0xffffffff = empty), vdword element (0xffffffff = none)
//   aref              vdword variable (0xffffffff = empty), vdword element, string path
//   fref              string function name (null = a null function reference)
// Under the wide number model (script_numbers.hpp) the state begins with vdword kWideMark (bytes ff ff ff ff ff), a
// program directory length no state can hold, and uint32 format; its int values are int64, its floats double.
// parseState refuses a state of the other model. Format 1 (an earlier test build's): as above. Format 3 (kWideFormat,
// written now; no build wrote a 2):
//   attribute         vdword children, vdword name code, vdword holds; holds 0: string value; holds 1: uint32 type
//                     (int, float, string, fref) and a value of it (a held value, ATTRIBUTES::Hold); then the children
//   the attribute references section is always there (vdword 0 when empty), each target with its uint32 type: ref
//                     (ref layout) or aref (aref layout)
//   after them the events (script_events.hpp; the HighSeas state model fills them):
//   events            vdword n + n handlers (string event, string function), vdword n + n posted events
//   posted event      string name, uint32 milliseconds remaining, uint8 no time scale (0, 1: PostEventNoTimeScale),
//                     string format (null: no arguments), one argument
//                     per letter: l int64, f double, s string, p uint64; a vdword kind (0 empty; 1 a global's
//                     attribute: place, string path, null for the root; 2 a copy: attribute); i, e vdword kind (0
//                     empty; 1 place)
//   place             string variable name ("#new n": a saved `new` array), uint32 element (0xffffffff: the whole)
// The `new` arrays the references reach follow the globals as variables of their own (save_references.hpp); a
// reference to one names its place, kNewArrayPlace + n.
//   after the variables and the `new` arrays, only when an attribute holds a script reference
//   (ATTRIBUTES::SetReference): vdword n, n times: the attribute as an aref (never empty), the target as a ref. An
//                     engine without this section refuses such a state ("bytes after the last variable").

#include "attributes.h"
#include "data.h"
#include "s_vartab.h"
#include "save_references.hpp"
#include "script_events.hpp"
#include "script_numbers.hpp"
#include "platform/jni_text.hpp"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cstring>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

namespace storm::save
{
inline constexpr uint32_t kNoIndex = 0xffffffff;
// Deeper attribute trees than any game writes; bounds the recursion on a damaged file.
inline constexpr size_t kMaxAttributeDepth = 512;
inline constexpr uint32_t kWideMark = 0xffffffff;
inline constexpr uint32_t kWideFormat = 3;

static_assert(sizeof(S_TOKEN_TYPE) == sizeof(uint32_t), "the save stores the variable type as 4 bytes");

inline const char *typeName(uint32_t type)
{
    switch (type)
    {
    case VAR_INTEGER:
        return "int";
    case VAR_FLOAT:
        return "float";
    case VAR_STRING:
        return "string";
    case VAR_OBJECT:
        return "object";
    case VAR_REFERENCE:
        return "ref";
    case VAR_AREFERENCE:
        return "aref";
    case VAR_FREF:
        return "fref";
    case VAR_PTR:
        return "pointer";
    default:
        return "an unknown type";
    }
}

// The value types a state holds.
inline bool knownType(uint32_t type)
{
    switch (type)
    {
    case VAR_INTEGER:
    case VAR_FLOAT:
    case VAR_STRING:
    case VAR_OBJECT:
    case VAR_REFERENCE:
    case VAR_AREFERENCE:
    case VAR_FREF:
    case VAR_PTR:
        return true;
    default:
        return false;
    }
}

// A bounds-checked cursor over the state bytes. A read past the end fails and leaves the value.
class StateReader
{
  public:
    // format: the wide state's format word, 0 for a narrow state.
    StateReader(const char *data, size_t size, size_t position = 0, uint32_t format = 0)
        : data_(data), size_(size), position_(position), format_(format)
    {
    }
    [[nodiscard]] uint32_t Format() const
    {
        return format_;
    }
    void SetFormat(uint32_t format)
    {
        format_ = format;
    }

    template <typename T> bool Raw(T &value)
    {
        static_assert(std::is_trivially_copyable_v<T>);
        if (size_ - position_ < sizeof(T))
            return false;
        memcpy(&value, data_ + position_, sizeof(T));
        position_ += sizeof(T);
        return true;
    }

    bool VDword(uint32_t &value)
    {
        uint8_t first;
        if (!Raw(first))
            return false;
        if (first < 0xfe)
        {
            value = first;
            return true;
        }
        if (first == 0xfe)
        {
            uint16_t word;
            if (!Raw(word))
                return false;
            value = word;
            return true;
        }
        return Raw(value);
    }

    // A null string (length 0) is nullopt. The stored length counts the terminating zero.
    bool String(std::optional<std::string> &value)
    {
        uint32_t length;
        if (!VDword(length))
            return false;
        if (length == 0)
        {
            value.reset();
            return true;
        }
        if (size_ - position_ < length || data_[position_ + length - 1] != '\0')
            return false;
        value.emplace(data_ + position_);
        position_ += length;
        return true;
    }

    size_t Position() const
    {
        return position_;
    }
    size_t Remaining() const
    {
        return size_ - position_;
    }

  private:
    const char *data_;
    size_t size_;
    size_t position_;
    uint32_t format_;
};

struct SavedVariable
{
    std::string name;
    uint32_t type = 0;
    uint32_t elements = 0;
    size_t values = 0; // offset of the first value
};

// An attribute that holds a script reference: where the attribute is (aref layout), and its target (ref layout).
struct SavedAttributeReference
{
    uint32_t variable = 0;
    uint32_t element = 0;
    std::optional<std::string> path;     // nullopt: the object's root attribute
    uint32_t targetType = VAR_REFERENCE; // VAR_REFERENCE or VAR_AREFERENCE (format 2)
    uint32_t targetVariable = 0;
    uint32_t targetElement = 0;
    std::optional<std::string> targetPath; // an aref's attribute below its target (nullopt: the root)
};

struct ParsedState
{
    uint32_t format = 0; // the wide state's format word, 0 for a narrow state
    std::optional<std::string> programDirectory;
    std::vector<std::string> codec; // name codec strings in saved order (null strings are not registered)
    std::vector<std::string> segments;
    std::vector<SavedVariable> variables;
    std::vector<SavedAttributeReference> attributeReferences;
    size_t events = 0; // the offset of the events (format 3), read again by readEvents at the load
};

// A record read for a load and checked (CoreImpl::ReadStateFile): the unpacked state and its structure.
struct LoadedState
{
    std::vector<char> raw;
    ParsedState ours;
};

// Where a value goes; NoSink only consumes it.
struct NoSink
{
    void Integer(int64_t)
    {
    }
    void Float(double)
    {
    }
    void Pointer(uintptr_t)
    {
    }
    void String(const std::optional<std::string> &)
    {
    }
    ATTRIBUTES *Object()
    {
        return nullptr;
    }
    VIRTUAL_COMPILER *Compiler()
    {
        return nullptr;
    }
    void Reference(uint32_t, uint32_t)
    {
    }
    void AReference(uint32_t, uint32_t, const std::optional<std::string> &)
    {
    }
    void Fref(const std::optional<std::string> &)
    {
    }
};

namespace detail
{
inline bool fail(std::string &error, const std::string &what, const StateReader &in)
{
    error = what + " (at byte " + std::to_string(in.Position()) + ")";
    return false;
}

// The value an attribute holds (format 2): uint32 type, then an int64, a double or a string (a string or a function's
// name). Made only for an attribute being filled (`compiler` set): a held value reports through the compiler, as a
// variable does (a NaN as a variable's NaN).
inline bool readHeld(StateReader &in, VIRTUAL_COMPILER *compiler, std::optional<DATA> &held, std::string &error)
{
    uint32_t type;
    if (!in.Raw(type))
        return fail(error, "truncated held value", in);
    const auto make = [&](S_TOKEN_TYPE as) -> DATA * {
        if (compiler == nullptr)
            return nullptr;
        DATA &value = held.emplace(as);
        value.SetVCompiler(compiler);
        return &value;
    };
    switch (type)
    {
    case VAR_INTEGER: {
        int64_t value;
        if (!in.Raw(value))
            return fail(error, "truncated held int", in);
        if (DATA *data = make(VAR_INTEGER))
            data->SetInteger(value);
        return true;
    }
    case VAR_FLOAT: {
        double value;
        if (!in.Raw(value))
            return fail(error, "truncated held float", in);
        if (DATA *data = make(VAR_FLOAT))
            data->SetFloat(value);
        return true;
    }
    case VAR_STRING:
    case VAR_FREF: {
        std::optional<std::string> text;
        if (!in.String(text))
            return fail(error, "truncated held string", in);
        if (text && !jni_text::IsUtf8(*text))
            spdlog::warn("Deserializing invalid utf8 string: {}", *text);
        if (DATA *data = make(static_cast<S_TOKEN_TYPE>(type)); data != nullptr && type == VAR_STRING)
            data->Set(text ? text->c_str() : nullptr);
        else if (data != nullptr)
            data->SetFref(text.value_or(""));
        return true;
    }
    default:
        return fail(error, "attribute holds a value of type " + std::to_string(type), in);
    }
}

// An attribute and its children. `self` (the object's root) takes the name and value itself;
// a child is created under `parent`. Both null: the attribute is only consumed. `compiler`: see readHeld.
inline bool readAttribute(StateReader &in, ATTRIBUTES *self, ATTRIBUTES *parent, size_t depth,
                          VIRTUAL_COMPILER *compiler, std::string &error)
{
    if ((self != nullptr || parent != nullptr) && compiler == nullptr)
        throw std::logic_error("an attribute is read into a tree without the compiler its held values report through");
    if (depth > kMaxAttributeDepth)
        return fail(error, "attributes nested deeper than " + std::to_string(kMaxAttributeDepth), in);
    uint32_t children, code, holds = 0;
    std::optional<std::string> value;
    std::optional<DATA> held;
    if (!in.VDword(children) || !in.VDword(code) || (in.Format() == kWideFormat && !in.VDword(holds)))
        return fail(error, "truncated attribute", in);
    if (holds > 1)
        return fail(error, "attribute holds " + std::to_string(holds), in);
    if (holds == 0 && !in.String(value))
        return fail(error, "truncated attribute", in);
    if (holds == 1 && !readHeld(in, compiler, held, error))
        return false;
    if (value && !jni_text::IsUtf8(*value))
        spdlog::warn("Deserializing invalid utf8 string: {}", *value);
    // Every child takes at least three bytes.
    if (children > in.Remaining() / 3)
        return fail(error, "attribute with " + std::to_string(children) + " children beyond the end of the data", in);
    ATTRIBUTES *node = self;
    if (parent != nullptr)
    {
        parent->SetAttribute(code, value ? value->c_str() : nullptr);
        node = parent->GetAttributeClassByCode(code);
    }
    else if (self != nullptr)
    {
        self->SetNameCode(code);
        self->SetValue(value ? value->c_str() : nullptr);
    }
    if (node != nullptr && held)
        node->Hold(*held);
    for (uint32_t n = 0; n < children; ++n)
        if (!readAttribute(in, nullptr, node, depth + 1, compiler, error))
            return false;
    return true;
}

// An int or a float in the width of the number model; a narrow float keeps its NaN bits.
template <typename Narrow, typename Wide> bool readNumber(StateReader &in, Wide &value)
{
    if (script::Numbers::wide())
        return in.Raw(value);
    Narrow narrow;
    if (!in.Raw(narrow))
        return false;
    if constexpr (std::is_floating_point_v<Narrow>)
        value = script::fromNativeFloat(narrow);
    else
        value = narrow;
    return true;
}
} // namespace detail

// One value of `type`, delivered to `sink`.
template <typename Sink> bool readValue(StateReader &in, uint32_t type, Sink &sink, std::string &error)
{
    switch (type)
    {
    case VAR_INTEGER: {
        int64_t value;
        if (!detail::readNumber<int32_t>(in, value))
            return detail::fail(error, "truncated int", in);
        sink.Integer(value);
        return true;
    }
    case VAR_FLOAT: {
        double value;
        if (!detail::readNumber<float>(in, value))
            return detail::fail(error, "truncated float", in);
        sink.Float(value);
        return true;
    }
    case VAR_PTR: {
        uintptr_t value;
        if (!in.Raw(value))
            return detail::fail(error, "truncated pointer", in);
        sink.Pointer(value);
        return true;
    }
    case VAR_STRING: {
        std::optional<std::string> value;
        if (!in.String(value))
            return detail::fail(error, "truncated string", in);
        if (value && !jni_text::IsUtf8(*value))
            spdlog::warn("Deserializing invalid utf8 string: {}", *value);
        sink.String(value);
        return true;
    }
    case VAR_OBJECT: {
        // Saves contain script attributes, not the runtime entities they once referenced
        // (OnLoad recreates those): the handle is consumed for file compatibility only.
        uint64_t legacyEntity;
        if (!in.Raw(legacyEntity))
            return detail::fail(error, "truncated object", in);
        return detail::readAttribute(in, sink.Object(), nullptr, 0, sink.Compiler(), error);
    }
    case VAR_FREF: {
        std::optional<std::string> function;
        if (!in.String(function))
            return detail::fail(error, "truncated fref", in);
        sink.Fref(function);
        return true;
    }
    case VAR_REFERENCE: {
        uint32_t variable, element = kNoIndex;
        if (!in.VDword(variable) || (variable != kNoIndex && !in.VDword(element)))
            return detail::fail(error, "truncated ref", in);
        sink.Reference(variable, element);
        return true;
    }
    case VAR_AREFERENCE: {
        uint32_t variable, element = kNoIndex;
        std::optional<std::string> path;
        if (!in.VDword(variable) || (variable != kNoIndex && (!in.VDword(element) || !in.String(path))))
            return detail::fail(error, "truncated aref", in);
        sink.AReference(variable, element, path);
        return true;
    }
    default:
        return detail::fail(error, "unknown value type " + std::to_string(type), in);
    }
}

// The variables section: a count, then the variables. Only the structure is read.
inline bool parseVariables(StateReader &in, std::vector<SavedVariable> &variables, std::string &error)
{
    uint32_t count;
    if (!in.VDword(count))
        return detail::fail(error, "truncated variable count", in);
    // A variable takes at least ten bytes (name, type, elements, value).
    if (count > in.Remaining() / 10)
        return detail::fail(error, std::to_string(count) + " variables beyond the end of the data", in);
    variables.clear();
    variables.reserve(count);
    NoSink skip;
    for (uint32_t n = 0; n < count; ++n)
    {
        SavedVariable variable;
        std::optional<std::string> name;
        if (!in.String(name) || !name || name->empty())
            return detail::fail(error, "variable #" + std::to_string(n) + " has no name", in);
        variable.name = std::move(*name);
        const auto where = [&] { return "variable #" + std::to_string(n) + " '" + variable.name + "': "; };
        if (!in.Raw(variable.type) || !in.Raw(variable.elements))
            return detail::fail(error, where() + "truncated header", in);
        // Checked here also for an array of no elements, whose type no value reads.
        if (!knownType(variable.type))
            return detail::fail(error, where() + "unknown value type " + std::to_string(variable.type), in);
        if (variable.elements > in.Remaining())
            return detail::fail(error, where() + std::to_string(variable.elements) + " elements", in);
        variable.values = in.Position();
        for (uint32_t element = 0; element < variable.elements; ++element)
        {
            std::string why;
            if (!readValue(in, variable.type, skip, why))
                return detail::fail(error, where() + "element " + std::to_string(element) + ": " + why, in);
        }
        variables.push_back(std::move(variable));
    }
    return true;
}

// The attribute references section, when the state has one: it is all that may follow the variables.
inline bool parseAttributeReferences(StateReader &in, std::vector<SavedAttributeReference> &references,
                                     std::string &error)
{
    references.clear();
    const bool typed = in.Format() == kWideFormat; // the section is always there, its targets typed
    if (in.Remaining() == 0 && !typed)
        return true;
    const size_t trailing = in.Remaining();
    uint32_t count;
    if (!in.VDword(count) || (count == 0 && !typed))
        return detail::fail(error, std::to_string(trailing) + " bytes after the last variable", in);
    // Entries are kept as they are read, never counted ahead: what is held is what the file's bytes hold.
    for (uint32_t n = 0; n < count; ++n)
    {
        SavedAttributeReference reference;
        if (!in.VDword(reference.variable) || reference.variable == kNoIndex || !in.VDword(reference.element) ||
            !in.String(reference.path) || (typed && !in.Raw(reference.targetType)))
            return detail::fail(error, "truncated attribute reference", in);
        if (reference.targetType != VAR_REFERENCE && reference.targetType != VAR_AREFERENCE)
            return detail::fail(error, "attribute reference of type " + std::to_string(reference.targetType), in);
        if (!in.VDword(reference.targetVariable) ||
            (reference.targetVariable != kNoIndex &&
             (!in.VDword(reference.targetElement) ||
              (reference.targetType == VAR_AREFERENCE && !in.String(reference.targetPath)))))
            return detail::fail(error, "truncated attribute reference", in);
        references.push_back(std::move(reference));
    }
    return true;
}

// The events (format 3, layout above) into `events`, or only checked when it is null; `compiler` is the program's,
// whose codec names the copied attributes' codes (after the load registered the state's names).
inline bool readEvents(StateReader &in, script::EventState *events, VIRTUAL_COMPILER *compiler, std::string &error)
{
    using namespace script;
    const auto name = [&](std::string &value, const char *what) {
        std::optional<std::string> text;
        if (!in.String(text) || !text || text->empty())
            return detail::fail(error, std::string("event: no ") + what, in);
        value = std::move(*text);
        return true;
    };
    const auto place = [&](NamedVariable &value) {
        uint32_t element;
        if (!name(value.variable, "variable name") || !in.Raw(element))
            return false;
        if (element != kNoIndex)
            value.element = element;
        return true;
    };
    uint32_t count;
    if (!in.VDword(count) || count > in.Remaining() / 2)
        return detail::fail(error, "event handlers beyond the end of the data", in);
    for (uint32_t n = 0; n < count; n++)
    {
        EventHandler handler;
        if (!name(handler.event, "event name") || !name(handler.function, "handler name"))
            return false;
        if (events)
            events->handlers.push_back(std::move(handler));
    }
    if (!in.VDword(count) || count > in.Remaining() / 6)
        return detail::fail(error, "posted events beyond the end of the data", in);
    for (uint32_t n = 0; n < count; n++)
    {
        PostedEvent event;
        uint8_t noTimeScale;
        if (!name(event.name, "event name") || !in.Raw(event.remaining) || !in.Raw(noTimeScale) ||
            !in.String(event.format))
            return detail::fail(error, "truncated posted event", in);
        if (noTimeScale > 1)
            return detail::fail(
                error, "posted event '" + event.name + "' has a time scale mark " + std::to_string(noTimeScale), in);
        event.noTimeScale = noTimeScale == 1;
        for (const char letter : event.format.value_or(""))
        {
            bool read = true;
            switch (letter)
            {
            case 'l': {
                int64_t value;
                read = in.Raw(value);
                event.parameters.emplace_back(value);
                break;
            }
            case 'f': {
                double value;
                read = in.Raw(value);
                event.parameters.emplace_back(value);
                break;
            }
            case 's': {
                std::optional<std::string> value;
                read = in.String(value) && value.has_value();
                event.parameters.emplace_back(value.value_or(""));
                break;
            }
            case 'p': {
                uint64_t value;
                read = in.Raw(value);
                event.parameters.emplace_back(value);
                break;
            }
            case 'a': {
                uint32_t kind;
                EventAttribute argument;
                if (!in.VDword(kind) || kind > 2)
                    return detail::fail(
                        error, "posted event '" + event.name + "': attribute argument of kind " + std::to_string(kind),
                        in);
                if (kind == 1)
                {
                    NamedAttribute target;
                    std::optional<std::string> path;
                    if (!place(target.owner) || !in.String(path))
                        return detail::fail(error, "truncated attribute argument", in);
                    for (size_t from = 0; path && from <= path->size();)
                    {
                        const size_t dot = std::min(path->find('.', from), path->size());
                        target.path.push_back(path->substr(from, dot - from));
                        from = dot + 1;
                    }
                    argument.target = std::move(target);
                }
                else if (kind == 2)
                {
                    auto tree = events ? std::make_shared<ATTRIBUTES>(*compiler->GetVSC()) : nullptr;
                    if (!detail::readAttribute(in, tree.get(), nullptr, 0, events ? compiler : nullptr, error))
                        return false;
                    argument.target = std::move(tree);
                }
                event.parameters.emplace_back(std::move(argument));
                break;
            }
            case 'i':
            case 'e': {
                uint32_t kind;
                std::optional<NamedVariable> target;
                if (!in.VDword(kind) || kind > 1)
                    return detail::fail(
                        error, "posted event '" + event.name + "': variable argument of kind " + std::to_string(kind),
                        in);
                if (kind == 1 && !place(target.emplace()))
                    return detail::fail(error, "truncated variable argument", in);
                if (letter == 'i')
                    event.parameters.emplace_back(EventEntity{std::move(target)});
                else
                    event.parameters.emplace_back(EventVariable{std::move(target)});
                break;
            }
            default:
                return detail::fail(
                    error, "posted event '" + event.name + "' has format letter '" + std::string(1, letter) + "'", in);
            }
            if (!read)
                return detail::fail(error, "truncated argument of posted event '" + event.name + "'", in);
        }
        if (events)
            events->posted.push_back(std::move(event));
    }
    return true;
}

// Why the load entry refuses a state of Caribbean Legend's own engine (one without the wide mark, below).
inline constexpr char kHighSeasRefusal[] =
    "it was written by Caribbean Legend's own engine, whose saves this build does not load yet";

// Whether a state begins with kWideMark, which only this engine's wide states carry: under the HighSeas state model a
// state without it is one Caribbean Legend's own engine wrote (CoreImpl::ReadStateFile), whose program directory
// string stands there.
inline bool hasWideMark(const char *data, size_t size)
{
    StateReader head(data, size);
    uint32_t mark = 0;
    return head.VDword(mark) && mark == kWideMark;
}

// The whole state, of the running game's number model; it must end exactly where its last variable (or its attribute
// references section) ends. Under the wide model it begins with the mark and the format word (the load entry sends a
// state without the mark to the reader of the game's own engine's format).
inline bool parseState(const char *data, size_t size, ParsedState &state, std::string &error)
{
    StateReader in(data, size);
    state = {};
    if (script::Numbers::wide())
    {
        uint32_t mark, format;
        if (!in.VDword(mark) || mark != kWideMark || !in.Raw(format))
            return detail::fail(error, "no wide mark and format word", in);
        // Format 1 (an earlier test build's) still loads: its attributes hold text only, it has no events.
        if (format != 1 && format != kWideFormat)
            return detail::fail(error, "unknown format word " + std::to_string(format), in);
        in.SetFormat(format);
        state.format = format;
    }
    else if (hasWideMark(data, size))
    {
        error = "it has 64-bit numbers: written under the wide number model";
        return false;
    }
    if (!in.String(state.programDirectory))
        return detail::fail(error, "truncated program directory", in);
    uint32_t count;
    if (!in.VDword(count) || count > in.Remaining())
        return detail::fail(error, "truncated name codec", in);
    for (uint32_t n = 0; n < count; ++n)
    {
        std::optional<std::string> name;
        if (!in.String(name))
            return detail::fail(error, "truncated name codec string #" + std::to_string(n), in);
        if (name)
            state.codec.push_back(std::move(*name));
    }
    if (!in.VDword(count) || count > in.Remaining())
        return detail::fail(error, "truncated segment list", in);
    for (uint32_t n = 0; n < count; ++n)
    {
        std::optional<std::string> segment;
        if (!in.String(segment) || !segment)
            return detail::fail(error, "segment #" + std::to_string(n) + " has no name", in);
        state.segments.push_back(std::move(*segment));
    }
    if (!parseVariables(in, state.variables, error) || !parseAttributeReferences(in, state.attributeReferences, error))
        return false;
    if (in.Format() == kWideFormat)
    {
        state.events = in.Position();
        if (!readEvents(in, nullptr, nullptr, error))
            return false;
    }
    if (in.Remaining() != 0)
        return detail::fail(error, std::to_string(in.Remaining()) + " bytes after the last variable", in);
    return true;
}

namespace detail
{
// A reference target: a global variable, a loaded `new` array (place kNewArrayPlace + n), or one element of either.
inline DATA *referenceTarget(VarTable &table, const std::vector<DATA *> &newArrays, const std::string &name,
                             uint32_t variable, uint32_t element,
                             const std::function<void(const std::string &)> &report)
{
    const bool isNew = variable >= kNewArrayPlace;
    const VarInfo *info = isNew ? nullptr : table.GetVarX(variable);
    DATA *value = isNew
                      ? (variable - kNewArrayPlace < newArrays.size() ? newArrays[variable - kNewArrayPlace] : nullptr)
                      : (info ? info->value.get() : nullptr);
    if (value == nullptr)
    {
        report("Load: reference '" + name + "' names variable #" + std::to_string(variable) +
               ", which the program does not have; it is left empty");
        return nullptr;
    }
    if (element == kNoIndex)
        return value;
    if (!value->IsArray() || element >= value->GetArraySize())
    {
        report("Load: reference '" + name + "' names element " + std::to_string(element) + " of '" +
               (isNew ? NewArrayName(variable - kNewArrayPlace) : info->name) + "', which has " +
               std::to_string(value->GetArraySize()) + "; it is left empty");
        return nullptr;
    }
    return value->GetArrayElement(element);
}
} // namespace detail

// Puts the parsed variables into `table` (the program the state was saved from, just loaded), `compiler` the program's:
// its codec names the attributes' codes, its values report through it. `data` is the buffer that parseVariables /
// parseState accepted. Reports every saved value that is left (see the top of this file); `report` receives one line
// each.
// `newArray` makes an empty value in the program's pool of `new` arrays, for each one the state saved; the loaded ones
// are returned in the order of their places.
inline std::vector<DATA *> applyVariables(const char *data, size_t size, const std::vector<SavedVariable> &saved,
                                          VarTable &table, VIRTUAL_COMPILER &compiler,
                                          const std::function<void(const std::string &)> &report,
                                          const std::function<DATA *()> &newArray, uint32_t format = 0)
{
    const auto isScalar = [](uint32_t type) { return type == VAR_INTEGER || type == VAR_FLOAT || type == VAR_STRING; };
    struct Target
    {
        const SavedVariable *saved;
        DATA *value;
    };
    std::vector<Target> targets;
    targets.reserve(saved.size());

    std::vector<DATA *> newArrays;

    // 1. Where each variable goes, and the saved array sizes.
    for (const auto &variable : saved)
    {
        if (variable.name.starts_with('#'))
        {
            if (variable.name != NewArrayName(static_cast<uint32_t>(newArrays.size())))
            {
                report("Load: '" + variable.name + "' is no saved new array of this engine; its saved value is left");
                continue;
            }
            DATA *value = newArray();
            value->SetType(static_cast<S_TOKEN_TYPE>(variable.type));
            value->SetArraySize(variable.elements);
            newArrays.push_back(value);
            targets.push_back({&variable, value});
            continue;
        }
        const size_t code = table.FindVar(variable.name);
        const VarInfo *info = code == INVALID_VAR_CODE ? nullptr : table.GetVarX(code);
        if (info == nullptr || info->value == nullptr)
        {
            report("Load: variable '" + variable.name + "' is not declared by the program; its saved value is left");
            continue;
        }
        if (info->type != variable.type && !(isScalar(info->type) && isScalar(variable.type)))
        {
            report("Load: variable '" + variable.name + "' is declared " + typeName(info->type) + " but saved as " +
                   typeName(variable.type) + "; its saved value is left");
            continue;
        }
        DATA *value = info->value.get();
        if (value->IsArray())
        {
            if (variable.elements != value->GetArraySize())
            {
                value->SetElementsNum(variable.elements);
                table.SetElementsNum(code, variable.elements);
            }
        }
        else if (variable.elements != 1)
        {
            report("Load: variable '" + variable.name + "' is declared a single value but saved as an array of " +
                   std::to_string(variable.elements) + "; its saved value is left");
            continue;
        }
        if (info->type != variable.type)
            spdlog::warn("Load: variable '{}' is declared {} and was saved as {} (its type changed at run time, or "
                         "the scripts changed); restored as saved",
                         variable.name, typeName(info->type), typeName(variable.type));
        targets.push_back({&variable, value});
    }

    const auto place = [&](const std::string &name, uint32_t variable, uint32_t element) {
        return detail::referenceTarget(table, newArrays, name, variable, element, report);
    };

    struct Sink
    {
        DATA *target;
        const std::string *name;
        VIRTUAL_COMPILER *compiler;
        const decltype(place) *resolve;

        void Integer(int64_t value)
        {
            target->SetInteger(value);
        }
        void Float(double value)
        {
            target->SetFloat(value);
        }
        void Pointer(uintptr_t value)
        {
            target->SetPtr(value);
        }
        void String(const std::optional<std::string> &value)
        {
            target->Set(value ? value->c_str() : nullptr);
        }
        void Fref(const std::optional<std::string> &function)
        {
            target->SetFref(function.value_or(""));
        }
        ATTRIBUTES *Object()
        {
            target->Set(invalid_entity);
            if (target->AttributesClass == nullptr)
                target->AttributesClass = new ATTRIBUTES(*compiler->GetVSC());
            return target->AttributesClass;
        }
        VIRTUAL_COMPILER *Compiler()
        {
            return compiler;
        }
        void Reference(uint32_t variable, uint32_t element)
        {
            if (variable == kNoIndex)
                return; // saved empty
            if (DATA *value = (*resolve)(*name, variable, element))
                target->SetReference(value);
        }
        void AReference(uint32_t variable, uint32_t element, const std::optional<std::string> &path)
        {
            if (variable == kNoIndex)
                return; // saved empty
            DATA *owner = (*resolve)(*name, variable, element);
            if (owner == nullptr)
                return;
            if (owner->AttributesClass == nullptr)
                owner->AttributesClass = new ATTRIBUTES(*compiler->GetVSC());
            // No path: the object's root attribute itself.
            target->SetAReference(path ? owner->AttributesClass->CreateSubAClass(owner->AttributesClass, path->c_str())
                                       : owner->AttributesClass);
        }
    };

    // 2. The values, 3. the references, now that every array has its saved size.
    for (const bool references : {false, true})
        for (const auto &[variable, value] : targets)
        {
            if ((variable->type == VAR_REFERENCE || variable->type == VAR_AREFERENCE) != references)
                continue;
            StateReader in(data, size, variable->values, format);
            for (uint32_t element = 0; element < variable->elements; ++element)
            {
                Sink sink{value->IsArray() ? value->GetArrayElement(element) : value, &variable->name, &compiler,
                          &place};
                std::string error;
                // parseVariables accepted these bytes: a failure here is a defect of this reader.
                if (!readValue(in, variable->type, sink, error))
                    throw std::logic_error("Load: variable '" + variable->name + "' no longer reads: " + error);
            }
        }
    return newArrays;
}
// Puts the saved attribute references into the attributes applyVariables restored (after it, so that every array has
// its saved size). An attribute or a target the program no longer has is reported and left without the reference.
inline void applyAttributeReferences(const std::vector<SavedAttributeReference> &saved, VarTable &table,
                                     const std::vector<DATA *> &newArrays, VIRTUAL_COMPILER &compiler,
                                     const std::function<void(const std::string &)> &report)
{
    for (const auto &reference : saved)
    {
        const std::string name = "attribute " + (reference.path ? *reference.path : std::string("(root)"));
        DATA *owner = detail::referenceTarget(table, newArrays, name, reference.variable, reference.element, report);
        if (owner == nullptr)
            continue;
        ATTRIBUTES *root = owner->AttributesClass;
        ATTRIBUTES *attribute =
            root == nullptr || !reference.path ? root : root->FindAClass(root, reference.path->c_str());
        if (attribute == nullptr)
        {
            report("Load: the " + name + " that held a script reference is not in the restored state; left empty");
            continue;
        }
        if (reference.targetVariable == kNoIndex)
        {
            // saved empty: an aref comes back as an empty aref, as an aref variable does; a ref saved empty (reported
            // at the save) leaves the attribute plain, a held ref is never unset
            if (reference.targetType == VAR_AREFERENCE)
            {
                DATA empty(VAR_AREFERENCE);
                empty.SetVCompiler(&compiler);
                attribute->Hold(empty);
            }
            continue;
        }
        DATA *target =
            detail::referenceTarget(table, newArrays, name, reference.targetVariable, reference.targetElement, report);
        if (target == nullptr)
            continue;
        if (reference.targetType == VAR_REFERENCE)
        {
            attribute->SetReference(target);
            continue;
        }
        if (target->AttributesClass == nullptr)
        {
            report("Load: the " + name + " held an aref to a variable without attributes; left empty");
            continue;
        }
        DATA aref(VAR_AREFERENCE);
        aref.SetVCompiler(&compiler);
        aref.SetAReference(reference.targetPath ? target->AttributesClass->CreateSubAClass(
                                                      target->AttributesClass, reference.targetPath->c_str())
                                                : target->AttributesClass);
        attribute->Hold(aref);
    }
}

// The writer of the layout above; COMPILER::SerializeState writes the state with it. A value the load could not take
// back as it is (an element of another type than its array, a reference to no global) is reported through the
// compiler and written in the form the load reads.
class StateWriter
{
  public:
    explicit StateWriter(VIRTUAL_COMPILER &compiler) : compiler_(compiler)
    {
    }
    std::vector<char> take()
    {
        return std::move(bytes_);
    }

    void data(const void *data, uint32_t size)
    {
        if (data == nullptr)
            return;
        const auto *bytes = static_cast<const char *>(data);
        bytes_.insert(bytes_.end(), bytes, bytes + size);
    }
    void vdword(uint32_t v)
    {
        if (v < 0xfe)
        {
            const auto byte = static_cast<uint8_t>(v);
            data(&byte, sizeof(byte));
        }
        else if (v < 0xffff)
        {
            const uint8_t mark = 0xfe;
            data(&mark, sizeof(mark));
            const auto word = static_cast<uint16_t>(v);
            data(&word, sizeof(word));
        }
        else
        {
            const uint8_t mark = 0xff;
            data(&mark, sizeof(mark));
            data(&v, sizeof(v));
        }
    }
    void string(const char *text)
    {
        if (text == nullptr)
        {
            vdword(0);
            return;
        }
        const uint32_t n = static_cast<uint32_t>(strlen(text)) + 1;
        vdword(n);
        data(text, n);
    }
    // The global variable `name`; its references are written as the places of `references`.
    void variable(DATA *value, const char *name, const ReferenceIndex &references)
    {
        references_ = &references;
        name_ = name;
        this->value(value, false);
        references_ = nullptr;
        name_ = "";
    }
    // A copied attribute tree a posted event hands on (`label` names the argument in reports).
    void eventArgument(ATTRIBUTES *tree, const std::string &label)
    {
        name_ = label.c_str();
        object_ = nullptr;
        path_.clear();
        pathUnnamed_ = false;
        attributes(tree);
        name_ = "";
    }
    void attributes(ATTRIBUTES *root)
    {
        const bool holds = script::Numbers::wide(); // format 2's nodes say whether they hold a value
        if (root == nullptr)
        {
            vdword(0);       // number of subclasses
            string(nullptr); // attribute name
            if (holds)
                vdword(0);
            string(nullptr); // attribute value
            return;
        }
        auto *held = static_cast<DATA *>(root->GetHeld());
        if (held != nullptr && (held->GetType() == VAR_REFERENCE || held->GetType() == VAR_AREFERENCE))
        {
            attributeReference(*held);
            held = nullptr; // the node itself has no text
        }
        vdword(root->GetAttributesNum()); // number of subclasses
        vdword(root->GetThisNameCode());
        if (holds)
            vdword(held != nullptr ? 1 : 0);
        if (held != nullptr && holds)
        {
            const S_TOKEN_TYPE type = held->GetType();
            data(&type, sizeof(type));
            value(held, true);
        }
        else
        {
            if (held != nullptr)
                compiler_.SetError("Save: attribute '%s.%s' holds a value this save format cannot keep; its text is "
                                   "saved",
                                   name_, path_.c_str());
            string(root->GetThisAttr());
        }
        for (uint32_t n = 0; n < root->GetAttributesNum(); n++)
        {
            const size_t length = path_.size();
            const bool unnamed = pathUnnamed_;
            const char *raw = root->GetAttributeClass(n)->GetThisName();
            const std::string_view name = raw != nullptr ? raw : "";
            // A path names an attribute only when no step on it is empty or holds a dot (the load splits at dots, and
            // an empty path is the root).
            pathUnnamed_ = unnamed || name.empty() || name.find('.') != std::string_view::npos;
            if (!path_.empty())
                path_ += '.';
            path_ += name;
            attributes(root->GetAttributeClass(n));
            path_.resize(length);
            pathUnnamed_ = unnamed;
        }
    }
    // The attribute references section (layout above), after the last variable; a narrow state has it only when
    // there is one.
    void attributeReferences()
    {
        const bool typed = script::Numbers::wide();
        if (attributeReferences_.empty() && !typed)
            return;
        vdword(static_cast<uint32_t>(attributeReferences_.size()));
        for (const auto &reference : attributeReferences_)
        {
            vdword(reference.variable);
            vdword(reference.element);
            string(reference.path ? reference.path->c_str() : nullptr);
            if (typed)
                data(&reference.targetType, sizeof(reference.targetType));
            vdword(reference.targetVariable);
            if (reference.targetVariable == kNoIndex)
                continue;
            vdword(reference.targetElement);
            if (reference.targetType == VAR_AREFERENCE)
                string(reference.targetPath ? reference.targetPath->c_str() : nullptr);
        }
    }

  private:
    // element: an array's element, written without the type and count its array has.
    void value(DATA *pV, bool element)
    {
        if (pV == nullptr)
        {
            compiler_.SetError("Zero Variable Pointer");
            return;
        }
        if (!element)
        {
            const S_TOKEN_TYPE type = pV->GetType();
            data(&type, sizeof(type));
            const uint32_t n = pV->IsArray() ? pV->GetArraySize() : 1;
            data(&n, sizeof(n));
        }
        if (pV->IsArray())
        {
            // Elements carry no type of their own in the save: the load reads each with the array's
            // type. An element whose type changed at run time (`a[i] += 0.5` in an int array,
            // DATA::Plus) is written converted to it, or every value after it would be misread.
            const S_TOKEN_TYPE arrayType = pV->GetType();
            for (uint32_t n = 0; n < pV->GetArraySize(); n++)
            {
                DATA *item = pV->GetArrayElement(n);
                const S_TOKEN_TYPE itemType = item->GetType();
                if (itemType == arrayType)
                {
                    value(item, true);
                    continue;
                }
                DATA converted(arrayType);
                converted.SetVCompiler(&compiler_);
                const auto isScalar = [](S_TOKEN_TYPE type) {
                    return type == VAR_INTEGER || type == VAR_FLOAT || type == VAR_STRING;
                };
                const bool scalar = isScalar(arrayType) && isScalar(itemType);
                if (scalar)
                {
                    int64_t integer;
                    double real;
                    const char *text;
                    if (itemType == VAR_INTEGER && item->Get(integer))
                        converted.SetInteger(integer);
                    else if (itemType == VAR_FLOAT && item->Get(real))
                        converted.SetFloat(real);
                    else if (itemType == VAR_STRING && item->Get(text))
                        converted.Set(text);
                    converted.Convert(arrayType);
                }
                compiler_.SetError("Save: element %u of '%s' is %s in an array of %s; saved %s", n, name_,
                                   typeName(itemType), typeName(arrayType), scalar ? "converted" : "as an empty value");
                value(&converted, true);
            }
            return;
        }
        switch (pV->GetType())
        {
        case VAR_INTEGER:
            number<int32_t, int64_t>(pV);
            break;
        case VAR_PTR: {
            uintptr_t pointer;
            pV->GetPtr(pointer);
            data(&pointer, sizeof(pointer));
            break;
        }
        case VAR_FLOAT:
            number<float, double>(pV);
            break;
        case VAR_STRING: {
            const char *text;
            pV->Get(text);
            string(text);
            break;
        }
        case VAR_OBJECT: {
            entid_t id;
            pV->Get(id);
            data(&id, sizeof(id));
            object_ = pV;
            path_.clear();
            pathUnnamed_ = false;
            attributes(pV->AttributesClass);
            break;
        }
        case VAR_REFERENCE: {
            if (pV->GetReference() == nullptr)
            {
                vdword(0xffffffff); // uninitialized reference
                return;
            }
            // The chain is resolved by address, never followed through memory that may be freed
            // (save_references.hpp).
            const auto place = references_->Variable(pV);
            if (!place)
            {
                compiler_.SetError("Ghost reference: '%s' names no global variable and is saved empty", name_);
                vdword(0xffffffff); // reference to none
                return;
            }
            vdword(place->variable);
            vdword(place->element);
            break;
        }
        case VAR_FREF:
            string(pV->sValue.empty() ? nullptr : pV->sValue.c_str());
            break;
        case VAR_AREFERENCE: {
            if (pV->AReferenceDangling())
            {
                // The game leaves such arefs behind (reload.c reload_locator_ref names the quest reload's fake
                // locator, deleted once the location loaded); no script may read them. Cleared: the next save is
                // silent, and the variable holds what loading this save gives it.
                compiler_.SetWarning("aref '%s' names a deleted attribute: saved empty and cleared", name_);
                pV->AttributesClass = nullptr;
            }
            if (pV->AttributesClass == nullptr)
            {
                vdword(0xffffffff);
                break;
            }
            const AttributePlace *place = references_->Attribute(pV->AttributesClass);
            if (place == nullptr)
            {
                // An attribute of a local object or of an entity.
                compiler_.SetError("Ghost A reference: '%s' names no attribute of a saved object and is saved empty",
                                   name_);
                vdword(0xffffffff);
                break;
            }
            if (place->nameless)
            {
                vdword(0xffffffff);
                break;
            }
            vdword(place->owner.variable);
            vdword(place->owner.element);
            string(place->path.empty() ? nullptr : place->path.c_str());
            break;
        }
        default:
            compiler_.SetError("Save: '%s' is of a type a save cannot hold (%u)", name_,
                               static_cast<uint32_t>(pV->GetType()));
            break;
        }
    }

    // An int or a float in the width of the number model.
    template <typename Narrow, typename Wide> void number(DATA *value)
    {
        if (script::Numbers::wide())
        {
            Wide wide;
            value->Get(wide);
            data(&wide, sizeof(wide));
            return;
        }
        Narrow narrow;
        value->Get(narrow);
        data(&narrow, sizeof(narrow));
    }

    // An attribute of the object being written holds a `ref` or an `aref`.
    void attributeReference(DATA &held)
    {
        const bool aref = held.GetType() == VAR_AREFERENCE;
        if (aref && !script::Numbers::wide())
        {
            compiler_.SetError("Save: attribute '%s.%s' holds an aref, which this save format cannot keep; not saved",
                               name_, path_.c_str());
            return;
        }
        const auto owner = references_ == nullptr ? std::nullopt : references_->Place(object_);
        if (!owner)
        {
            // a copy (an event's argument) or an element saved converted: nothing can name the attribute at a load
            compiler_.SetError("Save: attribute '%s.%s' holds a script reference, but no global variable owns it; the "
                               "reference is not saved",
                               name_, path_.c_str());
            return;
        }
        if (pathUnnamed_)
        {
            compiler_.SetError("Save: attribute '%s.%s' holds a script reference, but its path has an empty or dotted "
                               "name a load cannot find again; the reference is not saved",
                               name_, path_.c_str());
            return;
        }
        SavedAttributeReference reference{owner->variable, owner->element,
                                          path_.empty() ? std::nullopt : std::optional(path_)};
        reference.targetType = held.GetType();
        reference.targetVariable = kNoIndex;
        if (aref)
        {
            if (held.AReferenceDangling())
            {
                // as an aref variable: saved empty and cleared, so the next save is silent
                compiler_.SetWarning("aref attribute '%s.%s' names a deleted attribute: saved empty and cleared", name_,
                                     path_.c_str());
                held.AttributesClass = nullptr;
            }
            else if (held.AttributesClass == nullptr)
                ; // saved empty, as an aref variable is
            else if (const auto place = references_->Locate(held.AttributesClass); place && !place->nameless)
            {
                reference.targetVariable = place->owner.variable;
                reference.targetElement = place->owner.element;
                if (!place->path.empty())
                    reference.targetPath = place->path;
            }
            else
                compiler_.SetError("Ghost A reference: attribute '%s.%s' names no attribute of a saved object and is "
                                   "saved empty",
                                   name_, path_.c_str());
        }
        else if (const auto place = references_->Place(held.GetReference()))
        {
            reference.targetVariable = place->variable;
            reference.targetElement = place->element;
        }
        else
            compiler_.SetError("Ghost reference: attribute '%s.%s' names no global variable and is saved empty", name_,
                               path_.c_str());
        attributeReferences_.push_back(std::move(reference));
    }

    VIRTUAL_COMPILER &compiler_;
    std::vector<char> bytes_;
    DATA *object_ = nullptr;   // the object whose attributes are being written
    std::string path_;         // of the attribute being written, below object_'s root
    bool pathUnnamed_ = false; // a step of path_ is empty or holds a dot
    std::vector<SavedAttributeReference> attributeReferences_;
    const ReferenceIndex *references_ = nullptr;
    const char *name_ = "";
};

// The events (format 3), after the attribute references section.
inline void writeEvents(StateWriter &out, const script::EventState &events)
{
    using namespace script;
    const auto place = [&](const NamedVariable &value) {
        out.string(value.variable.c_str());
        const uint32_t element = value.element.value_or(kNoIndex);
        out.data(&element, sizeof(element));
    };
    out.vdword(static_cast<uint32_t>(events.handlers.size()));
    for (const auto &handler : events.handlers)
    {
        out.string(handler.event.c_str());
        out.string(handler.function.c_str());
    }
    out.vdword(static_cast<uint32_t>(events.posted.size()));
    for (const auto &event : events.posted)
    {
        out.string(event.name.c_str());
        out.data(&event.remaining, sizeof(event.remaining));
        const uint8_t noTimeScale = event.noTimeScale ? 1 : 0;
        out.data(&noTimeScale, sizeof(noTimeScale));
        out.string(event.format ? event.format->c_str() : nullptr);
        for (const auto &parameter : event.parameters)
        {
            if (const auto *number = std::get_if<int64_t>(&parameter))
                out.data(number, sizeof(*number));
            else if (const auto *real = std::get_if<double>(&parameter))
                out.data(real, sizeof(*real));
            else if (const auto *text = std::get_if<std::string>(&parameter))
                out.string(text->c_str());
            else if (const auto *pointer = std::get_if<uint64_t>(&parameter))
                out.data(pointer, sizeof(*pointer));
            else if (const auto *attribute = std::get_if<EventAttribute>(&parameter))
            {
                if (const auto *target = std::get_if<NamedAttribute>(&attribute->target))
                {
                    out.vdword(1);
                    place(target->owner);
                    std::string path;
                    for (const auto &step : target->path)
                        path += (path.empty() ? "" : ".") + step;
                    out.string(target->path.empty() ? nullptr : path.c_str());
                }
                else if (const auto *tree = std::get_if<AttributeTree>(&attribute->target))
                {
                    out.vdword(2);
                    out.eventArgument(tree->get(), "PostEvent(\"" + event.name + "\") argument " +
                                                       std::to_string(&parameter - event.parameters.data() + 1));
                }
                else
                    out.vdword(0);
            }
            else if (const auto *entity = std::get_if<EventEntity>(&parameter))
            {
                out.vdword(entity->object ? 1 : 0);
                if (entity->object)
                    place(*entity->object);
            }
            else
            {
                const auto &variable = std::get<EventVariable>(parameter);
                out.vdword(variable.variable ? 1 : 0);
                if (variable.variable)
                    place(*variable.variable);
            }
        }
    }
}

// The `new` arrays the references of the state reach, after its globals.
inline void writeNewArrays(StateWriter &out, const ReferenceIndex &references)
{
    for (uint32_t n = 0; n < references.NewArrays().size(); ++n)
    {
        const std::string name = NewArrayName(n);
        out.string(name.c_str());
        out.variable(references.NewArrays()[n], name.c_str(), references);
    }
}

// The head of the state, up to its variables: the wide model's mark and format word, the program directory, the names
// of `codec` in the order its Get and GetNext walk them (registered again in that order on load, every name gets its
// saved code back), the segment the program is loaded from (the scripts load the others themselves), and the number of
// variables that follow.
template <class Codec>
void writeHead(StateWriter &out, const char *programDirectory, Codec &codec, const std::string &segment,
               uint32_t variables)
{
    if (script::Numbers::wide())
    {
        out.vdword(kWideMark);
        out.data(&kWideFormat, sizeof(kWideFormat));
    }
    out.string(programDirectory);
    out.vdword(codec.GetNum());
    for (uint32_t n = 0; n < codec.GetNum(); n++)
        out.string(n == 0 ? codec.Get() : codec.GetNext());
    out.vdword(1);
    out.string(segment.c_str());
    out.vdword(variables);
}
} // namespace storm::save

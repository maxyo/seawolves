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
// parseState refuses a state of the other model. Format 1: as above. Format 2 (kWideFormat, written now):
//   attribute         vdword children, vdword name code, vdword holds; holds 0: string value; holds 1: uint32 type
//                     (int, float, string, fref) and a value of it (a held value, ATTRIBUTES::Hold); then the children
//   the attribute references section is always there (vdword 0 when empty), each target with its uint32 type: ref
//                     (ref layout) or aref (aref layout)

#include "attributes.h"
#include "data.h"
#include "s_vartab.h"
#include "save_references.hpp"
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
inline constexpr uint32_t kWideFormat = 2;
inline constexpr uint32_t kHeldValuesFormat = 2; // the first format whose attributes say whether they hold a value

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
// name).
inline bool readHeld(StateReader &in, std::optional<DATA> &held, std::string &error)
{
    uint32_t type;
    if (!in.Raw(type))
        return fail(error, "truncated held value", in);
    switch (type)
    {
    case VAR_INTEGER: {
        int64_t value;
        if (!in.Raw(value))
            return fail(error, "truncated held int", in);
        held.emplace(VAR_INTEGER).SetInteger(value);
        return true;
    }
    case VAR_FLOAT: {
        double value;
        if (!in.Raw(value))
            return fail(error, "truncated held float", in);
        held.emplace(VAR_FLOAT).SetFloat(value);
        return true;
    }
    case VAR_STRING:
    case VAR_FREF: {
        std::optional<std::string> text;
        if (!in.String(text))
            return fail(error, "truncated held string", in);
        if (text && !jni_text::IsUtf8(*text))
            spdlog::warn("Deserializing invalid utf8 string: {}", *text);
        if (type == VAR_STRING)
            held.emplace(VAR_STRING).Set(text ? text->c_str() : nullptr);
        else
            held.emplace(VAR_FREF).SetFref(text.value_or(""));
        return true;
    }
    default:
        return fail(error, "attribute holds a value of type " + std::to_string(type), in);
    }
}

// An attribute and its children. `self` (the object's root) takes the name and value itself;
// a child is created under `parent`. Both null: the attribute is only consumed.
inline bool readAttribute(StateReader &in, ATTRIBUTES *self, ATTRIBUTES *parent, size_t depth, std::string &error)
{
    if (depth > kMaxAttributeDepth)
        return fail(error, "attributes nested deeper than " + std::to_string(kMaxAttributeDepth), in);
    uint32_t children, code, holds = 0;
    std::optional<std::string> value;
    std::optional<DATA> held;
    if (!in.VDword(children) || !in.VDword(code) || (in.Format() >= kHeldValuesFormat && !in.VDword(holds)))
        return fail(error, "truncated attribute", in);
    if (holds > 1)
        return fail(error, "attribute holds " + std::to_string(holds), in);
    if (holds == 0 && !in.String(value))
        return fail(error, "truncated attribute", in);
    if (holds == 1 && !readHeld(in, held, error))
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
        if (!readAttribute(in, nullptr, node, depth + 1, error))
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
        return detail::readAttribute(in, sink.Object(), nullptr, 0, error);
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
    const bool typed = in.Format() >= kHeldValuesFormat; // the section is always there, its targets typed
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

// The whole state, of the running game's number model; it must end exactly where its last variable (or its attribute
// references section) ends.
inline bool parseState(const char *data, size_t size, ParsedState &state, std::string &error)
{
    StateReader in(data, size);
    state = {};
    StateReader head = in;
    uint32_t mark = 0;
    const bool marked = head.VDword(mark) && mark == kWideMark;
    if (script::Numbers::wide())
    {
        if (!marked)
        {
            error = "it has 32-bit numbers: written by an earlier test build, or under the narrow number model";
            return false;
        }
        in = head;
        uint32_t format;
        if (!in.Raw(format))
            return detail::fail(error, "truncated format word", in);
        // Format 1 (an earlier test build's) still loads: its attributes hold text only.
        if (format == 0 || format > kWideFormat)
            return detail::fail(error, "unknown format word " + std::to_string(format), in);
        in.SetFormat(format);
        state.format = format;
    }
    else if (marked)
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

// Puts the parsed variables into `table` (the program the state was saved from, just loaded).
// `data` is the buffer that parseVariables / parseState accepted. Reports every saved value that
// is left (see the top of this file); `report` receives one line each.
// `newArray` makes an empty value in the program's pool of `new` arrays, for each one the state saved; the loaded ones
// are returned in the order of their places.
inline std::vector<DATA *> applyVariables(const char *data, size_t size, const std::vector<SavedVariable> &saved,
                                          VarTable &table, VSTRING_CODEC *codec,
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
        VSTRING_CODEC *codec;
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
                target->AttributesClass = new ATTRIBUTES(codec);
            return target->AttributesClass;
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
                owner->AttributesClass = new ATTRIBUTES(codec);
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
                Sink sink{value->IsArray() ? value->GetArrayElement(element) : value, &variable->name, codec, &place};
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
                                     const std::vector<DATA *> &newArrays,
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
            continue; // saved empty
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
            return; // an object no global variable is (an element saved converted): nothing can name the attribute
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
            if (held.AReferenceDangling() || held.AttributesClass == nullptr)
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

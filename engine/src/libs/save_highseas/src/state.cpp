#include "internal.hpp"

#include "istring.hpp"

#include <charconv>
#include <cstring>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace storm::save_highseas
{
const char *typeName(Type type)
{
    switch (type)
    {
    case Type::Int:
        return "int";
    case Type::Float:
        return "float";
    case Type::String:
        return "string";
    case Type::Object:
        return "object";
    case Type::Ref:
        return "ref";
    case Type::ARef:
        return "aref";
    case Type::Uint:
        return "uint";
    case Type::Bool:
        return "bool";
    case Type::FRef:
        return "fref";
    }
    return "?";
}

namespace
{
constexpr uint32_t kEmpty = 0xffffffff;
constexpr uint32_t kByName = 0xffffffaa;
constexpr uint32_t kInline = 0xffffffbb;
constexpr uint32_t kEarlier = 0xffffffcc;
constexpr uint16_t kKString = 0xc4;
// Bounds the recursion on a damaged file: the game's saves nest 9 deep (two files). A level of nested references
// takes 480 bytes of stack on arm64 at -O2 (1.8 KB at -O0 on x86-64): 64 levels need 31 KB, on a game thread of 1 MB.
constexpr int kMaxDepth = 64;
// The memory the typed values of a state may take, per byte of the unpacked state. The game's two saves take 3.7 and
// 3.9 (25.8 MB for 7.1 MB, 26.2 MB for 6.8 MB): 5 keeps a quarter above them, and a state of the game's largest
// size (128 MiB) is held to 640 MiB. Shapes that cost more per byte (empty attributes, null strings, short names) are
// refused.
constexpr size_t kBudgetPerByte = 5;
constexpr size_t kBudgetFloor = 1 << 20;
// A node of the hash tables the reader keeps (libc++: two pointers and the value, with the allocation's header).
constexpr size_t kTableNodeBytes = 32;
// The smallest encodings, to refuse a count before anything is allocated for it.
constexpr size_t kMinAttributeBytes = 4; // children, name code, holds, null text
constexpr size_t kMinVariableBytes = 12; // a one-letter name, the header, a one-byte value

std::string hex(uint32_t value)
{
    char digits[8];
    const auto end = std::to_chars(digits, digits + sizeof(digits), value, 16).ptr;
    return "0x" + std::string(digits, end);
}

bool knownType(uint16_t code)
{
    switch (static_cast<Type>(code))
    {
    case Type::Int:
    case Type::Float:
    case Type::String:
    case Type::Object:
    case Type::Ref:
    case Type::ARef:
    case Type::Uint:
    case Type::Bool:
    case Type::FRef:
        return true;
    }
    return false;
}

size_t minElementBytes(Type type)
{
    switch (type)
    {
    case Type::Int:
    case Type::Float:
    case Type::Uint:
    case Type::Bool:
        return 8;
    case Type::String:
    case Type::FRef:
        return 1;
    case Type::Object:
        return 8 + kMinAttributeBytes;
    case Type::Ref:
    case Type::ARef:
        return 5; // every marker is a 0xff-prefixed vdword
    }
    return 1;
}

size_t valueBytes(Type type)
{
    switch (type)
    {
    case Type::Int:
        return sizeof(int64_t);
    case Type::Float:
        return sizeof(double);
    case Type::Uint:
        return sizeof(uint64_t);
    case Type::Bool:
        return 1;
    case Type::String:
    case Type::FRef:
        return sizeof(Text);
    case Type::Object:
        return sizeof(Object);
    case Type::Ref:
    case Type::ARef:
        return sizeof(Reference);
    }
    return 1;
}

// The name codes of the game's string table: (hash << 16) | position in the hash's chain, where the hash is the
// ELF hash of the ASCII-lowered name and a chain holds the names whose hashes share the low 16 bits, in table order.
uint32_t nameHash(std::string_view name)
{
    uint32_t hash = 0;
    for (const unsigned char c : AsciiLower(std::string(name)))
    {
        hash = (hash << 4) + c;
        const uint32_t high = hash & 0xf0000000;
        hash ^= high ^ (high >> 24);
    }
    return hash;
}

class Reader
{
  public:
    Reader(State &state, Error &error)
        : state_(state), error_(error), budget_(state.bytes.size() * kBudgetPerByte + kBudgetFloor)
    {
    }

    bool Run()
    {
        return Head() && Variables();
    }

  private:
    bool Fail(size_t at, Problem problem, std::string what)
    {
        if (!variable_.null())
            what += " (variable " + quote(variable_.view()) + ")";
        return refuse(error_, Section::State, problem, at, std::move(what));
    }

    size_t Remaining() const
    {
        return state_.bytes.size() - position_;
    }

    template <typename T> bool Raw(T &value, const char *what)
    {
        if (Remaining() < sizeof(T))
            return Fail(position_, Problem::Truncated, std::string("truncated ") + what);
        std::memcpy(&value, state_.bytes.data() + position_, sizeof(T));
        position_ += sizeof(T);
        return true;
    }

    bool VDword(uint32_t &value, const char *what)
    {
        const size_t at = position_;
        uint8_t first = 0;
        if (!Raw(first, what))
            return false;
        if (first < 0xfe)
        {
            value = first;
            return true;
        }
        if (first == 0xfe)
        {
            uint16_t word = 0;
            if (!Raw(word, what))
                return Fail(at, Problem::Truncated, std::string("truncated ") + what);
            value = word;
            return true;
        }
        return Raw(value, what) || Fail(at, Problem::Truncated, std::string("truncated ") + what);
    }

    bool String(Text &text, const char *what)
    {
        const size_t at = position_;
        uint32_t length = 0;
        if (!VDword(length, what))
            return false;
        if (length == 0)
        {
            text = Text();
            return true;
        }
        if (Remaining() < length)
            return Fail(at, Problem::StringTooLong,
                        std::string(what) + ": " + std::to_string(length) + " bytes do not fit in the " +
                            std::to_string(Remaining()) + " left");
        const char *data = state_.bytes.data() + position_;
        if (data[length - 1] != '\0')
            return Fail(at, Problem::StringWithoutZero, std::string(what) + " has no terminating zero");
        if (std::memchr(data, '\0', length - 1) != nullptr)
            return Fail(at, Problem::StringWithZero, std::string(what) + " has a zero byte inside");
        text = Text(std::string_view(data, length - 1));
        position_ += length;
        return true;
    }

    bool NamedString(Text &text, const char *what)
    {
        const size_t at = position_;
        if (!String(text, what))
            return false;
        if (text.null() || text.view().empty())
            return Fail(at, Problem::EmptyName, std::string(what) + " is empty");
        return true;
    }

    // A count read from the file: refused when its smallest encoding does not fit in the bytes left, then charged
    // with the memory its values take.
    bool Count(uint32_t count, size_t minBytes, size_t valueBytes, size_t at, const char *what)
    {
        if (count > Remaining() / minBytes)
            return Fail(at, Problem::CountTooLarge,
                        std::to_string(count) + " " + what + " do not fit in the " + std::to_string(Remaining()) +
                            " bytes left");
        return Charge(size_t{count} * valueBytes, at);
    }

    bool Charge(size_t bytes, size_t at)
    {
        charged_ += bytes;
        if (charged_ <= budget_)
            return true;
        return Fail(at, Problem::OverBudget,
                    "its values need more than " + std::to_string(budget_) + " bytes of memory (" +
                        std::to_string(kBudgetPerByte) + " per byte of the state)");
    }

    bool Head()
    {
        if (!NamedString(state_.programDirectory, "program directory"))
            return false;
        size_t at = position_;
        uint32_t count = 0;
        if (!VDword(count, "name count") || !Count(count, 2, sizeof(Text), at, "names"))
            return false;
        state_.names.reserve(count);
        std::unordered_set<std::string> lowered;
        std::vector<uint32_t> chains(0x10000, 0);
        for (uint32_t index = 0; index < count; ++index)
        {
            at = position_;
            Text name;
            if (!String(name, "name"))
                return false;
            if (name.null())
                return Fail(at, Problem::NullName, "a null name");
            // The lowered copy in the duplicate check and the code's entry.
            if (!Charge(sizeof(std::string) + name.view().size() + 2 * kTableNodeBytes, at))
                return false;
            if (!lowered.insert(AsciiLower(std::string(name.view()))).second)
                return Fail(at, Problem::DuplicateName, "the name table holds " + quote(name.view()) + " twice");
            const uint32_t hash = nameHash(name.view());
            auto &chain = chains[hash & 0xffff];
            if (chain > 0xffff)
                return Fail(at, Problem::ChainOverflow, "hash chain of " + quote(name.view()) + " overflows");
            codes_.emplace((hash << 16) | chain, index);
            ++chain;
            state_.names.push_back(name);
        }
        at = position_;
        if (!VDword(count, "segment count") || !Count(count, 2, sizeof(Text), at, "segments"))
            return false;
        state_.segments.resize(count);
        for (auto &segment : state_.segments)
            if (!NamedString(segment, "segment"))
                return false;
        return true;
    }

    bool Variables()
    {
        size_t at = position_;
        uint32_t count = 0;
        if (!VDword(count, "variable count") ||
            !Count(count, kMinVariableBytes, sizeof(Variable) + kTableNodeBytes, at, "variables"))
            return false;
        state_.variables.resize(count);
        std::unordered_set<std::string_view> seen;
        for (auto &variable : state_.variables)
        {
            at = position_;
            if (!NamedString(variable.name, "variable name"))
                return false;
            if (!seen.insert(variable.name.view()).second)
                return Fail(at, Problem::DuplicateVariable,
                            "variable " + quote(variable.name.view()) + " is saved twice");
            variable_ = variable.name;
            if (!ReadValue(variable.value, 0, std::nullopt))
                return false;
        }
        variable_ = Text();
        if (Remaining() != 0)
            return Fail(position_, Problem::BytesAfterVariables,
                        std::to_string(Remaining()) + " bytes after the last variable");
        return true;
    }

    // A value with its header. `inlineValue`: the index of this value in State::inlineValues when it is written
    // inside a reference or an attribute (it then takes wild ids).
    bool ReadValue(Value &value, int depth, std::optional<uint32_t> inlineValue)
    {
        const size_t at = position_;
        if (depth > kMaxDepth)
            return Fail(at, Problem::TooDeep, "values nested deeper than " + std::to_string(kMaxDepth));
        uint32_t word = 0;
        int32_t count = 0;
        if (!Raw(word, "value header") || !Raw(count, "element count"))
            return false;
        const uint16_t code = word & 0xffff;
        const uint16_t flags = word >> 16;
        if (flags & ~flag::Known)
            return Fail(at, Problem::UnknownFlags, "unknown header flags " + hex(flags));
        if (!(flags & flag::DirectCodes))
            return Fail(at, Problem::OldNameCodes,
                        "header flags " + hex(flags) + " without 0x8: names coded by the old table, not supported");
        if (flags & flag::RunTime)
            return Fail(at, Problem::RunTimeVariable, "a variable created at run time (flag 0x1): not supported");
        if (code == kKString)
            return Fail(at, Problem::KString, "kstring values: not supported");
        if (!knownType(code))
            return Fail(at, Problem::UnknownType, "unknown value type " + hex(code));
        const auto type = static_cast<Type>(code);
        const bool numbers = type == Type::Int || type == Type::Float || type == Type::Bool || type == Type::Object;
        if (numbers && !(flags & flag::Wide))
            return Fail(at, Problem::NarrowNumbers,
                        std::string(typeName(type)) + " without flag 0x2 (4-byte numbers): not supported");
        if (count > 0)
            return Fail(at, Problem::PositiveCount,
                        "element count " + std::to_string(count) + ": the old positive form, not supported");
        const bool wild = flags & flag::Wild;
        if (wild != inlineValue.has_value())
            return wild ? Fail(at, Problem::WildGlobal, "a global variable marked wild")
                        : Fail(at, Problem::InlineNotWild, "an inline value without the wild flag");
        const bool array = count < 0;
        const uint32_t elements = array ? static_cast<uint32_t>(-static_cast<int64_t>(count) - 1) : 1;
        if (!Count(elements, minElementBytes(type), valueBytes(type), at, "elements"))
            return false;
        value.type = type;
        value.flags = flags;
        value.array = array;
        if (wild && !Charge(sizeof(WildSlot), at))
            return false;
        if (wild)
            state_.wild.push_back({*inlineValue, kWholeVariable});
        switch (type)
        {
        case Type::Int:
            return Elements<int64_t>(value, elements, wild, inlineValue, [&](int64_t &v) { return Raw(v, "int"); });
        case Type::Float:
            return Elements<double>(value, elements, wild, inlineValue, [&](double &v) { return Raw(v, "float"); });
        case Type::Uint:
            return Elements<uint64_t>(value, elements, wild, inlineValue, [&](uint64_t &v) { return Raw(v, "uint"); });
        case Type::Bool: {
            auto &list = value.elements.emplace<std::vector<bool>>();
            list.reserve(elements);
            for (uint32_t index = 0; index < elements; ++index)
            {
                if (!Register(array && wild, inlineValue, index))
                    return false;
                const size_t valueAt = position_;
                int64_t v = 0;
                if (!Raw(v, "bool"))
                    return false;
                if (v != 0 && v != 1)
                    return Fail(valueAt, Problem::BoolValue, "bool value " + std::to_string(v));
                list.push_back(v == 1);
            }
            return true;
        }
        case Type::String:
        case Type::FRef:
            return Elements<Text>(value, elements, wild, inlineValue,
                                  [&](Text &v) { return String(v, type == Type::FRef ? "function name" : "string"); });
        case Type::Object:
            return Elements<Object>(value, elements, wild, inlineValue, [&](Object &v) {
                return Raw(v.entity, "entity id") && ReadAttribute(v.root, flags, depth + 1);
            });
        case Type::Ref:
        case Type::ARef:
            return Elements<Reference>(value, elements, wild, inlineValue,
                                       [&](Reference &v) { return ReadReference(v, type == Type::ARef, depth); });
        }
        return false;
    }

    // Every element of a wild array takes a wild id before it is read.
    bool Register(bool registers, std::optional<uint32_t> inlineValue, uint32_t element)
    {
        if (!registers)
            return true;
        state_.wild.push_back({*inlineValue, element});
        return Charge(sizeof(WildSlot), position_);
    }

    template <typename T, typename Read>
    bool Elements(Value &value, uint32_t count, bool wild, std::optional<uint32_t> inlineValue, Read read)
    {
        auto &list = value.elements.emplace<std::vector<T>>();
        list.reserve(count);
        for (uint32_t index = 0; index < count; ++index)
        {
            if (!Register(value.array && wild, inlineValue, index) || !read(list.emplace_back()))
                return false;
        }
        return true;
    }

    // A value written inside a reference or an attribute (marker 0xbb): appended to State::inlineValues.
    bool InlineValue(Reference &reference, int depth)
    {
        reference.kind = Reference::Kind::Inline;
        reference.inlineValue = static_cast<uint32_t>(state_.inlineValues.size());
        reference.wild = static_cast<uint32_t>(state_.wild.size());
        return Charge(sizeof(Value), position_) &&
               ReadValue(state_.inlineValues.emplace_back(), depth + 1, reference.inlineValue);
    }

    bool EarlierValue(Reference &reference, size_t at)
    {
        reference.kind = Reference::Kind::Earlier;
        if (!VDword(reference.wild, "wild id"))
            return false;
        if (reference.wild >= state_.wild.size())
            return Fail(at, Problem::UnwrittenWildId,
                        "wild id " + std::to_string(reference.wild) + " is not written yet (" +
                            std::to_string(state_.wild.size()) + " so far)");
        return true;
    }

    bool ReadReference(Reference &reference, bool aref, int depth)
    {
        const size_t at = position_;
        uint32_t marker = 0;
        if (!VDword(marker, "reference marker"))
            return false;
        bool read = false;
        switch (marker)
        {
        case kEmpty:
            return true;
        case kByName:
            reference.kind = Reference::Kind::Variable;
            read = VDword(reference.element, "reference element") && NamedString(reference.variable, "reference name");
            break;
        case kInline:
            read = InlineValue(reference, depth);
            break;
        case kEarlier:
            read = EarlierValue(reference, at);
            break;
        default:
            return Fail(at, Problem::ReferenceByIndex,
                        "reference marker " + hex(marker) + " (a variable by index): not supported");
        }
        return read && (!aref || String(reference.path, "reference path"));
    }

    bool ReadAttribute(Attribute &attribute, uint16_t flags, int depth)
    {
        const size_t at = position_;
        if (depth > kMaxDepth)
            return Fail(at, Problem::TooDeep, "attributes nested deeper than " + std::to_string(kMaxDepth));
        uint32_t children = 0, code = 0, holds = 0;
        if (!VDword(children, "attribute children") || !VDword(code, "attribute name"))
            return false;
        const auto name = codes_.find(code);
        if (name == codes_.end())
            return Fail(at, Problem::UnknownNameCode, "attribute name code " + hex(code) + " is not in the name table");
        attribute.name = name->second;
        const size_t holdsAt = position_;
        if (!VDword(holds, "attribute holds"))
            return false;
        if (holds == 0)
        {
            if (!String(attribute.text, "attribute text"))
                return false;
        }
        else if (holds == 1)
        {
            if (!Charge(sizeof(Reference), holdsAt))
                return false;
            attribute.held = std::make_unique<Reference>();
            const size_t markerAt = position_;
            uint32_t marker = 0;
            if (!VDword(marker, "held value marker"))
                return false;
            if (marker == kInline)
            {
                if (!InlineValue(*attribute.held, depth))
                    return false;
            }
            else if (marker == kEarlier)
            {
                if (!EarlierValue(*attribute.held, markerAt))
                    return false;
            }
            else
                return Fail(markerAt, Problem::HeldMarker, "held value marker " + hex(marker));
        }
        else
            return Fail(holdsAt, Problem::HoldsValue, "attribute holds " + std::to_string(holds));
        if (flags & flag::Observers)
        {
            const size_t observersAt = position_;
            uint32_t observers = 0;
            if (!VDword(observers, "observer count"))
                return false;
            if (observers != 0)
                return Fail(observersAt, Problem::Observers,
                            std::to_string(observers) + " attribute observers: not supported");
        }
        if (!Count(children, kMinAttributeBytes, sizeof(Attribute), at, "child attributes"))
            return false;
        attribute.children.resize(children);
        // An attribute's children are found by their names: no node of the game's own engine has two of one name,
        // and the load would put both into one attribute.
        std::unordered_set<uint32_t> names;
        for (auto &child : attribute.children)
        {
            const size_t childAt = position_;
            if (!ReadAttribute(child, flags, depth + 1))
                return false;
            if (!names.insert(child.name).second)
                return Fail(childAt, Problem::RepeatedName,
                            "two children of one attribute are named " + quote(state_.names[child.name].view()));
        }
        return true;
    }

    State &state_;
    Error &error_;
    size_t position_ = 0;
    Text variable_;
    const size_t budget_;
    size_t charged_ = 0;
    std::unordered_map<uint32_t, uint32_t> codes_;
};
} // namespace

bool readState(std::vector<char> bytes, State &state, Error &error)
{
    state = State();
    state.bytes = std::move(bytes);
    return Reader(state, error).Run();
}
} // namespace storm::save_highseas

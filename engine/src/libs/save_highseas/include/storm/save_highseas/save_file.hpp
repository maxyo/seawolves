// The save files of Caribbean Legend's own engine, read into typed values (README.md beside this library).
#pragma once

#include "storm/save_highseas/picture.hpp"

#include <array>
#include <cstdint>
#include <deque>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace storm::save_highseas
{
enum class Compression : uint8_t
{
    Zlib,
    Zstd,
};

// A value's type by its code in the file.
enum class Type : uint16_t
{
    Int = 6,
    Float = 7,
    String = 8,
    Object = 9,
    Ref = 10,
    ARef = 11,
    Uint = 12,
    Bool = 0xa9,
    FRef = 0xd1,
};
const char *typeName(Type type);

// The flags of a value header (the high half of its first word); a header's flags hold the ones it inherits.
namespace flag
{
inline constexpr uint16_t RunTime = 0x1;     // a variable the game created at run time
inline constexpr uint16_t Wide = 0x2;        // numbers take 8 bytes, attribute nodes say whether they hold a value
inline constexpr uint16_t Wild = 0x4;        // a value outside the globals: it and each of its elements take a wild id
inline constexpr uint16_t DirectCodes = 0x8; // attribute name codes are codes of the saved name table
inline constexpr uint16_t Observers = 0x10;  // attribute nodes carry a list of observer functions
inline constexpr uint16_t Known = 0x1f;
} // namespace flag

// A string of the state, viewing State::bytes. A null string (stored length 0) differs from an empty one.
class Text
{
  public:
    Text() = default;
    explicit Text(std::string_view text) : data_(text.data()), size_(text.size())
    {
    }
    bool null() const
    {
        return data_ == nullptr;
    }
    std::string_view view() const
    {
        return data_ ? std::string_view(data_, size_) : std::string_view();
    }

  private:
    const char *data_ = nullptr;
    size_t size_ = 0;
};

inline constexpr uint32_t kWholeVariable = 0xffffffff;

// A ref or aref value, or the value an attribute holds.
struct Reference
{
    enum class Kind : uint8_t
    {
        Empty,
        Variable, // a global by its name (and an element of it)
        Inline,   // a value written here (marker 0xbb): State::inlineValues[inlineValue], wild id `wild`
        Earlier,  // a wild value written before in this state (marker 0xcc): id `wild`
    };
    Kind kind = Kind::Empty;
    Text variable;
    uint32_t element = kWholeVariable;
    uint32_t inlineValue = 0;
    uint32_t wild = 0;
    Text path; // aref only: the attribute path below the target (may be null)
};

struct Attribute
{
    uint32_t name = 0;               // index in State::names
    Text text;                       // the attribute's text when it holds no script value
    std::unique_ptr<Reference> held; // Inline or Earlier
    std::vector<Attribute> children;
};

struct Object
{
    uint64_t entity = 0; // the entity id of the process that saved
    Attribute root;
};

// One variable's value or one inline value: a single value is an element list of one.
struct Value
{
    Type type = Type::Int;
    uint16_t flags = 0;
    bool array = false;
    std::variant<std::vector<int64_t>,   // Int
                 std::vector<double>,    // Float
                 std::vector<uint64_t>,  // Uint
                 std::vector<bool>,      // Bool
                 std::vector<Text>,      // String, FRef (a function's name)
                 std::vector<Object>,    // Object
                 std::vector<Reference>> // Ref, ARef
        elements;
};

struct Variable
{
    Text name;
    Value value;
};

// What a wild id stands for: an inline value, or one element of it.
struct WildSlot
{
    uint32_t inlineValue = 0;
    uint32_t element = kWholeVariable;
};

// The unpacked script state. It owns the bytes every Text points into: move it, never copy it.
struct State
{
    std::vector<char> bytes;
    Text programDirectory;
    std::vector<Text> names; // the attribute name table, in saved order
    std::vector<Text> segments;
    std::vector<Variable> variables;
    std::deque<Value> inlineValues; // in the order they were written
    std::vector<WildSlot> wild;     // by wild id
    std::vector<char> seaState;     // the sea's text converted (sea_state.hpp), which its attribute then views
};

// The event handlers and posted events the state keeps in the global `__eventsData`, by their attributes.
struct EventHandler
{
    Text function;
    Text flags;
};

struct Event
{
    Text name;
    std::vector<EventHandler> handlers;
};

// One argument of a posted event, in the shape its format letter has:
// b w l f p s: `value` (the value as text); c: `vector` (x, y, z); a, i: the attribute (i: the entity's root
// attribute) named from the global object it belongs to (`variable`, `indexes` when that global is an array element,
// `attributes` when below the root) or, when no global owns it, `tree`: a copy of it (its text or held value and its
// children); e: `objectId` and the object's attribute as for a.
struct PostEventParameter
{
    Text value;
    const Attribute *tree = nullptr; // into SaveFile::state, which owns it
    Text variable;
    std::vector<Text> indexes;    // decimal texts
    std::vector<Text> attributes; // the names of the steps below the global's root
    Text objectId;
    std::array<Text, 3> vector;
};

struct PostEvent
{
    Text period;
    Text name;
    Text noTimeScale; // null in files that predate it
    bool hasMessage = false;
    Text format;
    Text isThisObject;
    std::vector<PostEventParameter> parameters;
};

struct Events
{
    std::vector<Event> handlers;
    std::vector<PostEvent> posted;
};

struct Description
{
    std::vector<std::pair<std::string, std::string>> entries; // the key=value lines, in file order
    PictureFormat pictureFormat = PictureFormat::None;
    std::vector<char> picture;
};

struct SaveFile
{
    std::array<char, 32> info{}; // the info string, zero padded; the bytes after its zero are not read by the game
    Compression stateCompression = Compression::Zlib;
    Compression descriptionCompression = Compression::Zlib;
    Description description;
    State state;
    Events events;
};

// Why a file is refused: the part of the file, what is wrong there, the byte offset in that part (in the unpacked
// state for State; 0 for Events, whose `text` names the attribute path) and a text for the log and the player.
enum class Section : uint8_t
{
    File,
    Description,
    State,
    Events,
    SeaState, // sea_state.hpp
};

enum class Problem : uint8_t
{
    // the file and its packed parts, as core's save container (save_file.hpp) refuses them
    Container,
    // the description
    DescriptionSizes,
    DescriptionText,
    NotKeyValue,
    DuplicateKey,
    OldestPicture,
    UnknownPicture,
    // the state
    Truncated,
    StringTooLong,
    StringWithoutZero,
    StringWithZero,
    EmptyName,
    NullName,
    CountTooLarge,
    OverBudget,
    DuplicateName,
    ChainOverflow,
    DuplicateVariable,
    BytesAfterVariables,
    UnknownFlags,
    OldNameCodes,
    RunTimeVariable,
    KString,
    UnknownType,
    NarrowNumbers,
    PositiveCount,
    WildGlobal,
    InlineNotWild,
    BoolValue,
    TooDeep,
    UnwrittenWildId,
    ReferenceByIndex,
    UnknownNameCode,
    HoldsValue,
    HeldMarker,
    Observers,
    RepeatedName,
    // the event table
    NoEvents,
    EventsNotObject,
    GroupHoldsValue,
    NotText,
    MissingChild,
    UnknownChild,
    ListEntryName,
    ObjectHandlers,
    ParameterCount,
    ParameterShape,
    FormatLetter,
    IndexNotNumber,
    // the sea's text
    SeaState,
};

struct Error
{
    Section section = Section::File;
    Problem problem = Problem::Container;
    size_t offset = 0;
    std::string text;
};

// The memory the typed values of a state may take, by the bytes of the unpacked state: 5 per byte and 1 MiB. The game's
// saves take 3.7 and 3.9 per byte (25.8 MB for 7.1 MB, 26.2 MB for 6.8 MB), and a state of the game's largest size
// (128 MiB) is held to 640 MiB. Shapes that cost more (empty attributes, null strings, short names) are refused.
inline constexpr size_t kBudgetPerByte = 5;
inline constexpr size_t valueBudget(size_t stateBytes)
{
    return stateBytes * kBudgetPerByte + (1 << 20);
}

// Reads a whole file image. False with `error` set for anything that is not such a save of a version this reader
// knows; `save` is then unspecified.
bool parse(std::span<const char> image, SaveFile &save, Error &error);

// The state alone, already unpacked from its file (the engine's own save container unpacks it): `state` takes the
// bytes. False with `error` set as parse.
bool parseState(std::vector<char> bytes, State &state, Events &events, Error &error);

// The description and picture only (the state is not unpacked).
bool parseDescription(std::span<const char> image, Description &description, Error &error);
} // namespace storm::save_highseas

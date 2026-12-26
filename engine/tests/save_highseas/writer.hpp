// A test-only writer of the newer game's save format: fixtures from invented values, so no byte of a real save is in
// the tree. It writes what it is told, also what the reader must refuse.
#pragma once

#include <zlib.h>

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <limits>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace fixture
{
using Bytes = std::vector<char>;

enum Type : uint16_t
{
    Int = 6,
    Float = 7,
    String = 8,
    Object = 9,
    Ref = 10,
    ARef = 11,
    Uint = 12,
    Bool = 0xa9,
    KString = 0xc4,
    FRef = 0xd1,
};

// The flags the game's newest writer puts on every header, and the one it adds for numbers and objects.
inline constexpr uint16_t kHeader = 0x18;
inline constexpr uint16_t kObservers = 0x10;
inline constexpr uint16_t kWide = 0x2;
inline constexpr uint16_t kWild = 0x4;

inline constexpr uint32_t kEmpty = 0xffffffff;
inline constexpr uint32_t kByName = 0xffffffaa;
inline constexpr uint32_t kInline = 0xffffffbb;
inline constexpr uint32_t kEarlier = 0xffffffcc;
inline constexpr uint32_t kWhole = 0xffffffff; // a reference's element: the whole variable

class Writer
{
  public:
    template <typename T> Writer &Raw(T value)
    {
        const auto at = bytes.size();
        bytes.resize(at + sizeof(T));
        std::memcpy(bytes.data() + at, &value, sizeof(T));
        return *this;
    }

    Writer &VDword(uint32_t value)
    {
        if (value < 0xfe)
            return Raw(static_cast<uint8_t>(value));
        if (value <= 0xffff)
            return Raw(uint8_t{0xfe}).Raw(static_cast<uint16_t>(value));
        return Raw(uint8_t{0xff}).Raw(value);
    }

    // Length with the terminating zero, then the bytes; nullopt is the null string.
    Writer &String(std::optional<std::string_view> text)
    {
        if (!text)
            return VDword(0);
        VDword(static_cast<uint32_t>(text->size() + 1));
        bytes.insert(bytes.end(), text->begin(), text->end());
        return Raw('\0');
    }

    Writer &Header(uint16_t type, uint16_t flags, int32_t count)
    {
        return Raw(static_cast<uint32_t>(type) | static_cast<uint32_t>(flags) << 16).Raw(count);
    }

    // A single value's header with the flags the game writes for its type.
    Writer &Single(uint16_t type, uint16_t extra = 0)
    {
        return Header(type, Flags(type) | extra, 0);
    }

    Writer &Array(uint16_t type, uint32_t elements, uint16_t extra = 0)
    {
        return Header(type, Flags(type) | extra, -static_cast<int32_t>(elements) - 1);
    }

    uint16_t Flags(uint16_t type) const
    {
        const bool wide = type == Int || type == Float || type == Bool || type == Object;
        return (observers ? kHeader : kHeader & ~kObservers) | (wide ? kWide : 0);
    }

    // An attribute node of an object: children follow with Attribute calls.
    Writer &Attribute(uint32_t children, uint32_t code, std::optional<std::string_view> text)
    {
        return VDword(children).VDword(code).VDword(0).String(text).Observers();
    }

    // The node's `holds` is 1: the value follows (Inline...) and then Observers().
    Writer &HoldingAttribute(uint32_t children, uint32_t code)
    {
        return VDword(children).VDword(code).VDword(1);
    }

    Writer &Observers()
    {
        return observers ? VDword(0) : *this;
    }

    Bytes bytes;
    bool observers = true; // false: the older layout, without flag 0x10 and the attributes' observer lists
};

// The fixtures' name table and the codes Caribbean Legend gives its names, worked out apart from the reader: the
// ASCII-lowered ELF hash << 16 | the position among the names whose hashes share the low 16 bits ("ppq" and
// "aaaa" share them; "aaab" and "hppr" share only the low 15). The game's own table starts with the empty name, as this
// one.
struct Name
{
    const char *name;
    uint32_t code;
};
inline constexpr Name kNames[] = {
    {"", 0x00000000},
    {"__eventsData", 0x64610000},
    {"eventTable", 0xb5e50000},
    {"postEventTable", 0xb4f50000},
    {"Tick", 0xaf9b0000},
    {"common", 0x445e0000},
    {"object", 0x0ba40000},
    {"nPeriod", 0x90240000},
    {"pEventName", 0x2cf50000},
    {"bNoTimeScale", 0xfd250000},
    {"pEventMsg", 0xe2570000},
    {"format", 0x93840000},
    {"isThisObject", 0xa4a40000},
    {"params", 0x88430000},
    {"0", 0x00300000},
    {"1", 0x00310000},
    {"2", 0x00320000},
    {"value", 0x83b50000},
    {"varName", 0x48450000},
    {"indexes", 0xceb30000},
    {"fn", 0x06ce0000},
    {"flag", 0xd2770000},
    {"hero", 0xec8f0000},
    {"money", 0x64c90000},
    {"Ship", 0x9f000000},
    {"name", 0x48350000},
    {"held", 0xec240000},
    {"list", 0x30a40000},
    {"ppq", 0x77710000},
    {"aaaa", 0x77710001},
    {"aaab", 0x77720000},
    {"hppr", 0xf7720000},
    {"attributes", 0x41730000},
    {"objectId", 0xada40000},
    {"x", 0x00780000},
    {"y", 0x00790000},
    {"z", 0x007a0000},
    {"3", 0x00330000},
    {"4", 0x00340000},
    {"5", 0x00350000},
    {"6", 0x00360000},
    {"7", 0x00370000},
    {"8", 0x00380000},
};

inline uint32_t Code(std::string_view name)
{
    for (const auto &entry : kNames)
        if (entry.name == name)
            return entry.code;
    throw std::invalid_argument("no name " + std::string(name));
}

// The head of a state: program directory, name table (`more` after the fixtures' own), one segment, then the variable
// count.
inline void Head(Writer &w, uint32_t variables, std::string_view segment = "main.c",
                 const std::vector<std::string> &more = {})
{
    w.String("Program\\").VDword(static_cast<uint32_t>(std::size(kNames) + more.size()));
    for (const auto &entry : kNames)
        w.String(entry.name);
    for (const auto &name : more)
        w.String(name);
    w.VDword(1).String(segment).VDword(variables);
}

inline Bytes Zlib(const Bytes &raw)
{
    uLongf size = compressBound(static_cast<uLong>(raw.size()));
    Bytes packed(size);
    if (compress2(reinterpret_cast<Bytef *>(packed.data()), &size, reinterpret_cast<const Bytef *>(raw.data()),
                  static_cast<uLong>(raw.size()), 6) != Z_OK)
        throw std::runtime_error("zlib compress failed");
    packed.resize(size);
    return packed;
}

// One zstd frame of raw (stored) blocks with the content size: no compressor needed.
inline Bytes Zstd(const Bytes &raw)
{
    Writer w;
    w.Raw(uint32_t{0xfd2fb528})
        .Raw(uint8_t{0xa0})
        .Raw(static_cast<uint32_t>(raw.size())); // single segment, 4-byte size
    size_t at = 0;
    do
    {
        const size_t size = std::min<size_t>(raw.size() - at, 128 * 1024);
        const bool last = at + size == raw.size();
        const uint32_t block = static_cast<uint32_t>(size) << 3 | (last ? 1 : 0);
        w.Raw(static_cast<uint8_t>(block)).Raw(static_cast<uint16_t>(block >> 8));
        w.bytes.insert(w.bytes.end(), raw.begin() + at, raw.begin() + at + size);
        at += size;
    } while (at < raw.size());
    return w.bytes;
}

enum class Pack
{
    Zlib,
    Zstd,
};

inline Bytes Packed(const Bytes &raw, Pack pack)
{
    return pack == Pack::Zlib ? Zlib(raw) : Zstd(raw);
}

// The description: text and picture sizes, the text (lines ending in '\r', then a zero), the picture.
inline Bytes Description(std::string_view lines, const Bytes &picture)
{
    Writer w;
    w.Raw(static_cast<uint32_t>(lines.size() + 1)).Raw(static_cast<uint32_t>(picture.size()));
    w.bytes.insert(w.bytes.end(), lines.begin(), lines.end());
    w.Raw('\0');
    w.bytes.insert(w.bytes.end(), picture.begin(), picture.end());
    return w.bytes;
}

inline Bytes JpegPicture()
{
    return {'\xff', '\xd8', '\xff', '\xe0', 'J', 'F', 'I', 'F', '\0', '\xff', '\xd9'};
}

// The file: info string, extOffset, extSize, rawSize, packedSize, packed state, packed description size and bytes.
inline Bytes File(const Bytes &state, const Bytes &description, Pack statePack = Pack::Zstd,
                  Pack descriptionPack = Pack::Zstd)
{
    const Bytes packedState = Packed(state, statePack), packedDescription = Packed(description, descriptionPack);
    Writer w;
    char info[32] = "ver 1.5.0";
    for (char c : info)
        w.Raw(c);
    w.Raw(static_cast<uint32_t>(48 + packedState.size())).Raw(static_cast<uint32_t>(description.size()));
    w.Raw(static_cast<uint32_t>(state.size())).Raw(static_cast<uint32_t>(packedState.size()));
    w.bytes.insert(w.bytes.end(), packedState.begin(), packedState.end());
    w.Raw(static_cast<uint32_t>(packedDescription.size()));
    w.bytes.insert(w.bytes.end(), packedDescription.begin(), packedDescription.end());
    return w.bytes;
}

inline Bytes File(const Bytes &state)
{
    return File(state, Description("savever=150\rlocname=Port\r", JpegPicture()));
}

// The smallest event table the reader accepts: one event without handlers, no posted events.
inline void EmptyEvents(Writer &w)
{
    w.String("__eventsData").Single(Object).Raw(uint64_t{0});
    w.Attribute(2, Code("__eventsData"), std::nullopt);
    w.Attribute(1, Code("eventTable"), std::nullopt);
    w.Attribute(2, Code("Tick"), std::nullopt);
    w.Attribute(0, Code("common"), std::nullopt).Attribute(0, Code("object"), std::nullopt);
    w.Attribute(0, Code("postEventTable"), std::nullopt);
}

// One variable of every kind, the references between them, and events with a handler and a posted message.
inline Bytes EveryKind(bool observers = true)
{
    Writer w;
    w.observers = observers;
    Head(w, 18);
    w.String("i").Array(Int, 5);
    for (int64_t v : {std::numeric_limits<int64_t>::min(), int64_t{-1}, int64_t{0}, int64_t{4294967295},
                      std::numeric_limits<int64_t>::max()})
        w.Raw(v);
    w.String("f").Single(Float).Raw(0.1);
    w.String("fa").Array(Float, 3).Raw(-0.0).Raw(std::numeric_limits<double>::infinity()).Raw(1e300);
    w.String("u").Single(Uint).Raw(std::numeric_limits<uint64_t>::max());
    w.String("b").Array(Bool, 2).Raw(int64_t{1}).Raw(int64_t{0});
    w.String("s").Array(String, 3).String(std::nullopt).String("").String("Привет");
    w.String("fn").Single(FRef).String("OnTick");
    w.String("empty").Array(Int, 0);
    // An object: texts, a null text, a nested child, a held int (wild id 0), the second name of a hash chain, and
    // a node holding the value of wild id 0 again.
    w.String("o").Single(Object).Raw(uint64_t{0x1122334455667788});
    w.Attribute(6, Code("hero"), std::nullopt);
    w.Attribute(0, Code("name"), "Charles");
    w.Attribute(0, Code("money"), "2500");
    w.Attribute(1, Code("Ship"), std::nullopt).Attribute(0, Code("list"), "");
    w.HoldingAttribute(0, Code("held")).VDword(kInline).Single(Int, kWild).Raw(int64_t{42}).Observers();
    w.Attribute(0, Code("aaaa"), "chain");
    w.HoldingAttribute(0, Code("ppq")).VDword(kEarlier).VDword(0).Observers();
    // A wild array (ids 1, then 2..4 for its elements) and a reference to its second element by id.
    w.String("w").Single(Ref).VDword(kInline).Array(Int, 3, kWild).Raw(int64_t{7}).Raw(int64_t{8}).Raw(int64_t{9});
    w.String("r1").Single(Ref).VDword(kEarlier).VDword(3);
    w.String("r2").Single(Ref).VDword(kByName).VDword(2).String("i");
    w.String("r3").Single(Ref).VDword(kEmpty);
    w.String("r4").Single(Ref).VDword(kByName).VDword(kWhole).String("o");
    w.String("a").Single(ARef).VDword(kByName).VDword(kWhole).String("o").String("hero.Ship");
    w.String("a2").Single(ARef).VDword(kInline).Single(String, kWild).String("inline").String(std::nullopt);
    w.String("a3").Single(ARef).VDword(kEmpty);
    w.String("__eventsData").Single(Object).Raw(uint64_t{0});
    w.Attribute(2, Code("__eventsData"), std::nullopt);
    w.Attribute(1, Code("eventTable"), std::nullopt);
    w.Attribute(2, Code("Tick"), std::nullopt);
    w.Attribute(1, Code("common"), std::nullopt).Attribute(0, Code("fn"), "0");
    w.Attribute(0, Code("object"), std::nullopt);
    w.Attribute(1, Code("postEventTable"), std::nullopt);
    w.Attribute(4, Code("0"), std::nullopt);
    w.Attribute(0, Code("nPeriod"), "1.5").Attribute(0, Code("pEventName"), "Tick");
    w.Attribute(0, Code("bNoTimeScale"), "0");
    w.Attribute(3, Code("pEventMsg"), std::nullopt);
    w.Attribute(0, Code("format"), "la").Attribute(0, Code("isThisObject"), "0");
    w.Attribute(2, Code("params"), std::nullopt);
    w.Attribute(1, Code("0"), std::nullopt).Attribute(0, Code("value"), "7");
    w.Attribute(2, Code("1"), std::nullopt).Attribute(0, Code("varName"), "money");
    w.Attribute(1, Code("indexes"), std::nullopt).Attribute(0, Code("0"), "2");
    return w.bytes;
}
} // namespace fixture

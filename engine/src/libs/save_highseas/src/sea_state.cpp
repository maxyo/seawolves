#include "storm/save_highseas/sea_state.hpp"

#include "hex.hpp"
#include "internal.hpp"

#include <charconv>
#include <cmath>
#include <cstring>

namespace storm::save_highseas
{
namespace
{
// What the game's scripts add to the sea before it is read: the kinds of balls (AIBalls.Balls).
constexpr int kBallKinds = 4;

// Sizes of the plain structures written as they lie in memory, the same in both engines.
constexpr uint32_t kShipPoints = 256 * 28, kShipType = 156, kKeelContour = 5 * 12, kStrengths = 16 * 32, kLight = 104,
                   kShipMotion = 152, kTriangle = 96, kScreen = 16, kPoint = 12;

constexpr uint32_t kWord = 4, kVector = 12;

struct Refused
{
    size_t offset;
    std::string text;
};

// Copies the state from one layout to the other; throws Refused.
class Converter
{
  public:
    Converter(std::string theirs, uint32_t version) : in_(std::move(theirs)), version_(version)
    {
        out_.reserve(in_.size());
    }

    std::string Run()
    {
        Helper();
        Cameras();
        for (int kind = 0; kind < kBallKinds; ++kind)
            Repeat([&] { Ball(); });
        Repeat([&] { Group(); });
        // The forts, then (from version 1) the goods afloat, which this engine's sea does not save.
        Copy(in_.size() - at_);
        return std::move(out_);
    }

  private:
    [[noreturn]] void Fail(std::string text) const
    {
        throw Refused{at_, std::move(text)};
    }

    const char *Take(size_t bytes)
    {
        if (bytes > in_.size() - at_)
            Fail("it ends " + std::to_string(bytes - (in_.size() - at_)) + " bytes early");
        const char *taken = in_.data() + at_;
        at_ += bytes;
        return taken;
    }

    void Skip(size_t bytes)
    {
        Take(bytes);
    }

    void Copy(size_t bytes)
    {
        const char *from = Take(bytes);
        out_.append(from, bytes);
    }

    template <typename T> T Read()
    {
        T value;
        std::memcpy(&value, Take(sizeof(T)), sizeof(T));
        return value;
    }

    template <typename T> void Put(T value)
    {
        const size_t end = out_.size();
        out_.resize(end + sizeof(T));
        std::memcpy(out_.data() + end, &value, sizeof(T));
    }

    uint32_t CopyWord()
    {
        const auto value = Read<uint32_t>();
        Put(value);
        return value;
    }

    // A count and as many items; an endless count runs into the end of the state.
    template <typename Item> void Repeat(Item item)
    {
        for (uint32_t left = CopyWord(); left > 0; --left)
            item();
    }

    // Length with the terminating zero (0: empty), the bytes.
    std::string_view Text()
    {
        const auto length = Read<uint32_t>();
        const std::string_view text(Take(length), length);
        if (text.find('\0') != (length == 0 ? std::string_view::npos : length - 1))
            Fail("a text of " + std::to_string(length) + " bytes does not end with its only zero");
        return text;
    }

    void CopyText()
    {
        const auto text = Text();
        Put(static_cast<uint32_t>(text.size()));
        out_ += text;
    }

    // An attribute the scripts give back by what it is and its index.
    void CopyPointer(std::string_view kind)
    {
        Copy(kWord);
        const size_t from = at_;
        const auto text = Text();
        if (text.substr(0, text.size() - (text.empty() ? 0 : 1)) != kind)
        {
            at_ = from;
            Fail("a pointer to " + quote(text) + " where " + quote(kind) + " belongs");
        }
        at_ = from;
        CopyText();
    }

    void Buffer(uint32_t size, bool copy = true)
    {
        const auto stored = Read<uint32_t>();
        if (stored != size)
            Fail("a structure of " + std::to_string(stored) + " bytes where " + std::to_string(size) + " belong");
        if (copy)
        {
            Put(stored);
            Copy(size);
        }
        else
            Skip(size);
    }

    void Helper()
    {
        Copy(kWord); // gravity
        const uint64_t characters = CopyWord();
        const auto stored = CopyWord();
        if (characters > in_.size() || characters * characters * kWord != stored)
            Fail(std::to_string(stored) + " bytes of relations between " + std::to_string(characters) + " captains");
        Copy(stored);
        CopyPointer("seacameras");
        Repeat([&] { CopyPointer("character"); });
        Repeat([&] { CopyPointer("character"); });
    }

    // The ship, free, deck and fire cameras, in the order the game's scripts add them.
    void Cameras()
    {
        Copy(32 * kWord);
        CopyPointer("character");
        Copy(2 * kVector + 5 * kWord);
        Buffer(kTriangle);
        Copy(13 * kWord + 5 * kVector + kWord);
        Buffer(kScreen);
        Copy(5 * kWord);
        CopyPointer("character");
        // This engine's fire camera keeps nothing: the player's aim, saved with his ship, puts it on its board again.
        Buffer(kTriangle, false);
        Skip(9 * kWord + 2 * kVector);
        Buffer(kScreen, false);
        Skip(3 * kWord);
        Skip(kWord);
        Text();
    }

    void Ball()
    {
        Copy(2 * kVector + 8);
        CopyText();
        Copy(13 * kWord);
        Text(); // the board it was fired from
    }

    void Group()
    {
        CopyPointer("character");
        for (int text = 0; text < 5; ++text)
            CopyText();
        Copy(2 * kVector + kWord);
        Repeat([&] { Ship(); });
    }

    void Ship()
    {
        Hull();
        CopyPointer("character");
        Copy(2 * kWord);
        Cannons();
        if (CopyWord() != 0)
            AimCamera();
        // moving: the game's engine keeps more flags beside "stopped"
        Put(Read<uint32_t>() & 1u);
        Copy(3 * kVector + 2 * kWord);
        Copy(2 * 6 * kWord); // turning, speed
        Copy(kWord);
        for (int task = 0; task < 2; ++task)
        {
            Copy(2 * kWord);
            CopyPointer("character");
            Copy(kVector);
        }
        Repeat([&] { Copy(3 * kWord); }); // the rays that feel obstacles
        Copy(5 * kWord + 5 * kVector);
    }

    void Hull()
    {
        CopyPointer("character");
        CopyPointer("ship");
        Copy(2 * kWord);
        CopyText();
        Copy(5 * kWord);
        Buffer(kShipPoints);
        Copy(kVector);
        Buffer(kShipType);
        Copy(2 * kVector + 3 * kWord + 2 * kVector);
        Buffer(kKeelContour);
        Copy(6 * kWord);
        Buffer(kStrengths);
        Copy(3 * kWord);
        Buffer(kLight);
        Buffer(kShipMotion);
        Repeat([&] { Copy(2 * kVector + 3 * kWord); }); // masts
        Repeat([&] { Copy(2 * kVector + 3 * kWord); }); // hull parts
        Repeat([&] {                                    // fires
            Copy(kVector + 3 * kWord);
            for (int text = 0; text < 3; ++text)
                CopyText();
        });
    }

    void Cannons()
    {
        // A first word of -1 announces the newer layout: a word that says what each board has more.
        bool locked = false;
        auto reload = Read<uint32_t>();
        if (reload == 0xffffffff)
        {
            locked = Read<uint32_t>() != 0;
            reload = Read<uint32_t>();
        }
        Put(reload);
        Copy(2 * kWord);
        Repeat([&] {
            CopyText();
            const float zone = Read<float>() * kSavedFireZoneScale;
            Put(zone);
            Copy(5 * kWord);
            Skip(kWord); // the cosine of the wide zone
            Put(std::cos(zone / 2.0f));
            if (locked)
            {
                if (Read<uint32_t>() != 0)
                    Text();
                Skip(kWord);
            }
            Copy(3 * kWord);
            if (version_ > 1)
                Skip(kWord);
            Copy(kVector);
            if (version_ > 4)
                Skip(4 * kWord);
            Repeat([&] { Copy(3 * kVector + 10 * kWord); });
        });
    }

    // The player's aim. This engine keeps the target, the turn towards it and whether the view is outside the ship;
    // the game's keeps the last and, from version 4, its own aim, which starts anew here.
    void AimCamera()
    {
        Put(uint32_t{0});
        Put(0.0f);
        Copy(kWord);
        if (version_ < 4)
            return;
        Skip(2 * kWord + kVector + 5 * kWord);
        Text();
        Skip(4 * kWord + kVector + 33 * kWord);
        Skip(kVector + 4 * kWord);
        if (version_ >= 6)
            Skip(kWord);
        for (auto left = Read<uint32_t>(); left > 0; --left)
        {
            Skip(3 * kWord);
            for (int point = 0; point < 3; ++point)
                Buffer(kPoint, false);
            Skip(3 * kVector + 3 * kWord);
        }
    }

    std::string in_, out_;
    size_t at_ = 0;
    uint32_t version_;
};

// The attribute `name` of the script object `object`, nullptr when the state has none with a text.
Attribute *textOf(State &state, std::string_view object, std::string_view name)
{
    for (auto &variable : state.variables)
    {
        auto *objects = std::get_if<std::vector<Object>>(&variable.value.elements);
        if (objects == nullptr || objects->empty() || variable.name.view() != object)
            continue;
        for (auto &attribute : objects->front().root.children)
            if (state.names[attribute.name].view() == name && !attribute.text.null())
                return &attribute;
    }
    return nullptr;
}
} // namespace

bool convertSeaState(std::string_view theirs, std::string &ours, Error &error)
{
    const auto fail = [&](size_t offset, const std::string &text) {
        return refuse(error, Section::SeaState, Problem::SeaState, offset, text);
    };
    constexpr std::string_view kVersioned = "ffffffff"; // then the version, four digits, and the text as before it
    uint32_t version = 0;
    std::string_view text = theirs;
    if (theirs.starts_with(kVersioned))
    {
        const auto digits = theirs.substr(kVersioned.size(), 4);
        const auto [end, problem] = std::from_chars(digits.data(), digits.data() + digits.size(), version, 16);
        if (digits.size() != 4 || problem != std::errc() || end != digits.data() + digits.size())
            return fail(0, "no version in " + quote(theirs));
        if (version > kSeaStateVersion)
            return fail(0, "version " + std::to_string(version) + " is newer than the known " +
                               std::to_string(kSeaStateVersion));
        text.remove_prefix(kVersioned.size() + digits.size());
    }
    auto bytes = storm::FromSizedHex(text);
    if (!bytes)
        return fail(0, quote(theirs) + " is no sized hex text");
    try
    {
        ours = storm::ToSizedHex(Converter(std::move(*bytes), version).Run());
    }
    catch (const Refused &refused)
    {
        return fail(refused.offset, refused.text);
    }
    return true;
}

bool convertSeaState(State &state, Error &error)
{
    Attribute *saved = textOf(state, "oSeaSave", "save");
    if (saved == nullptr)
        return true;
    std::string ours;
    if (!convertSeaState(saved->text.view(), ours, error))
        return false;
    state.seaState.assign(ours.begin(), ours.end());
    saved->text = Text({state.seaState.data(), state.seaState.size()});
    return true;
}
} // namespace storm::save_highseas

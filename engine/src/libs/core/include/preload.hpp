#pragma once
// Preloading: what the game would first read or build in the middle of play is prepared while a place loads, from one
// list for every kind of resource (README "Preloading").

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace storm::preload
{
enum class Kind : uint8_t
{
    Sound,
    Effect,
    Texture,
    MaterialMap, // a texture of numbers: what it is must be known before it is uploaded
};
inline constexpr std::string_view kKindNames[] = {"sound", "effect", "texture", "material map"};
// What a millisecond of reading in the middle of play is worth: a sound's only delays that sound, the others' hold the
// frame.
inline constexpr double kKindWeights[] = {0.25, 1, 1, 1};

struct Cost
{
    uint64_t bytes = 0; // it holds in memory
    float ms = 0;
};

// What a game's resources are called, in its profile's data: the ones whose id begins with `prefix` are needed in the
// places whose path begins with `place`, before the list has seen one used.
struct Rule
{
    std::string_view place;
    Kind kind{};
    std::string_view prefix;
};

// Prepares the resources of one kind. Every call comes from the game thread.
class Provider
{
  public:
    struct Found
    {
        std::string name;
        Cost cost; // about
    };
    virtual ~Provider() = default;
    // The resources whose id in the game's data begins with `prefix`.
    virtual std::vector<Found> Find(std::string_view prefix) = 0;
    // Makes the resource ready, or begins to on a thread of its own; nothing to do when it is. False: it is not there.
    virtual bool Prepare(const std::string &name) = 0;
    // Another place begins: what Prepare() has only queued is not needed.
    virtual void Cancel()
    {
    }
    // The system is low on memory: what Prepare() made and nothing uses goes.
    virtual void Release()
    {
        Cancel();
    }
    // Prepare() only queues: it costs the game thread nothing.
    virtual bool InBackground() const
    {
        return false;
    }
};
// nullptr: the kind's provider goes.
void Register(Kind kind, Provider *provider);

// A place begins to load. Its path says what it is, from the general to the particular: "sea",
// "land/tavern/SentJons_tavern".
void BeginPlace(std::string_view place);
// A turn of the loading screen: prepares for a few milliseconds. True: nothing is left that must be ready before the
// place is shown.
bool Advance();
// A frame of play: the periodic line about what was read in the middle of it.
void Frame();
// The system is low on memory: what was prepared and is not used is the first to go.
void Release();
// The game ends: what this place taught is kept.
void Save();

// Where the game takes a resource: it starts to be used, and it had to be read for that (after Used; while a place
// loads that is not in the middle of play). Game thread.
void Used(Kind kind, std::string_view name);
void Read(Kind kind, std::string_view name, Cost cost);
// A background provider has prepared it, maybe after the place was shown: what it really costs.
void Prepared(Kind kind, std::string_view name, Cost cost);
} // namespace storm::preload

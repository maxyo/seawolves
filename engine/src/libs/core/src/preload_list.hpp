#pragma once
// What the player's game read in the middle of play, by place, and what of it to prepare while a place loads.
// Pure: no files, no providers (preload.cpp has them). README "Preloading".

#include "preload.hpp"

#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace storm::preload
{
struct Item
{
    Kind kind{};
    std::string name;
    Cost cost;
};

struct Plan
{
    std::vector<Item> items; // in the order to prepare them
    uint64_t bytes = 0;
    size_t left_out = 0; // the budget had no room for them
    uint64_t left_out_bytes = 0;
};

class List
{
  public:
    // A place is a path, "land/tavern/SentJons_tavern": what it needs is counted for itself and for each part of the
    // path before it, and for every place at once (the empty path).
    void Begin(std::string_view place);

    // The place uses a resource now. Only one that had to be read (Read after Used), or is already on the list, counts.
    void Used(Kind kind, std::string_view name);
    // A resource was read: in the middle of play, or by the preparation (its real cost).
    void Read(Kind kind, std::string_view name, Cost cost);
    // The resource is not there any more.
    void Forget(Kind kind, std::string_view name);

    // What the place begun last will probably need: the items seen in it, and `given` (the profile's rules found them),
    // what saves the most reading in the middle of play for its bytes first (the often used, the slow to read, the
    // small), as much as `budget` bytes hold.
    Plan Choose(const std::vector<Item> &given, uint64_t budget) const;

    // False: nothing changed since the last call.
    bool TakeChanged()
    {
        return std::exchange(changed_, false);
    }

    // `game`: whose list it is (the profile's key); another game's is refused.
    std::string Json(std::string_view game) const;
    // False: the text is not this game's list of this version, whole (the list is empty then).
    bool Parse(std::string_view json, std::string_view game);

  private:
    using Key = std::pair<Kind, std::string>;
    struct Seen
    {
        Cost cost;
        std::map<std::string, uint32_t, std::less<>> in; // scope -> its visits that used the resource
    };
    void Count(Seen &item);
    void Halve(const std::string &scope);

    std::map<Key, Seen> items_;
    std::map<std::string, uint32_t, std::less<>> visits_; // scope -> how often it began
    std::vector<std::string> scopes_;                     // of the place begun last, the empty path first
    std::set<Key> counted_, unread_; // this visit's: already counted; used, but not on the list and not read
    bool changed_ = false;
};
} // namespace storm::preload

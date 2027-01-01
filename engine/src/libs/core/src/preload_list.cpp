#include "preload_list.hpp"

#include <algorithm>
#include <array>

#include <nlohmann/json.hpp>

namespace storm::preload
{
namespace
{
constexpr int kVersion = 1;
// Counts are halved here: what the player stopped using fades within as many visits.
constexpr uint32_t kMostVisits = 16;
// A smaller resource costs as much as this one: its reading, its entry, the allocator's share.
constexpr uint64_t kLeastBytes = 64 * 1024;
// A read this short is not felt where it happens: not worth memory held for it.
constexpr float kLeastMs = 1;

std::vector<std::string> Scopes(std::string_view place)
{
    std::vector<std::string> scopes{""};
    for (size_t at = place.find('/'); at != std::string_view::npos; at = place.find('/', at + 1))
        scopes.emplace_back(place.substr(0, at));
    if (!place.empty())
        scopes.emplace_back(place);
    return scopes;
}
} // namespace

void List::Halve(const std::string &scope)
{
    visits_[scope] /= 2;
    for (auto it = items_.begin(); it != items_.end();)
    {
        auto &in = it->second.in;
        if (const auto count = in.find(scope); count != in.end() && (count->second /= 2) == 0)
            in.erase(count);
        it = in.empty() ? items_.erase(it) : std::next(it);
    }
}

void List::Begin(std::string_view place)
{
    counted_.clear();
    unread_.clear();
    scopes_ = Scopes(place);
    for (const std::string &scope : scopes_)
        if (++visits_[scope] > kMostVisits)
            Halve(scope);
    changed_ = true;
}

void List::Count(Seen &item)
{
    for (const std::string &scope : scopes_)
        ++item.in[scope];
    changed_ = true;
}

void List::Used(Kind kind, std::string_view name)
{
    Key key{kind, name};
    const auto found = items_.find(key);
    if (found == items_.end())
        unread_.insert(std::move(key));
    else if (counted_.insert(std::move(key)).second)
        Count(found->second);
}

void List::Read(Kind kind, std::string_view name, Cost cost)
{
    const Key key{kind, name};
    if (const auto found = items_.find(key); found != items_.end())
        found->second.cost = cost;
    else if (cost.ms >= kLeastMs && unread_.erase(key))
    {
        Seen &item = items_[key];
        item.cost = cost;
        counted_.insert(key);
        Count(item);
    }
}

void List::Forget(Kind kind, std::string_view name)
{
    changed_ |= items_.erase({kind, std::string(name)}) != 0;
}

Plan List::Choose(const std::vector<Item> &given, uint64_t budget) const
{
    struct Wanted
    {
        Item item;
        double worth; // the reading it probably saves in the middle of play, per byte held
    };
    std::map<Key, Wanted> wanted;
    // `used` of the scope's visits used the item; this visit is counted already, so a place seen once says less than
    // one seen often.
    const auto want = [&](const Key &key, Cost cost, const std::string &scope, uint32_t used) {
        const auto visits = visits_.find(scope);
        const double share = static_cast<double>(used) / (visits == visits_.end() ? 1 : visits->second);
        const double saved = share * kKindWeights[static_cast<size_t>(key.first)] * std::max(cost.ms, kLeastMs);
        const double worth = saved / static_cast<double>(std::max(cost.bytes, kLeastBytes));
        Wanted &entry = wanted.try_emplace(key, Wanted{{key.first, key.second, cost}, 0}).first->second;
        entry.worth = std::max(entry.worth, worth);
    };
    const auto used_in = [](const Seen &item, const std::string &scope) {
        const auto count = item.in.find(scope);
        return count == item.in.end() ? 0 : count->second;
    };
    for (const auto &[key, item] : items_)
        for (const std::string &scope : scopes_)
            if (const uint32_t used = used_in(item, scope))
                want(key, item.cost, scope, used);
    // A rule is one visit more that used the item, in the most general part of the path: it gets a game without a list
    // started, and wears off where the player's visits say otherwise.
    for (const Item &item : given)
    {
        const Key key{item.kind, item.name};
        const auto seen = items_.find(key);
        const std::string &scope = scopes_.size() > 1 ? scopes_[1] : scopes_.at(0);
        if (seen == items_.end())
            want(key, item.cost, scope, 1);
        else
            want(key, seen->second.cost, scope, used_in(seen->second, scope) + 1);
    }

    std::vector<Wanted> order;
    for (auto &[key, entry] : wanted)
        order.push_back(std::move(entry));
    std::stable_sort(order.begin(), order.end(), [](const Wanted &a, const Wanted &b) { return a.worth > b.worth; });
    Plan plan;
    for (Wanted &entry : order)
    {
        const uint64_t bytes = entry.item.cost.bytes;
        if (plan.bytes + bytes > budget)
        {
            ++plan.left_out;
            plan.left_out_bytes += bytes;
            continue;
        }
        plan.bytes += bytes;
        plan.items.push_back(std::move(entry.item));
    }
    return plan;
}

std::string List::Json(std::string_view game) const
{
    nlohmann::json items = nlohmann::json::array();
    for (const auto &[key, item] : items_)
        items.push_back({{"kind", kKindNames[static_cast<size_t>(key.first)]},
                         {"name", key.second},
                         {"bytes", item.cost.bytes},
                         {"ms", item.cost.ms},
                         {"seen", item.in}});
    return nlohmann::json{{"version", kVersion}, {"game", game}, {"visits", visits_}, {"items", std::move(items)}}.dump(
        1, ' ', false, nlohmann::json::error_handler_t::replace);
}

bool List::Parse(std::string_view json, std::string_view game)
{
    *this = List{};
    try
    {
        const nlohmann::json root = nlohmann::json::parse(json);
        if (root.at("version").get<int>() != kVersion || root.at("game").get<std::string>() != game)
            return false;
        List read;
        for (const auto &[scope, count] : root.at("visits").items())
            read.visits_[scope] = count.get<uint32_t>();
        for (const nlohmann::json &entry : root.at("items"))
        {
            const auto kind = std::ranges::find(kKindNames, entry.at("kind").get<std::string>());
            if (kind == std::end(kKindNames))
                return false;
            Seen &item = read.items_[{static_cast<Kind>(kind - std::begin(kKindNames)), entry.at("name")}];
            item.cost = {entry.at("bytes").get<uint64_t>(), entry.at("ms").get<float>()};
            for (const auto &[scope, count] : entry.at("seen").items())
                item.in[scope] = count.get<uint32_t>();
        }
        *this = std::move(read);
        return true;
    }
    catch (const nlohmann::json::exception &)
    {
        return false;
    }
}
} // namespace storm::preload

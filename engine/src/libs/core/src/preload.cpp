#include "preload.hpp"

#include "preload_list.hpp"

#include "diagnostic_facts.hpp"
#include "file_read.hpp"
#include "fs.h"
#include "game_profile.hpp"
#include "loading_transaction.hpp"
#include "platform/durable_file.hpp"
#include "scene_load_status.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <deque>
#include <future>
#include <optional>

#include <fmt/format.h>
#include <spdlog/spdlog.h>

namespace storm::preload
{
namespace
{
using Clock = std::chrono::steady_clock;

// What the preparation may hold in all: less than the mixer keeps (48 MB, the least recently used goes first), so that
// the sounds prepared do not push each other out, nor a few others them.
constexpr uint64_t kBudgetBytes = 40ull << 20;
// The loading screen's frames go on between two of these.
constexpr std::chrono::milliseconds kSlice{8};
constexpr std::chrono::seconds kReport{60};

double Ms(Clock::duration time)
{
    return std::chrono::duration<double, std::milli>(time).count();
}

// What was read in the middle of play since the last periodic line.
struct Reads
{
    unsigned count = 0;
    double ms = 0, worst = 0;
    std::string worst_name;
};

struct State
{
    std::array<Provider *, std::size(kKindNames)> providers{};
    std::optional<List> list; // read with the first place
    std::string place;
    std::deque<Item> waiting; // for Advance(): the kinds the game thread prepares
    size_t prepared = 0;
    double prepare_ms = 0;
    std::array<Reads, std::size(kKindNames)> reads{};
    Clock::time_point reported = Clock::now();
    std::future<void> writing; // the list's file: its flush to the disk is not for a frame of play
};

State &Get()
{
    static State state;
    return state;
}

std::filesystem::path ListFile()
{
    return fs::GetCachePath() / "Preload" / "list.json";
}

List &TheList()
{
    State &s = Get();
    if (s.list)
        return *s.list;
    s.list.emplace();
    std::error_code ec;
    if (std::filesystem::exists(ListFile(), ec))
        if (const auto text = io::ReadFile<std::string>(ListFile());
            !text || !s.list->Parse(*text, gameProfileFacts().key))
            spdlog::warn("Preload: {} is damaged or not this game's: the list starts anew", ListFile().string());
    return *s.list;
}

bool Loading()
{
    return loading::active || loading::screen_up || render::GetSceneLoadStatus().active;
}

// The resources the game's profile names for this place.
std::vector<Item> Given(std::string_view place)
{
    std::vector<Item> given;
    for (const Rule &rule : gameProfileFacts().preload_rules)
        if (Provider *provider = Get().providers[static_cast<size_t>(rule.kind)];
            provider && place.starts_with(rule.place))
            for (Provider::Found &found : provider->Find(rule.prefix))
                given.push_back({rule.kind, std::move(found.name), found.cost});
    return given;
}

void PrepareOne(const Item &item)
{
    State &s = Get();
    Provider *provider = s.providers[static_cast<size_t>(item.kind)];
    if (!provider)
        return;
    ++s.prepared;
    if (!provider->Prepare(item.name))
    {
        spdlog::warn("Preload: {} '{}' is not in the game any more", kKindNames[static_cast<size_t>(item.kind)],
                     item.name);
        TheList().Forget(item.kind, item.name);
    }
}

void Report()
{
    State &s = Get();
    s.reported = Clock::now();
    std::string line;
    for (size_t kind = 0; kind < s.reads.size(); ++kind)
        if (Reads &reads = s.reads[kind]; reads.count)
        {
            line += fmt::format("{} {}={} {:.0f} ms, longest {:.0f} ms '{}'", line.empty() ? "" : ";", kKindNames[kind],
                                reads.count, reads.ms, reads.worst, reads.worst_name);
            reads = {};
        }
    if (!line.empty())
        facts::Log(facts::kReadInPlay).info("read in the middle of play at '{}':{}", s.place, line);
}
} // namespace

void Register(Kind kind, Provider *provider)
{
    Get().providers[static_cast<size_t>(kind)] = provider;
}

void BeginPlace(std::string_view place)
{
    State &s = Get();
    const auto started = Clock::now();
    Report();
    Save();
    for (Provider *provider : s.providers)
        if (provider)
            provider->Cancel();
    s.waiting.clear();
    s.place = place;
    TheList().Begin(place);
    Plan plan = TheList().Choose(Given(place), kBudgetBytes);
    spdlog::info("Preload: '{}': {} resources, {:.1f} MB, chosen in {:.1f} ms{}", place, plan.items.size(),
                 static_cast<double>(plan.bytes) / (1 << 20), Ms(Clock::now() - started),
                 plan.left_out ? fmt::format("; {} more, {:.1f} MB, are over the limit of {} MB", plan.left_out,
                                             static_cast<double>(plan.left_out_bytes) / (1 << 20), kBudgetBytes >> 20)
                               : "");
    s.prepared = 0;
    s.prepare_ms = 0;
    for (Item &item : plan.items)
        if (Provider *provider = s.providers[static_cast<size_t>(item.kind)]; provider && provider->InBackground())
            PrepareOne(item);
        else
            s.waiting.push_back(std::move(item));
}

bool Advance()
{
    State &s = Get();
    if (s.waiting.empty())
        return true;
    const auto started = Clock::now();
    do
    {
        const Item item = std::move(s.waiting.front());
        s.waiting.pop_front();
        PrepareOne(item);
    } while (!s.waiting.empty() && Clock::now() - started < kSlice);
    s.prepare_ms += Ms(Clock::now() - started);
    if (!s.waiting.empty())
        return false;
    spdlog::info("Preload: '{}' is prepared, {:.0f} ms of the loading screen", s.place, s.prepare_ms);
    return true;
}

void Frame()
{
    if (Clock::now() - Get().reported >= kReport)
    {
        Report();
        Save();
    }
}

void Release()
{
    State &s = Get();
    spdlog::warn("Low memory: what was prepared ahead goes, {} more are not begun", s.waiting.size());
    s.waiting.clear();
    for (Provider *provider : s.providers)
        if (provider)
            provider->Release();
}

void Save()
{
    State &s = Get();
    if (!s.list || !s.list->TakeChanged())
        return;
    if (s.writing.valid())
        s.writing.wait(); // the write before: a minute old or a place old
    s.writing = std::async(std::launch::async, [file = ListFile(), text = s.list->Json(gameProfileFacts().key)] {
        try
        {
            std::filesystem::create_directories(file.parent_path());
            durable::replace(file, text);
        }
        catch (const std::exception &e)
        {
            spdlog::error("Preload: the list cannot be kept: {}", e.what());
        }
    });
}

void Used(Kind kind, std::string_view name)
{
    if (!Loading() && Get().list)
        Get().list->Used(kind, name);
}

void Read(Kind kind, std::string_view name, Cost cost)
{
    State &s = Get();
    if (!s.list)
        return;
    s.list->Read(kind, name, cost); // while a place loads: a listed resource's cost, as it is now
    if (Loading())
        return;
    Reads &reads = s.reads[static_cast<size_t>(kind)];
    ++reads.count;
    reads.ms += cost.ms;
    if (cost.ms > reads.worst)
    {
        reads.worst = cost.ms;
        reads.worst_name = name;
    }
}

void Prepared(Kind kind, std::string_view name, Cost cost)
{
    TheList().Read(kind, name, cost);
}
} // namespace storm::preload

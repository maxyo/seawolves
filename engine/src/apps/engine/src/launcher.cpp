#ifndef __ANDROID__ // its launcher is an activity (app/android)
#include "launcher.hpp"

#include "platform/game_texts.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <system_error>
#include <utility>

namespace storm::launcher
{
namespace fs = std::filesystem;
using nlohmann::json;

Worker::Worker() : thread_([this] { Run(); })
{
}

Worker::~Worker()
{
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    added_.notify_one();
    thread_.join();
}

void Worker::Add(Job job)
{
    {
        std::lock_guard lock(mutex_);
        jobs_.push_back(std::move(job));
    }
    added_.notify_one();
}

bool Worker::Apply()
{
    std::vector<Result> results;
    {
        std::lock_guard lock(mutex_);
        results.swap(results_);
    }
    for (const auto &result : results)
        result();
    return !results.empty();
}

void Worker::Run()
{
    std::unique_lock lock(mutex_);
    while (true)
    {
        added_.wait(lock, [this] { return stop_ || !jobs_.empty(); });
        if (stop_)
            return;
        const Job job = std::move(jobs_.front());
        jobs_.pop_front();
        lock.unlock();
        Result result = job(stop_);
        lock.lock();
        if (result)
            results_.push_back(std::move(result));
    }
}

namespace
{
// The folders directly in `folder` by name, the hidden ones last. A name that is not text cannot be shown.
std::vector<fs::path> FoldersIn(const fs::path &folder, std::error_code &error)
{
    std::vector<std::pair<std::string, fs::path>> found;
    for (auto at = fs::directory_iterator(folder, error); !error && at != fs::directory_iterator(); at.increment(error))
    {
        std::error_code unknown; // a broken link, a folder of another user
        std::string name;
        try
        {
            name = library::utf8Text(at->path().filename());
        }
        catch (const std::system_error &) // Windows: a name with half of a UTF-16 pair
        {
            continue;
        }
        if (at->is_directory(unknown) && jni_text::IsUtf8(name))
            found.emplace_back((name[0] == '.' ? "1" : "0") + AsciiLower(name), at->path());
    }
    std::sort(found.begin(), found.end());
    std::vector<fs::path> folders;
    for (auto &[key, path] : found)
        folders.push_back(std::move(path));
    return folders;
}

// The Steam installation in `steam` and the other disks' libraries its libraryfolders.vdf names ("path" "<folder>").
void AddSteam(std::vector<fs::path> &found, const fs::path &steam, const Log &log)
{
    found.push_back(steam / "steamapps" / "common");
    std::string list;
    try
    {
        list = desktop::detail::fileText(steam / "steamapps" / "libraryfolders.vdf");
    }
    catch (const fs::filesystem_error &error)
    {
        log(Level::Error, std::string("Steam's other libraries are not shown: ") + error.what());
    }
    for (size_t at = list.find("\"path\""); at != list.npos; at = list.find("\"path\"", at + 1))
    {
        const auto open = list.find('"', at + 6), close = open == list.npos ? open : list.find('"', open + 1);
        if (close == list.npos)
            return;
        std::string path;
        for (size_t c = open + 1; c < close; ++c)
            if (list[c] != '\\' || list[++c] == '\\') // Valve's files escape the backslash
                path += list[c];
        found.push_back(storage::utf8Path(path) / "steamapps" / "common");
    }
}

const char *KindName(Place::Kind kind)
{
    switch (kind)
    {
    case Place::Kind::Home:
        return "home";
    case Place::Kind::Steam:
        return "steam";
    case Place::Kind::Disk:
        return "disk";
    }
    return "";
}

const char *RefusalName(library::Refusal refusal)
{
    switch (refusal)
    {
    case library::Refusal::Missing:
        return "missing";
    case library::Refusal::Unreadable:
        return "unreadable";
    case library::Refusal::NotGame:
        return "not_game";
    }
    return "";
}

std::string Shown(const std::string &title, const fs::path &folder)
{
    return title.empty() ? library::utf8Text(folder.filename()) : title;
}
} // namespace

std::vector<Place> Places(const std::function<const char *(const char *)> &environment, const Log &log,
                          const fs::path &root)
{
    std::vector<Place> places;
    const auto add = [&](Place::Kind kind, const fs::path &folder) {
        std::error_code absent;
        const auto path = fs::canonical(folder, absent);
        if (absent || !fs::is_directory(path, absent) || !jni_text::IsUtf8(library::utf8Text(path)) ||
            std::any_of(places.begin(), places.end(), [&](const Place &place) { return place.folder == path; }))
            return;
        places.push_back({kind, path});
    };
    const auto folder = [&](const char *variable) {
        const char *value = environment(variable);
        return value && *value ? storage::utf8Path(value) : fs::path();
    };
    std::vector<fs::path> steam;
#ifdef _WIN32
    (void)root;
    const auto home = folder("USERPROFILE");
    AddSteam(steam, folder("ProgramFiles(x86)") / "Steam", log);
#else
    const auto home = folder("HOME");
    for (const char *below : {".steam/steam", ".local/share/Steam", ".var/app/com.valvesoftware.Steam/data/Steam"})
        AddSteam(steam, home / below, log);
#endif
    if (!home.empty())
        add(Place::Kind::Home, home);
    for (const auto &library : steam)
        if (library.is_absolute())
            add(Place::Kind::Steam, library);
#ifdef _WIN32
    for (char letter = 'A'; letter <= 'Z'; ++letter)
        add(Place::Kind::Disk, std::string(1, letter) + ":\\");
#else
    // Where desktops mount the disks a player plugs in, and where he mounts his own.
    const auto user = folder("USER");
    for (const auto &mounts : {root / "media" / user, root / "run/media" / user, root / "mnt"})
    {
        std::error_code absent;
        for (const auto &disk : FoldersIn(mounts, absent))
            add(Place::Kind::Disk, disk);
    }
#endif
    return places;
}

Launcher::Launcher(desktop::BaseFolders base, std::vector<Place> places, Log log)
    : base_(std::move(base)), places_(std::move(places)), log_(std::move(log))
{
    auto loaded = desktop::loadGames(base_);
    library_ = std::move(loaded.library);
    if (!loaded.damaged.empty())
    {
        log_(Level::Error, "The list of games is damaged: " + loaded.damaged);
        Say("list_damaged");
        try
        {
            auto aside = desktop::setAsideDamagedGames(base_);
            library_ = std::move(aside.library);
            if (!aside.kept.empty())
                log_(Level::Info, "The damaged list is kept as " + aside.kept.string());
        }
        catch (const std::exception &error)
        {
            log_(Level::Error, std::string("The damaged list stays: ") + error.what());
        }
    }
    selected_ = Leading();
    Look();
    for (const auto &game : library_.games)
        Count(game.folder);
}

void Launcher::Say(const std::string &result, const std::string &detail)
{
    result_ = result;
    result_detail_ = detail;
}

fs::path Launcher::Leading() const
{
    return !library_.last.empty() ? library_.last : library_.games.empty() ? fs::path() : library_.games[0].folder;
}

const library::Game *Launcher::Selected() const
{
    for (const auto &game : library_.games)
        if (game.folder == selected_)
            return &game;
    return nullptr;
}

// Asks the folder of every entry that has not been asked yet what it is.
void Launcher::Look()
{
    std::erase_if(seen_, [&](const auto &seen) { return !library::find(library_, seen.first); });
    for (const auto &game : library_.games)
        if (!seen_.contains(game.folder))
            See(game.folder);
}

void Launcher::See(const fs::path &folder)
{
    const auto [at, added] = seen_.try_emplace(folder);
    auto &seen = at->second;
    if (added)
        seen.id = next_id_++;
    seen.refusal.reset();
    try
    {
        seen.description = library::describe(folder);
    }
    catch (const library::NotPlayable &error)
    {
        log_(Level::Error, error.what());
        seen.refusal = error.refusal;
    }
}

// Its size, and in the list what else the folder says of itself now.
void Launcher::Count(const fs::path &folder)
{
    sizes_.Add([this, folder](const std::atomic<bool> &stop) -> Worker::Result {
        std::optional<uint64_t> bytes;
        std::string failure;
        try
        {
            bytes = library::folderBytes(folder, stop);
            if (!bytes)
                return {};
        }
        catch (const fs::filesystem_error &error)
        {
            failure = error.what();
        }
        return [this, folder, bytes, failure] {
            const auto seen = seen_.find(folder);
            if (seen == seen_.end() || seen->second.refusal)
                return; // disconnected meanwhile, or its row says what is wrong with the folder
            if (!bytes)
                return log_(Level::Error, "The size of a game is not known: " + failure);
            const auto &now = seen->second.description;
            const auto *game = library::find(library_, folder);
            if (game->bytes != bytes || game->title != now.title || game->version != now.version)
                Change([&](library::Library &library) {
                    if (library::find(library, folder))
                        library::put(library, folder, now).bytes = bytes;
                });
        };
    });
}

// Changes the list on disk and takes it as it is there now: another launcher or a game started without one may have
// changed it too. A list that cannot be written stays as it was, and the player is told.
bool Launcher::Change(const std::function<void(library::Library &)> &change)
{
    try
    {
        library_ = desktop::changeGames(base_, change);
    }
    catch (const std::exception &error)
    {
        log_(Level::Error, std::string("The list of games is not written: ") + error.what());
        Say("list_not_saved");
        return false;
    }
    Look();
    if (!Selected())
        selected_ = Leading();
    return true;
}

void Launcher::Add(const fs::path &folder)
{
    browsing_ = false;
    const auto shown = library::utf8Text(folder);
    try
    {
        std::error_code error;
        const auto path = fs::canonical(folder, error);
        if (error || !jni_text::IsUtf8(library::utf8Text(path)))
            throw library::NotPlayable(error == std::errc::no_such_file_or_directory ? library::Refusal::Missing
                                                                                     : library::Refusal::Unreadable,
                                       folder.string() + ": " + error.message());
        const auto description = library::describe(path);
        if (!Change([&](library::Library &library) { library::put(library, path, description); }))
            return;
        log_(Level::Info, "Game connected: " + path.string());
        selected_ = path;
        Count(path);
    }
    catch (const library::NotPlayable &error)
    {
        log_(Level::Error, std::string("Not connected: ") + error.what());
        Say(std::string("folder_") + RefusalName(error.refusal), jni_text::IsUtf8(shown) ? shown : std::string());
    }
}

// Takes the game off the list, with the caches of its build unless another entry is the same build. Its folder and its
// saves stay.
void Launcher::Remove(const library::Game &game)
{
    const auto folder = game.folder;
    if (!Change([&](library::Library &library) { library::remove(library, folder); }))
        return;
    log_(Level::Info, "Game disconnected: " + folder.string());
    std::vector<fs::path> others;
    for (const auto &other : library_.games)
        others.push_back(other.folder);
    builds_.Add([this, folder, others](const std::atomic<bool> &) -> Worker::Result {
        try
        {
            const auto build = desktop::buildIdentity(folder);
            for (const auto &other : others)
            {
                std::error_code away; // an entry whose disk is away has no build to compare
                if (fs::exists(other, away) && desktop::buildIdentity(other) == build)
                    return {};
            }
            fs::remove_all(desktop::cacheFolder(base_, build));
            return {};
        }
        catch (const std::exception &error)
        {
            return [this, line = std::string("The caches of its build stay: ") + error.what()] {
                log_(Level::Info, line);
            };
        }
    });
}

// Checked on a thread: the build's identity reads the whole PROGRAM folder.
void Launcher::Play()
{
    const auto *game = Selected();
    if (!game)
        return;
    starting_ = true;
    builds_.Add([this, folder = game->folder](const std::atomic<bool> &) -> Worker::Result {
        std::string failure;
        try
        {
            library::describe(folder);
            desktop::gameFolders(base_, folder);
        }
        catch (const std::exception &error)
        {
            failure = error.what();
        }
        return [this, folder, failure] {
            starting_ = false;
            if (failure.empty())
            {
                started_ = folder;
                return;
            }
            See(folder);
            if (seen_.at(folder).refusal)
                return; // its row says why
            log_(Level::Error, "The game does not start: " + failure);
            Say("start_failed");
        };
    });
}

void Launcher::Open(const fs::path &folder)
{
    open_ = folder;
    loading_ = true;
    folders_.clear();
    listings_.Add([this, folder, opening = ++opening_](const std::atomic<bool> &stop) -> Worker::Result {
        std::error_code error;
        std::vector<Folder> found;
        for (const auto &path : FoldersIn(folder, error))
        {
            if (stop || opening != opening_)
                return {};
            Folder entry{path, {}};
            try
            {
                entry.game = library::describe(path);
            }
            catch (const library::NotPlayable &)
            {
                // Most folders are no game.
            }
            found.push_back(std::move(entry));
        }
        return [this, opening, found = std::move(found), error]() mutable {
            if (opening != opening_)
                return;
            loading_ = false;
            unreadable_ = static_cast<bool>(error);
            folders_ = std::move(found);
        };
    });
}

void Launcher::Drop(const fs::path &path)
{
    if (starting_)
        return;
    Say({});
    std::error_code error;
    Add(fs::is_regular_file(path, error) ? path.parent_path() : path);
}

void Launcher::Act(const std::string &verb, const std::string &value)
{
    if (starting_)
        return;
    // The state names the places and the folders by their place in the lists.
    const auto at = [&](const auto &list) {
        for (const auto &entry : list)
            if (std::to_string(&entry - list.data()) == value)
                return &entry;
        log_(Level::Error, "The screen named no entry of the list: " + verb + " " + value);
        return decltype(list.data())(nullptr);
    };
    const auto game = [&]() -> const library::Game * {
        for (const auto &entry : library_.games)
            if (std::to_string(seen_.at(entry.folder).id) == value)
                return &entry;
        log_(Level::Error, "The screen named no game of the list: " + verb + " " + value);
        return nullptr;
    };
    Say({});
    if (verb == "play")
        Play();
    else if (verb == "add" || verb == "folder")
    {
        browsing_ = true;
        const auto start = !open_.empty() ? open_ : places_.empty() ? base_.data.root_path() : places_[0].folder;
        Open(start);
    }
    else if (verb == "browse-close")
        browsing_ = false;
    else if (verb == "up")
        Open(open_.parent_path());
    else if (verb == "back") // Escape where nothing is open
        return;
    else if (verb == "select")
    {
        if (const auto *chosen = game())
            selected_ = chosen->folder;
    }
    else if (verb == "delete-game")
    {
        if (const auto *chosen = game())
            Remove(*chosen);
    }
    else if (verb == "place")
    {
        if (const auto *place = at(places_))
            Open(place->folder);
    }
    else if (verb == "enter")
    {
        if (const auto *folder = at(folders_))
            Open(fs::path(folder->path));
    }
    else if (verb == "connect")
    {
        if (const auto *folder = at(folders_))
            Add(fs::path(folder->path));
    }
    else
        log_(Level::Error, "The launcher has no action " + verb);
}

bool Launcher::Update()
{
    const bool sizes = sizes_.Apply(), listings = listings_.Apply(), builds = builds_.Apply();
    return sizes || listings || builds;
}

std::string Launcher::State(const std::string &system_language) const
{
    json state{{"offers", {"folder"}},
               {"keeps", true},
               {"hasGame", !library_.games.empty()},
               {"problem", ""},
               {"starting", starting_}};
    std::string language = system_language;
    if (!result_.empty())
    {
        state["result"] = {{"key", result_}, {"args", json::array()}};
        if (!result_detail_.empty())
            state["result"]["args"].push_back(result_detail_);
    }
    auto games = json::array();
    for (const auto &game : library_.games)
    {
        const auto &seen = seen_.at(game.folder);
        json row{{"id", std::to_string(seen.id)},
                 {"name", Shown(seen.refusal ? game.title : seen.description.title, game.folder)},
                 {"version", seen.refusal ? game.version : seen.description.version},
                 {"place", library::utf8Text(game.folder)},
                 {"problem", seen.refusal ? RefusalName(*seen.refusal) : ""},
                 {"selected", game.folder == selected_}};
        if (game.bytes)
            row["bytes"] = *game.bytes;
        games.push_back(std::move(row));
        if (game.folder == Leading() && !seen.description.language.empty())
            language = seen.description.language;
    }
    state["phase"] = browsing_ ? "browse" : games.empty() ? "setup" : "ready";
    if (!games.empty())
        state["games"] = std::move(games);
    if (browsing_)
    {
        auto places = json::array(), folders = json::array();
        for (size_t i = 0; i < places_.size(); ++i)
            places.push_back(
                {{"id", std::to_string(i)},
                 {"kind", KindName(places_[i].kind)},
                 {"name", places_[i].kind == Place::Kind::Steam ? "Steam" : library::utf8Text(places_[i].folder)},
                 {"selected", places_[i].folder == open_}});
        for (size_t i = 0; i < folders_.size(); ++i)
        {
            json row{{"id", std::to_string(i)}, {"name", library::utf8Text(folders_[i].path.filename())}};
            if (const auto &game = folders_[i].game)
                row["game"] = {{"name", Shown(game->title, folders_[i].path)}, {"version", game->version}};
            folders.push_back(std::move(row));
        }
        state["browse"] = {{"path", library::utf8Text(open_)},
                           {"up", open_.has_relative_path()},
                           {"loading", loading_},
                           {"problem", unreadable_ && !loading_ ? "unreadable" : ""},
                           {"places", std::move(places)},
                           {"folders", std::move(folders)}};
    }
    return json{{"screen", "launcher"}, {"language", language}, {"launcher", std::move(state)}}.dump();
}
} // namespace storm::launcher
#endif

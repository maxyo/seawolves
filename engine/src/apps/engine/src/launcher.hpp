#pragma once
// The desktop's launcher without its window: the player's list of games, the folders shown to find one in, and the
// state of the interface's screen "launcher" (libs/ui/src/screens/launcher.cpp). The game's folder is only read.

#include "platform/desktop_settings.hpp"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace storm::launcher
{
// Runs jobs in order on a thread of its own; what each found is applied by the owner's thread.
class Worker
{
  public:
    using Result = std::function<void()>;
    using Job = std::function<Result(const std::atomic<bool> &stop)>;

    Worker();
    ~Worker(); // the running job is told to stop, the others do not run
    void Add(Job job);
    bool Apply(); // the results since the last call; true when there were any

  private:
    void Run();

    std::mutex mutex_;
    std::condition_variable added_;
    std::deque<Job> jobs_;
    std::vector<Result> results_;
    std::atomic<bool> stop_ = false;
    std::thread thread_; // last: it uses the others
};

enum class Level
{
    Info,
    Error
};
using Log = std::function<void(Level, const std::string &)>;

// A folder the player's games are usually in or below.
struct Place
{
    enum class Kind
    {
        Home,
        Steam,
        Disk
    } kind;
    std::filesystem::path folder;
};

// Those of this computer that are there: the home folder, Steam's libraries, the other disks. `environment` as
// desktop::baseFolders takes it; `root`: where the system's folders are.
std::vector<Place> Places(const std::function<const char *(const char *)> &environment, const Log &log,
                          const std::filesystem::path &root = "/");

class Launcher
{
  public:
    Launcher(desktop::BaseFolders base, std::vector<Place> places, Log log);

    // What the player did on the screen (Action{node "APP"}).
    void Act(const std::string &verb, const std::string &value);
    // Something dropped on the window: a game's folder, or a file in it.
    void Drop(const std::filesystem::path &path);
    // Takes what the threads found; true when the state changed.
    bool Update();
    // The interface's state channel "launcher". `system_language` ("russian", …) is used until a game is there.
    std::string State(const std::string &system_language) const;
    // The game the player started; empty while none.
    const std::filesystem::path &Started() const
    {
        return started_;
    }
    // The game whose language and look the launcher has: the last one started, else the first; empty: no game.
    std::filesystem::path Leading() const;

  private:
    struct Seen // what an entry's folder says now
    {
        unsigned id; // the entry's on the screen: another process's change of the list does not move it to another game
        std::optional<library::Refusal> refusal;
        library::Description description;
    };
    struct Folder
    {
        std::filesystem::path path;
        std::optional<library::Description> game;
    };

    void Look();
    void See(const std::filesystem::path &folder);
    void Count(const std::filesystem::path &folder);
    bool Change(const std::function<void(library::Library &)> &change);
    void Add(const std::filesystem::path &folder);
    void Remove(const library::Game &game);
    void Play();
    void Open(const std::filesystem::path &folder);
    void Say(const std::string &result, const std::string &detail = {});
    const library::Game *Selected() const;

    desktop::BaseFolders base_;
    std::vector<Place> places_;
    Log log_;
    library::Library library_;
    std::map<std::filesystem::path, Seen> seen_; // of library_.games
    unsigned next_id_ = 0;
    std::filesystem::path selected_, started_;
    std::string result_, result_detail_; // what the last action left to say

    bool starting_ = false; // the chosen game is being checked: nothing else is done
    bool browsing_ = false, loading_ = false, unreadable_ = false;
    std::filesystem::path open_; // the folder shown
    std::vector<Folder> folders_;
    std::atomic<uint64_t> opening_ = 0; // a listing of an earlier folder ends early, and is dropped when it comes late

    Worker sizes_, listings_, builds_; // last: their results use the others
};
} // namespace storm::launcher

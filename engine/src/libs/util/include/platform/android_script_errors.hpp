#pragma once
#include <cstdint>
#include <string>
#include <vector>
namespace storm::android
{
// Game-thread monotonic error serial, on every platform. A synchronous optional adapter (the land HUD's, a touch
// interface script) can reject a partially executed script event even when the interpreter logs and continues.
inline uint64_t scriptErrorEpoch = 0;

// Where a script error was raised: the script file and its line; an empty file for an error outside any script line
// (an engine call, an event with no instruction).
struct ScriptErrorOrigin
{
    std::string file;
    int line = 0;
};

// Collects the origin of every script error raised while it lives, in order; an outer scope gets the errors of the
// scopes inside it too. Game thread only, as the epoch.
class ScriptErrorScope
{
  public:
    ScriptErrorScope() : outer_(current_)
    {
        current_ = this;
    }
    ~ScriptErrorScope()
    {
        current_ = outer_;
    }
    ScriptErrorScope(const ScriptErrorScope &) = delete;
    ScriptErrorScope &operator=(const ScriptErrorScope &) = delete;

    const std::vector<ScriptErrorOrigin> &errors() const
    {
        return errors_;
    }

    // The script VM's report of one error.
    static void Report(const ScriptErrorOrigin &origin)
    {
        ++scriptErrorEpoch;
        for (ScriptErrorScope *scope = current_; scope; scope = scope->outer_)
            scope->errors_.push_back(origin);
    }

  private:
    ScriptErrorScope *outer_;
    std::vector<ScriptErrorOrigin> errors_;
    static inline ScriptErrorScope *current_ = nullptr;
};
} // namespace storm::android

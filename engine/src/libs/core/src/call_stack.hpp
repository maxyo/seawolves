#pragma once

// The calls the scripts are in, for an error's log and for the built-ins that ask who called: events, script functions
// and built-ins. The innermost kKept are known.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

struct ScriptCall
{
    static constexpr uint32_t kNoArguments = UINT32_MAX; // an event

    // The texts are the function table's or the event's caller's: they outlive the call.
    const char *file; // empty for an event
    uint32_t line;
    const char *name;
    uint32_t stack_offset; // where its arguments start on the script stack
    uint32_t arguments;
};

class CallStack
{
  public:
    static constexpr size_t kKept = 64;

    // One call, for as long as this object lives.
    class Entry
    {
      public:
        Entry(CallStack &calls, const ScriptCall &call) : calls_(calls)
        {
            calls.lost_ = std::min(calls.lost_, calls.depth_);
            if (calls.depth_ - calls.lost_ == kKept)
                calls.lost_++;
            calls.calls_[calls.depth_++ % kKept] = call;
        }
        ~Entry()
        {
            calls_.depth_--;
        }
        Entry(const Entry &) = delete;
        Entry &operator=(const Entry &) = delete;

      private:
        CallStack &calls_;
    };

    [[nodiscard]] size_t size() const
    {
        return depth_ - std::min(lost_, depth_);
    }
    // The n-th call from the innermost one, n < size().
    const ScriptCall &operator[](size_t n) const
    {
        return calls_[(depth_ - 1 - n) % kKept];
    }

  private:
    std::array<ScriptCall, kKept> calls_;
    size_t depth_ = 0;
    size_t lost_ = 0; // the outermost calls whose entries deeper ones took
};

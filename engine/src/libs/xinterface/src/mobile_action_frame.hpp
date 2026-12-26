#pragma once

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>
#include <tuple>

#include "storm_ui/action.h"

namespace storm::mobile
{
// What became of one widget action of the touch UI (XINTERFACE::MobileApplyAction). The UI gets
// the answer: applied once the action's script events have run (the model that follows shows its
// result), refused with the reason after the frame's model. A deferred action is answered when it is retried.
struct ActionOutcome
{
    enum State
    {
        Applied,
        Refused,
        Deferred,
    } state = Applied;
    std::string reason;
};

// Why a widget action does not reach the open interface `screen` at its opening `opening`, nullptr when it does. The
// one check of the opening: a tap made on a window the game has closed and opened again since is refused here.
inline const char *ActionMisdirected(const storm::ui::Action &action, std::string_view screen, uint64_t opening)
{
    if (action.screen != screen)
        return "another interface is open";
    if (action.opening != opening)
        return "made on an earlier opening of the interface";
    return nullptr;
}

// Whether the edit field takes a text of `length` characters. The ini's `most` (-1 none) counts what a keyboard types;
// the trade scripts write longer amounts to their fields themselves (Caribbean Legend's `ADD_ALL_BUTTON`, 5 allowed),
// so an amount, a whole number offered for a row, is held by the int it is read into.
inline bool FieldTakes(const storm::ui::Action &action, size_t length, int most)
{
    if (most < 0 || length <= static_cast<size_t>(most))
        return true;
    const char *const end = action.value.data() + action.value.size();
    int amount = 0;
    const auto read = std::from_chars(action.value.data(), end, amount);
    return !action.guard.empty() && read.ec == std::errc() && read.ptr == end;
}

// The touch UI's widget actions of one interface frame (XINTERFACE::MobileApplyActions) run in the order the player
// made them, each action's script events before the next action (Execute would run them newest first). Widget actions
// are silent: the press click came with "uisound:press" when the gesture started.
class UiAction
{
  public:
    // Scope of one widget action of the touch UI (XINTERFACE::MobileApplyActions).
    class Scope
    {
      public:
        explicit Scope(UiAction &action) : action_(action)
        {
            action_.active_ = true;
        }
        ~Scope()
        {
            action_.active_ = false;
        }
        Scope(const Scope &) = delete;
        Scope &operator=(const Scope &) = delete;

      private:
        UiAction &action_;
    };
    // True while a widget action of the touch UI runs: CINODE::DoAction does not click.
    bool Active() const
    {
        return active_;
    }

  private:
    bool active_ = false;
};
inline UiAction uiAction;

// How much the game's amount window lets the player take and give of the row it is open on ("reach", asked of the
// amount field): what its script leaves in the field when offered the whole of either side.
struct AmountReach
{
    std::string node;     // the field
    std::string row;      // the guard it was asked under, the row the window is open on
    uint64_t opening = 0; // of the interface
    int take = 0;
    int give = 0;
};

// Asks it: `action.value` is "<all of theirs>,<all of ours>"; `offer(text)` puts a text into the field and runs its
// script events, `held()` is the number the field holds then. The window's script reads every number after a negative
// one as giving until a zero, so a zero goes before each and last, which leaves the window as it was: nothing set.
template <class Offer, class Held>
ActionOutcome AskReach(const storm::ui::Action &action, Offer &&offer, Held &&held, AmountReach &reach)
{
    const char *const end = action.value.data() + action.value.size();
    int theirs = -1, ours = -1;
    const auto first = std::from_chars(action.value.data(), end, theirs);
    if (first.ec != std::errc() || first.ptr == end || *first.ptr != ',' ||
        std::from_chars(first.ptr + 1, end, ours).ptr != end || theirs < 0 || ours < 0)
        return {ActionOutcome::Refused, "a reach is asked as '<theirs>,<ours>'"};
    AmountReach found{action.node, action.guard, action.opening};
    for (const auto &[most, sign, result] : {std::tuple(theirs, "", &found.take), std::tuple(ours, "-", &found.give)})
        for (const bool zero : {true, false})
        {
            const auto outcome = offer(zero ? std::string("0") : sign + std::to_string(most));
            if (outcome.state != ActionOutcome::Applied)
                return outcome;
            if (!zero)
                *result = std::max(0, held());
        }
    const auto outcome = offer("0");
    if (outcome.state == ActionOutcome::Applied)
        reach = std::move(found);
    return outcome;
}

// Rounds of the game's answer in one frame: the trade adapter's longest chain is three (a confirmed deal opened
// again: the row's selection answered, its window, its reach asked). A screen that sends again on every build would
// never end.
inline constexpr int kSettleRounds = 4;

// The touch UI's answer in the frame of its action: while `pending()` (actions queued, the interface the same),
// `round()` applies them with their script events and hands the screen the model after them, which may send the next
// step. False when actions are still pending after kSettleRounds rounds.
template <class Pending, class Round> bool SettleActions(Pending &&pending, Round &&round)
{
    for (int done = 0; pending(); ++done)
    {
        if (done == kSettleRounds)
            return false;
        round();
    }
    return true;
}
} // namespace storm::mobile

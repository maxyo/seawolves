// The widget actions of one interface frame against the store's scripts (interface/store.c):
// XINTERFACE's event list (pushed at its head by MSG_INTERFACE_SET_EVENT, run from its head) and
// the two handlers a re-selection reaches. The events an action queued run before the next action
// is applied (XINTERFACE::DoControl), so the whole batch is answered in the frame it arrived in. Selecting row A, then
// row B sends QTY_CANCEL_BUTTON press (A's deal) and TABLE_LIST activate (B) in one batch.
#include "mobile_action_frame.hpp"

#include <cstdio>
#include <deque>
#include <string>
#include <vector>

#include <catch2/catch.hpp>

namespace
{

struct Event
{
    std::string name;
    Event *next = nullptr;
};

// The store's script state and handlers (ProcessCancelExit, ShowItemInfo with TransactionOK at
// BuyOrSell 0, EndTooltip).
struct Store
{
    bool open = true;
    bool deal = false; // bShowChangeWin
    int row = -1;      // the row the deal shows
    int selected = -1; // TABLE_LIST.select
    int amount = 0;    // qty_edit

    void Run(const std::string &event)
    {
        if (event == "exitCancel")
        {
            if (deal)
                deal = false; // EndTooltip
            else
                open = false; // IDoExit
        }
        else if (event == "ShowItemInfo")
        {
            if (deal)
                deal = false; // TransactionOK, nothing set: EndTooltip
            else
            {
                deal = true;
                row = selected;
                amount = 0; // qty_edit.str = "0"
            }
        }
    }
};

struct Interface
{
    Store store;
    Event *events = nullptr; // XINTERFACE::m_pEvents
    std::deque<std::string> actions;

    void Queue(const std::string &name)
    {
        events = new Event{name, events};
    }
    void RunEvents()
    {
        while (events)
        {
            Event *event = events;
            events = event->next;
            store.Run(event->name);
            delete event;
        }
    }
    // XINTERFACE's frame: the widget actions (DoControl), each one's queued events right after it (`each`), else
    // all of them together afterwards (the next Execute).
    void Frame(bool each)
    {
        while (!actions.empty())
        {
            const std::string action = actions.front();
            actions.pop_front();
            if (action == "cancel")
                Queue("exitCancel"); // QTY_CANCEL_BUTTON: click,event:exitCancel
            else if (action.rfind("row:", 0) == 0)
            {
                store.selected = std::stoi(action.substr(4)); // SelectLine, at once
                Queue("ShowItemInfo");                        // activate,event:ShowItemInfo
            }
            if (each)
                RunEvents();
        }
        RunEvents();
    }
};

void Reselect(Interface &game, bool each)
{
    game.actions = {"row:0"};
    game.Frame(each);
    REQUIRE((game.store.open && game.store.deal && game.store.row == 0));
    game.store.amount = 40;             // the player sets an amount on A
    game.actions = {"cancel", "row:1"}; // the trade adapter: close A's deal, open B
    game.Frame(each);                   // one frame answers both
}

} // namespace

TEST_CASE("mobile_action_frame")
{
    {
        Interface game;
        Reselect(game, false);
        REQUIRE(!game.store.open); // the defect: both events in one frame run in reverse
    }
    for (int round = 0; round < 3; ++round)
    {
        Interface game;
        Reselect(game, true);
        REQUIRE((game.store.open && game.store.deal && game.store.row == 1 && game.store.amount == 0));
        REQUIRE(game.actions.empty());
        // A → B → C → B: every re-selection keeps the store open with a fresh deal.
        for (int row : {2, 1, 0})
        {
            game.store.amount = 7;
            game.actions = {"cancel", "row:" + std::to_string(row)};
            game.Frame(true);
            REQUIRE((game.store.open && game.store.deal && game.store.row == row && game.store.amount == 0));
        }
        // A tap on the open row closes its deal only (the UI sends the cancel alone).
        game.actions = {"cancel"};
        game.Frame(true);
        REQUIRE((game.store.open && !game.store.deal));
        // Without a deal open, a row opens at once.
        game.actions = {"row:2"};
        game.Frame(true);
        REQUIRE((game.store.open && game.store.deal && game.store.row == 2));
    }
    // The interface click belongs to the gesture (the UI's "uisound:press" when a press starts):
    // the widget actions the UI sends are silent in CINODE::DoAction, a re-selection's pair and a
    // quantity drag's 50 texts alike; the game's own presses (no UI action running) still click.
    {
        int clicks = 0;
        const auto do_action = [&] { // CINODE::DoAction with bFirstPress
            if (!storm::mobile::uiAction.Active())
                ++clicks;
        };
        const auto widget_action = [&] {
            const storm::mobile::UiAction::Scope programmatic(storm::mobile::uiAction);
            do_action();
        };
        widget_action(); // QTY_CANCEL_BUTTON press
        widget_action(); // TABLE_LIST activate, the next frame
        for (int step = 0; step < 50; ++step)
            widget_action(); // a drag: one text per step
        REQUIRE((clicks == 0 && !storm::mobile::uiAction.Active()));
        do_action(); // a press of the game itself
        REQUIRE(clicks == 1);
    }
    std::puts("PASS the touch UI's widget actions never click: a re-selection and a 50-step drag are silent");
    std::puts("PASS store re-selection: each action's script event before the next action keeps the store open, in one "
              "frame, the next row's deal starts at 0");
}

// A confirmed deal that deals again (the store's adapter): the game's TransactionOK closes the window; the screen,
// given the model after it, opens the same row again, and that window is in the model of the same frame.
TEST_CASE("the next step of the game's answer is in the model of the tap's frame")
{
    Interface game;
    game.actions = {"row:0"};
    game.Frame(true);
    std::vector<bool> models; // what each model handed to the screen in the frame shows: a window open
    const auto screen = [&] {
        models.push_back(game.store.deal);
        if (!game.store.deal)
            game.actions.push_back("row:0"); // the adapter's step "again"
    };
    game.actions = {"row:0"}; // OK with an amount: TransactionOK closes the deal (ShowItemInfo with the window open)
    game.Frame(true);
    screen(); // the frame's model (Realize)
    const bool settled = storm::mobile::SettleActions([&] { return !game.actions.empty(); },
                                                      [&] {
                                                          game.Frame(true);
                                                          screen();
                                                      });
    REQUIRE(settled);
    REQUIRE(models == std::vector<bool>{false, true});

    // A screen that sends on every build: stopped after kSettleRounds, the rest left for the next frame.
    int rounds = 0;
    game.actions = {"cancel"};
    REQUIRE_FALSE(storm::mobile::SettleActions([&] { return !game.actions.empty(); },
                                               [&] {
                                                   game.Frame(true);
                                                   game.actions.push_back("cancel");
                                                   ++rounds;
                                               }));
    REQUIRE(rounds == storm::mobile::kSettleRounds);
    REQUIRE(game.actions.size() == 1);
}

// A tap made on a window the game has closed and opened again since reaches neither opening: the press was meant for
// the old window's node, which the new one may show for another row or deal.
TEST_CASE("a widget action of an earlier opening is refused with the reason")
{
    storm::ui::Action press;
    press.screen = "store";
    press.node = "QTY_OK_BUTTON";
    press.verb = "press";
    press.opening = 7;
    REQUIRE(storm::mobile::ActionMisdirected(press, "store", 7) == nullptr);
    REQUIRE(std::string(storm::mobile::ActionMisdirected(press, "store", 8)) ==
            "made on an earlier opening of the interface");
    REQUIRE(std::string(storm::mobile::ActionMisdirected(press, "items", 7)) == "another interface is open");
}

// The amount window of the games' trade scripts (ChangeQTY_EDIT): the field keeps the way it was given until a zero,
// and holds what the window made of the amount asked, without its sign.
TEST_CASE("an amount is not held to the length a keyboard may type")
{
    using storm::mobile::FieldTakes;
    storm::ui::Action offer;
    offer.guard = "row";
    offer.value = "-104813";
    CHECK(FieldTakes(offer, 7, 5));
    offer.value = "99999999999"; // no int
    CHECK(!FieldTakes(offer, 11, 5));
    offer.value = "12a456";
    CHECK(!FieldTakes(offer, 6, 5));
    CHECK(FieldTakes(offer, 6, -1));
    offer.value = "104813";
    offer.guard.clear(); // a name of digits
    CHECK(!FieldTakes(offer, 6, 5));
    CHECK(FieldTakes(offer, 6, 6));
}

TEST_CASE("the reach of an amount window is what its script leaves of either side, and the window ends as it was")
{
    struct Window
    {
        int most_taken, most_given;
        std::string field = "3"; // left giving three
        bool giving = true;
        storm::mobile::ActionOutcome Offer(const std::string &text)
        {
            int amount = std::stoi(text);
            giving = amount != 0 && (giving || amount < 0);
            amount = std::min(std::abs(amount), giving ? most_given : most_taken);
            field = std::to_string(amount);
            return {};
        }
    };
    storm::ui::Action ask;
    ask.node = "QTY_EDIT";
    ask.verb = "reach";
    ask.value = "79,19";
    ask.guard = "row";
    ask.opening = 3;
    storm::mobile::AmountReach reach;
    // -5: the games' storages leave a negative amount where the hold of the other side is over its limit
    for (const auto &[taken, given] : {std::pair(27, 0), std::pair(0, 19), std::pair(100, 100), std::pair(4, -5)})
    {
        Window window{taken, given};
        const auto outcome = storm::mobile::AskReach(
            ask, [&](const std::string &text) { return window.Offer(text); }, [&] { return std::stoi(window.field); },
            reach);
        REQUIRE(outcome.state == storm::mobile::ActionOutcome::Applied);
        CHECK(reach.take == std::min(taken, 79));
        CHECK(reach.give == std::clamp(given, 0, 19));
        CHECK((window.field == "0" && !window.giving));
        CHECK((reach.node == "QTY_EDIT" && reach.row == "row" && reach.opening == 3));
    }

    // A field that refuses keeps the last answer and says why; so does an ask that is no pair of amounts.
    const auto refused = storm::mobile::AskReach(
        ask,
        [](const std::string &) {
            return storm::mobile::ActionOutcome{storm::mobile::ActionOutcome::Refused, "locked"};
        },
        [] { return 1; }, reach);
    CHECK((refused.reason == "locked" && reach.take == 4));
    for (const char *wrong : {"", "79", "79,", "-1,2", "1,2,3"})
    {
        ask.value = wrong;
        CHECK(storm::mobile::AskReach(
                  ask, [](const std::string &) { return storm::mobile::ActionOutcome(); }, [] { return 1; }, reach)
                  .state == storm::mobile::ActionOutcome::Refused);
    }
}

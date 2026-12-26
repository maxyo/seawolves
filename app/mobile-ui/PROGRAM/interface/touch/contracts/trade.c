// SPDX-License-Identifier: GPL-3.0-only
// The trade screens' adapter (provides "adapter:trade"): two sides hold amounts of the same goods, and a deal moves an
// amount of a row between them, for money where the window has prices. `ui` is the screen's object its events hand
// over; a row is a position k in out.rows of State (the game's order). Every amount, sum and limit is the game's: the
// adapter offers it to the game's window and State says what the game answered; nothing of it is computed here.
//
// State(ui, out), once a build:
//   title ("" none); waits: the answer to a move is still coming, nothing more is asked of the game before it
//   rows.r<k>.{key, name, image.{kind, group, image}, own, other (amounts), ownText, otherText (as the game writes
//     them), can (a deal can be opened), reason (why not), selected, pack (the pieces a price and weight are for),
//     weight (one pack's or piece's, as written; "" none), buy, sell (a pack's prices; absent: not traded so),
//     buyText, sellText (as written), about (what the game's further columns say of it, "" nothing),
//     type.{word, tone, profit ("buy", "sell": the price that pays here, "" neither)} (absent: plain goods),
//     stray (absent: none): the game keeps the row in a tab it does not belong to}
//   deal (absent: none open).{row (k), edit (an amount can be set), confirm (it can be confirmed), reason, title, text,
//     amount (what the game's window holds now, as it clamped what was offered: > 0 taken, < 0 given), total (the
//     money it writes for it, 0 none), take, give (how much of theirs and ours the window lets go; absent: not asked,
//     Reach), more, less (why the amount goes no further up or down, "" nothing to say), weight (as written, "" none), note (what else it says of it, "" nothing), kind
//     (what kind of thing the window says it is, "" nothing), stats.s<k>.{value, image} (its figures there; absent: none)}
//   next (absent: none).{label, can, reason, icon}: the neighbouring window the game's button leads to (the ships)
//   money (deals have prices), weighs (deals have a weight), unit (what follows a weight, "" nothing), types (rows
//     may have a trade type)
//   sides.s<k>.{key, label, selected, can}: whose side (ships, characters); switch: a side can be chosen now
//   tabs.t<k>.{id, label, selected, can} (absent: the screen's own filters): the game's categories
//   figures.f<k>.{kind ("carry": what we carry, during a deal the game's figure after it; "place": the place's load;
//     "purse": our money), label ("" none), value (as written), currency (purse: the string key of what is paid, ""
//     money)}
//   foot ("" none), footOf (an icon id): a line the window writes under the list, about what the ship holds (how long its
//     provisions last)
//   question (absent: none open).{text, yes, no (the answers' captions)}: the game asks before the move asked for
//   buttons.b<k>.{label, can, reason, whole (it moves every good of the list), supplies (it sells
//     what the ship lives on too)}: the place's own; takeAll.{label ("" ours), can, reason} (absent: none)
//   best (absent: none).{label ("" ours), weight (what the plan of the most valuable fills, as the game counts it; ""
//     nothing fits), can, reason}
extern void TouchAdpTrade_State(aref ui, aref out);
// The moves; each takes as many of the game's frames as it needs while the screen waits (UiHold).
extern void TouchAdpTrade_Deal(aref ui, int row);                  // a deal opened on row k
extern void TouchAdpTrade_Reach(aref ui);                          // the open deal's take and give asked of the window
extern void TouchAdpTrade_Offer(aref ui, int amount);              // `amount` (< 0 given) offered to the open deal
extern void TouchAdpTrade_Commit(aref ui, int amount);             // `amount` moved (< 0 given), then the deal again
extern void TouchAdpTrade_Take(aref ui, int row);                  // all of their stack of row k taken
extern void TouchAdpTrade_Side(aref ui, int side);                 // another side (sides s<k>), the deal following
extern void TouchAdpTrade_Category(aref ui, int tab);              // tabs t<k>
extern void TouchAdpTrade_Press(aref ui, int button);              // buttons b<k>
extern void TouchAdpTrade_TakeAll(aref ui);
extern void TouchAdpTrade_TakeBest(aref ui); // the plan of `best` carried out
extern void TouchAdpTrade_Answer(aref ui, bool yes);               // the open question's answer
extern void TouchAdpTrade_Next(aref ui);                           // to the window next to this one (next)
extern void TouchAdpTrade_Leave(aref ui);

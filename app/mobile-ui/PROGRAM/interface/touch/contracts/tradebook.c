// SPDX-License-Identifier: GPL-3.0-only
// The trade book's adapter (provides "adapter:tradebook"): the places whose prices the hero has seen and the price
// list of one of them, as the game recorded it. `ui` is the screen's object its events hand over.
//
// State(ui, out), once a build:
//   title ("" none); sections.<id> (the hero sections the window opens from here, as in contracts/journal.c)
//   places.p<k>.{key, label, sub (where it lies, "" none), flag (our flag icon, "" none), day.{number, month, year}
//     (of its prices; absent: the game has none), shown (its prices are the list), can}
//   goods.g<k>.{label, image (absent: none).{kind, group, image, uv}, type.{word, tone, profit} (as in
//     contracts/trade.c), buy (what the hero pays), sell (what the hero is paid), stock (as the game writes them),
//     pack (the pieces a price is for)}
extern void TouchAdpTradebook_State(aref ui, aref out);
extern void TouchAdpTradebook_Choose(aref ui, int place);         // places p<k>: its prices shown
extern void TouchAdpTradebook_Section(aref ui, string section);   // another hero section (hero, ship, journal, …)
extern void TouchAdpTradebook_Leave(aref ui);

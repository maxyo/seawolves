// SPDX-License-Identifier: GPL-3.0-only
// The items screen's adapter (provides "adapter:items"): the things a person of the hero's company carries, what they
// wear in each slot and what the game's action does with one of them. `ui` is the screen's object its events hand
// over; a row is a position k in out.rows (the game's order), a slot a position in out.slots, a person a position in
// out.people; a screen finds each again by its id, which a change of the lists keeps. Whether an item can be put on,
// taken off or used, and what that does, is the game's.
//
// State(ui, out), once a build:
//   title; load (the weight carried as the game writes it, "" none); over (it is past the limit written there);
//   sections.<id> (the hero sections the window opens from here, as in contracts/journal.c)
//   people.p<k>.{key, label, meta (the slots' captions), image (picture, "" none)}; shown (k whose things the game
//     shows); waiting (the game is still to show the person picked, k picked: this build is a step)
//   tabs.t<n>.{id, label, icon (ours, "" none), selected, can} (none: the game has no categories)
//   slots.s<k>.{id, label, icon (ours of the slot), group (its items' group), place (of a group worn in two places,
//     which: "pistol", "musket"; "" the group's only), image (absent: empty), row (k of the row of what it holds, -1
//     none in the list), days ("" none: the days of force left), charge ("" none: what is left in it, as the game writes
//     it), ammo (absent: none; the picture of what a gun is loaded with), mark ("" none, "hidden": worn and not shown on
//     the person, "first": the weapon the person takes up first)}
//   rows.r<k>.{id (the game's item), label, image (picture), count, weight (as the game writes it), selected, group
//     ("" none), place (where the game wears it of its group's places, "" any), worn, quest}
//   detail (absent: none selected).{row, title, image, slot (the caption of its slot, "" none), worn, kind, told (the
//     game has described it: its action is the game's answer), text,
//     against (the name of the thing worn in its place, "" none), weight, weightAgainst (absent: nothing worn there),
//     term ("" none: the days of force), left ("" none: of them left),
//     figures.f<n>.{key (string key), value (number), to (absent: one number; the end of the range value starts),
//       unit (string key of the number with its unit, "" none), digits, better (1 more is better, -1 less, 0 neither), against, againstTo (absent: nothing worn to set it
//       against)},
//     stats.s<n>.{image (the game's picture of the figure), value (as the game's window writes it)} (the window's own
//       figures, where it shows them),
//     action.{label, can, reason, warn (it uses the item up)},
//     more.m<n>.{id, label, can, reason} (the window's other buttons for it),
//     turn (absent: none).{mark (the slot's it sets), key (string key of what a tap does: the hat hidden or shown, the other weapon taken up first),
//       node, can, reason},
//     discard.{can, reason} (absent: the window throws nothing away)}
//   discard (absent: the game's window of throwing the chosen item away is closed).{total (what may go), amount (what the
//     window holds now; the whole of a single one), field (it takes an amount), ok.{can, reason}}
//   exchange (absent: not offered).{label, can, reason}: things given to and taken from the person shown
//   map (absent: closed).{title, text, image}
extern void TouchAdpItems_State(aref ui, aref out);
extern void TouchAdpItems_Select(aref ui, int row);       // row k chosen: the game describes it
// out.detail of row k while the game has not described it: without what its window would write, its action not possible yet
extern void TouchAdpItems_Describe(aref ui, aref out, int row);
extern void TouchAdpItems_Act(aref ui);                   // the game's action on the chosen row
extern void TouchAdpItems_More(aref ui, string button);   // another button of out.detail.more
extern void TouchAdpItems_Turn(aref ui, string node);     // out.detail.turn changed over
extern void TouchAdpItems_Exchange(aref ui);              // the window's way to the exchange with the person shown
extern void TouchAdpItems_Discard(aref ui, int row);      // the game's window of throwing row k away opened
extern void TouchAdpItems_DiscardAmount(aref ui, int amount);
extern void TouchAdpItems_DiscardEnd(aref ui, bool thrown); // that window answered: thrown away, or closed
extern void TouchAdpItems_Tab(aref ui, int tab);          // the game's category n of out.tabs
extern void TouchAdpItems_Person(aref ui, int person);    // another person's things
extern void TouchAdpItems_CloseMap(aref ui);
extern void TouchAdpItems_Section(aref ui, string section); // another hero section (hero, ship, journal, …)
extern void TouchAdpItems_Leave(aref ui);

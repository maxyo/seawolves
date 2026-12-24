// SPDX-License-Identifier: GPL-3.0-only
// The colonies book's adapter (provides "adapter:colonies"): the colonies the hero knows and one of them shown, page by
// page (what the game writes of it, the hero's enterprise there, his ships left in its port, his bank accounts), as
// the game writes them. `ui` is the screen's object its events hand over.
//
// State(ui, out), once a build:
//   title ("" none); sections.<id> (the hero sections the window opens from here, as in contracts/journal.c)
//   empty: the game's words when it knows no colony ("" it knows some); counter: its line of the colonies known
//   colonies.c<k>.{key, label, flag (our flag icon, "" none), shown; business, ships, bank (the hero has an enterprise,
//     ships left in the port, a deposit or a loan there); row, column: where the adapter finds it}
//   colony.{label, sub (when the hero found it, "" none), facts.f<k>.{label, value}}
//   pages.{selected (k, -1 none), can (a page can be chosen), options.o<k>.{label, kind (about, business, ships, bank)}}
//   page.{notice (the game's words for a page with nothing on it, "" else), text ("" none), title, sub, counter (the
//     enterprise's name, when it was founded, how many the hero has; "" none), facts.f<k>.{label, value},
//     parts.{selected, options.o<k>.{label, can}} (its workshops, none: no options), partFacts (the chosen one's),
//     steps.s<k>.{key, label, value, left, right (each can)},
//     lists.l<k>.{kind (ships, deposits, loans), columns.c<n>.label, rows.r<k>.{key, cells.c<n>}}}
extern void TouchAdpColonies_State(aref ui, aref out);
extern void TouchAdpColonies_Choose(aref ui, int colony);              // colonies c<k>: shown
extern void TouchAdpColonies_Page(aref ui, int page);                  // pages o<k>: shown
extern void TouchAdpColonies_Part(aref ui, int part);                  // page.parts o<k>: shown
extern void TouchAdpColonies_Step(aref ui, string step, bool right);   // page.steps by key: one step either way
extern void TouchAdpColonies_Section(aref ui, string section);         // another hero section
extern void TouchAdpColonies_Leave(aref ui);

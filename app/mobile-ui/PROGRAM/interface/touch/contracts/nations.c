// SPDX-License-Identifier: GPL-3.0-only
// The nations screen's adapter (provides "adapter:nations"): how the nations stand with each other and with the hero,
// and the flag the hero's ship flies. `ui` is the screen's object its events hand over; a nation is a position k in
// out.nations (the game's order). Which flags may be flown and when is the game's: the adapter asks its window.
//
// State(ui, out), once a build:
//   title ("" none); sections.<id> (the hero sections the window opens from here, as in contracts/journal.c)
//   nations.n<k>.{key, label, icon (our flag icon of it, "" none: its image), image.{kind, group, image},
//     relations.r<j>.{self (j is k), kind ("ally", "neutral", "war"; "" another: its image), label, image},
//     flown (the flag the ship would raise now), flag (it can be asked for now), reason (why not)}
//   standing.s<n>.{nation (k), word (the game's), score (absent: none; the game's -100..100),
//     tone ("" neutral, "hostile", "good")}
//   people.p<k>.{label, word (the game's), bar (0..100)}: the hero's standing with others than the nations
//   apply (absent: none).{label, can, reason}: raising the chosen flag
//   help.{standing, flag}: the game has a help text of that part
//   said (why the game refused the last tap, told in this State only; "" nothing)
//   facts.f<k>.{title, bar (absent: none; how full the game's gauge is, 0..100), nations.n<j>.nation (absent: not a fact
//     of nations; the k of those it holds for), held (absent: always; whether the hero has the thing at all), brief (its
//     line, "" none), count (absent: none).{label, now, most}, text (to read in full, "" none)}: the window's further
//     figures (the squadron's power, who hunts the hero, the trade licence)
extern void TouchAdpNations_State(aref ui, aref out);
extern void TouchAdpNations_Pick(aref ui, int nation);              // the flag of nation k chosen
extern void TouchAdpNations_Raise(aref ui);                         // the chosen flag raised
extern void TouchAdpNations_Help(aref ui, string part, aref out);   // part "standing" or "flag": out.{title, text}
extern void TouchAdpNations_Section(aref ui, string section);       // another hero section (hero, ship, journal, …)
extern void TouchAdpNations_Leave(aref ui);

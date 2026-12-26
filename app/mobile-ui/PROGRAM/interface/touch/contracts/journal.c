// SPDX-License-Identifier: GPL-3.0-only
// The journal's adapter (provides "adapter:journal"): the hero's records in parts (tasks, completed ones, documents,
// property, statistics), each of the game's pages; a page lists entries with the text of the one open, or places with
// what lies in the one chosen, or tables. `ui` is the screen's object its events hand over.
//
// State(ui, out), once a build:
//   title; now (absent: the page does not tell it).{day, time ("" none)}: the game's date; sections.<id> (the hero sections the window opens from here: hero, ship, journal, tradebook, nations,
//     items; none: no header sections); part: the part of the page shown
//   moving: a page or an entry asked for is still on its way: what is shown is about to change
//   pages.p<k>.{id, part ("quests", "done", "docs", "assets", "stats"), label, selected, fresh (entries not yet read)}
//   entries (the page lists entries).e<k>.{key (the game's quest), label, day (its last record's date, "" none), order
//     (a whole number: the later record the greater, the followed entry above all; 0 without a date), fresh, tracked,
//     open}
//   text (absent: none open).{key, title, goal ("" none), track (absent: cannot be followed).{on, label},
//     records.r<k>.{date ("" none), text}, the newest first}
//   places (the page is of places).{rows.r<k>.{key, label, sub, image (absent: none), selected}, shown (absent: no
//     place).{label, sub, load (absent: none).{label, text, percent}, facts.f<k>.{label, value}}, goods (a table, absent:
//     none)}
//   tables.t<k>: {id, columns.c<n>.{label, share (its part of the width), lines (2: its cells have a line under the first), image (absent: none)}, rows.r<k>.cells.c<n>.
//     {text, sub ("" none), sign ("" or the trade kind "export", "import", "contraband_goods", "demand"),
//     image (absent: none)}}
//   facts.f<k>: lines of the page itself
//   next (absent: none).{label, can, reason, icon}: the neighbouring window the game's button leads to (the atlas)
// Opening an entry may take the game several frames (its text closed, another page looked at): the adapter awaits
// them, and the screen's view of before stays meanwhile.
extern void TouchAdpJournal_State(aref ui, aref out);
extern void TouchAdpJournal_Page(aref ui, string page);       // pages p<k>.id
extern void TouchAdpJournal_Open(aref ui, string key);        // entries e<k>.key
extern void TouchAdpJournal_Find(aref ui, string quest);      // in a build: the entry of the game's quest id
extern void TouchAdpJournal_Track(aref ui);                   // the open entry followed or no longer
extern void TouchAdpJournal_Place(aref ui, string key);       // places r<k>.key
extern void TouchAdpJournal_Section(aref ui, string section); // another hero section (hero, ship, …)
extern void TouchAdpJournal_Next(aref ui);                    // to the window next to this one (next)
extern void TouchAdpJournal_Leave(aref ui);

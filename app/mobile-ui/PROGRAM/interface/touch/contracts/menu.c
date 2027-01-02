// SPDX-License-Identifier: GPL-3.0-only
// The menus' adapter (provides "adapter:menu"): the pause menu over a game in progress, the sign of a
// quick save being written and the death screen. `ui` is the screen's object its events hand over.
//
// Pause(ui, out), once a build:
//   hero, place (the game in progress as the engine names it, "" unknown); year, month, day (its date, 0 unknown)
//   resume {label, can, reason}: the game's «continue»; can: the game resumes on the menu's cancel
//   buttons.<id> {label, can, reason} for id save, load, options, encyclopedia, exit, updates (absent: the game has none)
//   home: the exit is the game's own way to its main menu (1), or its way out of the program (0), after which the
//     application starts again at the main menu
//   quickLoad: the profile has a quick save (a quick save is offered where buttons.save can)
//   confirm (absent: no question open) {question, no (the game's caption of its "no", "" none), canNo}
extern void TouchAdpMenu_Pause(aref ui, aref out);
extern void TouchAdpMenu_Press(aref ui, string id); // a button of Pause by its id
extern void TouchAdpMenu_Resume(aref ui);
// What is going on while the game forbids saving: scene, boarding, fight; else episode (a tutorial, a quest's part).
extern string TouchAdpMenu_NoSave();
// Before the game's own quick save or quick load: both go on from the profile's newest quick save. The games keep its
// number only while they run, so after a start they would load, or write over, the first one.
extern void TouchAdpMenu_Quick(aref ui);
extern void TouchAdpMenu_Answer(aref ui, bool yes); // the open question
//
// Saving(ui, out): title (the game's caption, "" none), text (its line).
extern void TouchAdpMenu_Saving(aref ui, aref out);
//
// Over(ui, out): kind (sea, land, defeat: how the game ended; "" where the game's death window says it in its own
// words), text (those words, "" none), buttons.<id> {label} (the ways on the game's death window offers now, ids
// load, title; absent: the engine's death picture, whose choices are the screen's and which End ends), picture (the
// death window's picture; absent: none, or the engine draws the game's picture under the screen).
extern void TouchAdpMenu_Over(aref ui, aref out);
extern void TouchAdpMenu_End(aref ui);              // the game's own end of its death picture
extern void TouchAdpMenu_OverPress(aref ui, string id); // a button of Over by its id

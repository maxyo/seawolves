// SPDX-License-Identifier: GPL-3.0-only
// The reading windows' adapter (provides "adapter:reading"): a short window of the game over the running game that
// the player reads and answers: a signal, a question, a notice, an interlude, a page of text (a lesson, a message), a
// story with its choices, a bill with its ways to pay. `ui` is the screen's object its events hand over.
//
// State(ui, out), once a build:
//   title (the game's caption, "" none); lines.l<k> (the game's texts in its order, "" left out); paragraphs (1: each
//   line is a text of its own, 0: the lines run on as one text); parts.p<k>.{text, head} (the same texts by their
//   paragraphs, head: the game writes it as a heading); amount (the sum the
//   window is about, as written, "-" before what we pay, "" none); purse (our money, where the window writes it, "" none); picture (absent: none).{kind, group, image, uv}: the window's own picture
//   flags.f<k>.{icon} (the nations it is about, our flag icons); relation ("war", "alliance", "peace": between the two
//   flags, "" none)
//   roll.g<k>.{head ("" none), names.n<j>}: a roll of names (the game's makers) by its headings, in its order
//   facts.f<k>.{label, value}: the window's table of figures (a bill's lines), in its order
//   accept, decline (absent: the window has no such answer).{label, can, reason}: the game's answers
//   answers.a<k>.{label, can, reason}: the window's other answers, in its order (a story's choices, the ways to pay)
//   turn (absent: none).{back, next}: whether the window's ‹ › switch steps now through what it offers (a ship's
//   traits)
//   check (absent: none).{label, on, can, reason}: a switch the window offers beside its answers (show such lessons)
extern void TouchAdpReading_State(aref ui, aref out);
extern void TouchAdpReading_Accept(aref ui);
extern void TouchAdpReading_Decline(aref ui);
extern void TouchAdpReading_Check(aref ui, bool on);
extern void TouchAdpReading_Answer(aref ui, string key); // an entry of answers by its key a<k>
extern void TouchAdpReading_Turn(aref ui, int step);     // the switch one step: -1 back, 1 next
extern void TouchAdpReading_Leave(aref ui); // the game's own way out of a window without answers (its back)

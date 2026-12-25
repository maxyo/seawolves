// SPDX-License-Identifier: GPL-3.0-only
// The alchemy adapter (provides "adapter:alchemy"): the recipes the hero knows, and as many batches of one as the
// player sets, made of the hero's items. How many batches the items make, how long they take and the making itself
// are the game's. `ui` is the screen's object its events hand over.
//
// State(ui, out), once a build:
//   title ("" none); recipes.r<k>.{key, label, image, kind (a string key of the item's kind, "" none), selected, can}
//   recipe.{key, label, image, yield (what a batch makes), text (its description)} (absent: none shown)
//   parts.p<k>.{key, label, image, have (the hero's and the pot's), per (a batch takes), catalyst (not used up by a
//     batch), returns (the batch leaves one: nothing is needed)}
//   batches: how many batches the game can make of them
//   working (the game is making what was asked: nothing else can be), work (its words of it, "" none)
//   tools (absent: the game keeps none).{title, t<k>.{label, have}}: what the craft needs once, found or not
extern void TouchAdpAlchemy_State(aref ui, aref out);
extern void TouchAdpAlchemy_Choose(aref ui, int recipe); // recipes r<k>
// How many batches of that recipe the game can make of the hero's items now.
extern int TouchAdpAlchemy_Most(aref ui, string recipe);
extern int TouchAdpAlchemy_Minutes(aref ui, int batches); // the game's time to make that many, 0 none
// Makes that many batches of the shown recipe, at once or while State says working; false when the game makes none.
extern bool TouchAdpAlchemy_Make(aref ui, int batches);
extern void TouchAdpAlchemy_Leave(aref ui);

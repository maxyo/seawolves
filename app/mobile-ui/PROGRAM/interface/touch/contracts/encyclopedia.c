// SPDX-License-Identifier: GPL-3.0-only
// The game's encyclopedia (provides "adapter:encyclopedia"): sections, the articles of the one chosen or found by the
// words asked for, and the article read, short or in full.
//
// State(ui, out), once a build:
//   title; query (what is searched for, "" none); heading (the words over the articles)
//   sections.s<k>.{label, image (absent: none), selected (none while a query is asked)}
//   articles.a<k>.{label, selected}
//   article.{title, tags ("" none), image (absent: none), parts.p<k>.{text, head}}: what is read, or the
//     game's words that nothing is found
//   more.{label, can, reason} (absent: nothing to switch): the longer or the shorter text
extern void TouchAdpEncyclopedia_State(aref ui, aref out);
extern void TouchAdpEncyclopedia_Section(aref ui, int section); // sections s<k>
extern void TouchAdpEncyclopedia_Article(aref ui, int article); // articles a<k>
extern void TouchAdpEncyclopedia_Search(aref ui, string title); // the native editor over the field
extern void TouchAdpEncyclopedia_Clear(aref ui);                // the query given up
extern void TouchAdpEncyclopedia_More(aref ui);
extern void TouchAdpEncyclopedia_Leave(aref ui);

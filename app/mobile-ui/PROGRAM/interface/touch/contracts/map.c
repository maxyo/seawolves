// SPDX-License-Identifier: GPL-3.0-only
// The maps' adapter (provides "adapter:map"): a map of the game to look at, the game's markers on it, the maps the
// hero carries to choose from, and the colony the player pointed at. Where a point is and which colony it finds is
// the game's: the adapter hands it the point and shows what it answers. `ui` is the screen's object its events hand
// over. An image is {kind, group, image, uv}.
//
// State(ui, out), once a build:
//   title ("" none); empty ("" a map is shown; else the game's words why its window has none: an atlas without maps,
//     and nothing else below is given); map.{image, base, view ("x,y" and "x0,y0,x1,y1" in the map's own units)}
//   markers.m<k>.{image, id, x, y, w, h} (centre and size in the map's units); of a colony also label (the game's
//     name of it) and flag (our flag icon, "" none)
//   ship ("" none: the id of the marker that is the hero's ship)
//   supplies (absent: the game writes none over this map).{food, rum} (days of each)
//   maps.m<k>.{key (the game's map), label, selected, can} (absent: one map); mapsTitle
//   other ("" none): the game's words for showing the other map of the same waters (the usual, the admiral's)
//   colony (absent: none pointed at).{title, nation (our flag icon), sub, factsTitle, facts.f<k>.{k, v},
//     notes.n<k>.{text}, sections.s<k>.{title, page ("trade", "assistant"), goods.g<k>.{image, label, value (absent:
//     none)}, lines.l<k>.{text}}}
extern void TouchAdpMap_State(aref ui, aref out);
extern void TouchAdpMap_Point(aref ui, string at); // "x,y" in the map's units: the game shows what is there
extern void TouchAdpMap_Pick(aref ui, string id);  // markers' id: the game shows what is at that marker
extern void TouchAdpMap_Release(aref ui);          // the colony shown let go
extern void TouchAdpMap_Choose(aref ui, int map);  // maps m<k>
extern void TouchAdpMap_Other(aref ui);            // that other map shown
extern void TouchAdpMap_Leave(aref ui);

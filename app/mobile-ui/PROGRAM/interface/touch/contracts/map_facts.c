// SPDX-License-Identifier: GPL-3.0-only
// What the running game shows on its world map beside the engine's instruments (provides "adapter:map_facts", a part
// each game's set replaces): Read(island, out) with the engine's island of the map ship ("" the open sea):
// out.{area (the game's name of where the ship sails, "" it shows none), date and coordinates (the game's own lines,
// "" it leaves them to the engine), food, rum, medicine (days of each, -1: the engine's, or none), season (absent:
// none).{group, image}: the game's picture of the season}.
extern void TouchAdpMapFacts_Read(string island, aref out);

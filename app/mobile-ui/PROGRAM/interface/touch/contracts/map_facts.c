// SPDX-License-Identifier: GPL-3.0-only
// What the running game shows on its world map beside the engine's instruments (provides "adapter:map_facts", a part
// each game's set replaces): Read(island, out) with the engine's island of the map ship ("" the open sea):
// out.{area (the game's name of where the ship sails, "" it shows none), coordinates (the game's own line, "" it
// leaves them to the engine), medicine (days of medicine, -1 it shows none)}.
extern void TouchAdpMapFacts_Read(string island, aref out);

// SPDX-License-Identifier: GPL-3.0-only
// The ship's own lines as the running game's window writes them (provides "adapter:ship_figures"; its provider also
// binds the game's ship window, design/scripts.json), read by the ship adapter (lineages/legacy/ship.c) for contracts/ship.c: Read(ui, model, chr, out) fills out.ship, out.figures or
// out.written, out.crew, out.guns, out.quality, out.morale, out.training, out.traits, out.alerts and out.supplies of that contract for the captain `chr` the window shows.
extern void TouchAdpShipFigures_Read(aref ui, aref model, ref chr, aref out);
extern void TouchAdpShipFigures_Guns(aref ui, aref model); // the guns' window opened as the game opens it

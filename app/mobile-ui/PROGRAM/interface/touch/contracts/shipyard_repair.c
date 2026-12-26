// SPDX-License-Identifier: GPL-3.0-only
// The parts of the shipyard's repair window (provides "adapter:shipyard_repair"): how a game's window orders a part's
// repair and what it tells of the part. `model` is the open window's.
//   Parts(ui, model, parts): parts.p<k>.{key ("hull", "sails", "cannons"), label, whole (a part repaired whole or not
//     at all), amount (as the order leaves it, in percent; whole: 100 ordered, 0 not), percent, state (whole: what
//     the part is now, in percent, -1 the game has a word for it only, and that word, else ""), price (whole: what the game takes for it as ordered, "" not
//     ordered or the game tells the sum of all only), sound (whole: the part needs no repair)}
//   Order(model, part, amount): the part (one of Parts) ordered to `amount`
extern void TouchAdpShipyardRepair_Parts(aref ui, aref model, aref parts);
extern void TouchAdpShipyardRepair_Order(aref model, aref part, int amount);

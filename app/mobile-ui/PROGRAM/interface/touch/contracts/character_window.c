// SPDX-License-Identifier: GPL-3.0-only
// The parts of the running game's character window it draws its own way (provides "adapter:character_window"; its
// provider also binds the game's character windows, design/scripts.json), for the character adapter
// (lineages/legacy/character.c) and the shapes of contracts/character.c's out:
//   Card(ui, chr, out): out.card of the person chr shown, and out.traits where the game has them. Perks(ui, chr, out): out.perks (out.character, out.free and
//   out.groupShip already filled). Help(ui, table, id, chr, out): TouchAdpCharacter_Help's out for skill row `id`.
//   Loyalty(chr): an officer's loyalty in the word the game's own windows write.
//   Open(model): the game's perk window is open; Close(model): closed by its own way out, false where it offers none.
//   Learn(ui, perk): learning asked; Follow(ui, out): its next step, or a perk window left open closed (true: one was
//   sent; out.window filled), and out.learning, out.refused; Drop(): learning given up for another move.
extern string TouchAdpCharacterWindow_Loyalty(ref chr);
extern void TouchAdpCharacterWindow_Card(aref ui, ref chr, aref out);
extern void TouchAdpCharacterWindow_Perks(aref ui, ref chr, aref out);
extern void TouchAdpCharacterWindow_Help(aref ui, string table, string id, ref chr, aref out);
extern bool TouchAdpCharacterWindow_Open(aref model);
extern bool TouchAdpCharacterWindow_Close(aref model);
extern void TouchAdpCharacterWindow_Learn(aref ui, string perk);
extern bool TouchAdpCharacterWindow_Follow(aref ui, aref out);
extern void TouchAdpCharacterWindow_Drop();

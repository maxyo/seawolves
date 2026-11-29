// SPDX-License-Identifier: GPL-3.0-only
// The save records as the running game names them (provides "adapter:records"), read by the adapters of the menus and
// the save list: the engine lists records by file and profile and holds no game's naming of them.
//
// Quick(): the record the game's quick load takes, as "<profile>/<file>" (the identity of a row of the engine's record
//   lists); "" while the game has no profile.
// Title(row): a row of the engine's record lists (label: the file; context: profile and what the record's description
//   says) titled as the game's own save list titles it.
// Autosave(location): the description the game writes into a save of its own autosave made at that location.
extern string TouchAdpRecords_Quick();
extern string TouchAdpRecords_Title(aref row);
extern string TouchAdpRecords_Autosave(string location);

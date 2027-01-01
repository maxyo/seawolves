// SPDX-License-Identifier: GPL-3.0-only
// The save records as the running game names them (provides "adapter:records"), read by the adapters of the menus and
// the save list: the engine lists records by file and profile and holds no game's naming of them.
//
// QuickNumber(file): the number of the quick save the running profile's record `file` is (PlayerProfile.QuickSaveIndex
//   while it is the last one), -1 for any other record. Asked only while the game has a profile.
// Title(row): a row of the engine's record lists (label: the file; context: profile and what the record's description
//   says) titled as the game's own save list titles it.
// Autosave(location): the description the game writes into a save of its own autosave made at that location.
extern int TouchAdpRecords_QuickNumber(string file);
extern string TouchAdpRecords_Title(aref row);
extern string TouchAdpRecords_Autosave(string location);

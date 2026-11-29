// SPDX-License-Identifier: GPL-3.0-only
// The save records as this lineage's games name them, a part a game's set replaces: the record the game's quick load
// takes (interface.c MakeQuickLoad), a record's title in the game's own list (save_load: its file name) and the
// description of an autosave (GetSaveDataString of the location).

// The quick load's record as the save list's identity "<profile>/<file>"; "" without a profile.
string TouchAdpRecords_Quick()
{
	if (!CheckAttribute(&PlayerProfile, "name")) return "";
	int quickIndex = 1;
	if (CheckAttribute(&PlayerProfile, "QuickSaveIndex")) quickIndex = sti(PlayerProfile.QuickSaveIndex);
	return PlayerProfile.name + "/" + PlayerProfile.name + " QuickSave " + quickIndex;
}

// The title of a row of the engine's record lists (ANDROID_SAVE_LIST).
string TouchAdpRecords_Title(aref row)
{
	return row.label;
}

string TouchAdpRecords_Autosave(string location)
{
	return GetSaveDataString(location);
}

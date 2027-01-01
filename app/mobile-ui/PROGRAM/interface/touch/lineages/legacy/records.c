// SPDX-License-Identifier: GPL-3.0-only
// The save records as this lineage's games name them, a part a game's set replaces: the quick saves among them
// ("<profile> QuickSave <number>", interface.c QuickSaveContinue), a record's title in the game's own list (save_load: its file name) and the
// description of an autosave (GetSaveDataString of the location).

int TouchAdpRecords_QuickNumber(string file)
{
	string name = PlayerProfile.name + " QuickSave ";
	if (!TouchLib_StartsWith(file, name)) return -1;
	int number = sti(TouchLib_Cut(file, strlen(name), strlen(file)));
	if (name + number != file) return -1;
	return number;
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

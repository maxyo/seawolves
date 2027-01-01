// SPDX-License-Identifier: GPL-3.0-only
// Caribbean Legend's save records (replaces lineages/legacy/records.c): a quick save is the game's clamped name of its
// "QuickSave" text with the profile's quick index, 0 the first (interface.c QuickSaveContinue); its list titles a record by the
// label the record's description carries (the engine's row context `name`); an autosave's description is its
// GetSaveDataString of the location as an autosave.

int TouchAdpRecords_QuickNumber(string file)
{
	string name = XI_ConvertString("QuickSave");
	if (!TouchLib_StartsWith(file, name)) return -1;
	int number = 0;
	int digit = TouchLib_FindDigit(file, strlen(name), true);
	if (digit >= 0) number = sti(TouchLib_FigureOf(TouchLib_Cut(file, digit, strlen(file))));
	if (GetClampedSaveName(name, number) + ".quick" != file) return -1;
	return number;
}

// A record without a readable description (listed as unreadable) has no label: its file names it.
string TouchAdpRecords_Title(aref row)
{
	if (CheckAttribute(row, "context.name")) return row.context.name;
	return row.label;
}

string TouchAdpRecords_Autosave(string location)
{
	return GetSaveDataString(location, "auto");
}

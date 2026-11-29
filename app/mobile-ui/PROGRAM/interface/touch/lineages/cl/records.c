// SPDX-License-Identifier: GPL-3.0-only
// Caribbean Legend's save records (replaces lineages/legacy/records.c): its quick load takes the game's clamped name of
// its "QuickSave" text with the profile's quick index (interface.c MakeQuickLoad); its list titles a record by the
// label the record's description carries (the engine's row context `name`); an autosave's description is its
// GetSaveDataString of the location as an autosave.

string TouchAdpRecords_Quick()
{
	if (!CheckAttribute(&PlayerProfile, "name")) return "";
	int quickIndex = 1;
	if (CheckAttribute(&PlayerProfile, "QuickSaveIndex")) quickIndex = sti(PlayerProfile.QuickSaveIndex);
	return PlayerProfile.name + "/" + GetClampedSaveName(XI_ConvertString("QuickSave"), quickIndex) + ".quick";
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

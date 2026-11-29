// SPDX-License-Identifier: GPL-3.0-only
// The sweep's save describer for a game whose describer takes the save's label and its kind (a player's save).

string SceneSweep_SaveDescriber(string label)
{
	return GetSaveDataString(label, "manual");
}

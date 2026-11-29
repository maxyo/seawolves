// SPDX-License-Identifier: GPL-3.0-only
// The sweep's save describer for a game whose describer takes the save's label only.

string SceneSweep_SaveDescriber(string label)
{
	return GetSaveDataString(label);
}

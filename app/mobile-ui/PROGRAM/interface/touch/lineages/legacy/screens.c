// SPDX-License-Identifier: GPL-3.0-only
// The hero screens' F2 names of this lineage's games, a part a game's set replaces: the character card, the ship, the
// quest book and the items each have a window.

string TouchAdpScreens_Launcher(string screen)
{
	if (screen == "character") return "LaunchMainCharacter";
	if (screen == "ship") return "LaunchShipState";
	if (screen == "journal") return "LaunchQuestBook";
	if (screen == "items") return "LaunchItems";
	return "";
}

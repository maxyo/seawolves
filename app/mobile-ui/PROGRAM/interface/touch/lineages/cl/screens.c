// SPDX-License-Identifier: GPL-3.0-only
// Caribbean Legend's hero screens' F2 names (replaces lineages/legacy/screens.c): its hero shell is the inventory
// window, which shows the hero and the items (its character_all window is empty and nothing of the game opens it).

string TouchAdpScreens_Launcher(string screen)
{
	if (screen == "character" || screen == "items") return "LaunchInventory";
	if (screen == "ship") return "LaunchShipState";
	if (screen == "journal") return "LaunchQuestBook";
	return "";
}

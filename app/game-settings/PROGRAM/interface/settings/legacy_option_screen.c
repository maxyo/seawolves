// SPDX-License-Identifier: GPL-3.0-only
// The options screen of «Корсары: Каждому своё» with our settings (screens/legacy_option_screen.json), drawn as the
// game draws its own: its key table's tabs, its hint window, its grey of what cannot be changed.
#include "interface\settings\legacy_option_screen_rows.h"
#include "interface\settings\settings.c"

#event_handler("ScreenExtended", "GameSettings_OnScreen");
void GameSettings_OnScreen()
{
	string description = GetEventData();
	if (description == "screens/legacy_option_screen.json") GameSettings_Open();
}

#event_handler("eventBtnAction", "GameSettings_OnButton");
void GameSettings_OnButton()
{
	int action = GetEventData();
	string node = GetEventData();
	if (node == "BTN_OK" && (action == ACTION_ACTIVATE || action == ACTION_MOUSECLICK)) GameSettings_Keep();
}

void GameSettings_ShowTab(string tab, bool open)
{
	string picture = "TabDeSelected";
	int colour = argb(255, 196, 196, 196);
	if (open)
	{
		picture = "TabSelected";
		colour = argb(255, 255, 255, 255);
	}
	SetNewGroupPicture(tab, "TABS", picture);
	SendMessage(&GameInterface, "lslll", MSG_INTERFACE_MSG_TO_NODE, tab + "_TEXT", 8, 0, colour);
}

void GameSettings_PaintRow(aref row, string text, bool open)
{
	if (row.kind != "slider") return;
	string node = GetAttributeName(row);
	int colour = argb(255, 255, 255, 255);
	if (!open) colour = argb(255, 128, 128, 128);
	SetSelectable(node, open);
	SetFormatedText(node + "_VALUE", text);
	SendMessage(&GameInterface, "lslll", MSG_INTERFACE_MSG_TO_NODE, node + "_LABEL", 8, 0, colour);
	SendMessage(&GameInterface, "lslll", MSG_INTERFACE_MSG_TO_NODE, node + "_VALUE", 8, 0, colour);
}

void GameSettings_ShowHint(string label, string hint, string reason, string note)
{
	int white = argb(255, 255, 255, 255);
	int red = argb(255, 255, 192, 192);
	CreateTooltip("#" + label, hint, white, reason, red, note, red, "", white, "none", "none", "none", 64, 64);
}

void GameSettings_HideHint()
{
	CloseTooltip();
}

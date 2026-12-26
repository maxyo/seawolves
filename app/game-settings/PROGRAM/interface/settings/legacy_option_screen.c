// SPDX-License-Identifier: GPL-3.0-only
// The options screen of «Корсары: Каждому своё» with our settings (screens/legacy_option_screen.json), drawn as the
// game draws its own: its key table's tabs, its hint window, its grey of what cannot be changed.
#include "interface\settings\legacy_option_screen_rows.h"
#include "interface\settings\settings.c"

#event_handler("ScreenExtended", "GameSettings_OnScreen");
void GameSettings_OnScreen()
{
	string description = GetEventData();
	if (description != "screens/legacy_option_screen.json") return;
	GameSettings_Open();
	GameSettings_ShowPage(1);
	PostEventNoTimeScale("GameSettingsSettle", 1); // after the game's own preparations
}

// The game closes these in a window, where its engine could not draw them; this one draws them in the picture itself.
#event_handler("GameSettingsSettle", "GameSettings_OnSettle");
void GameSettings_OnSettle()
{
	SetSelectable("GAMMA_SLIDE", true);
	SetSelectable("BRIGHT_SLIDE", true);
	SetSelectable("CONTRAST_SLIDE", true);
}

// Their hints without the game's «only on the full screen».
#event_handler("ShowInfo", "GameSettings_OnShowInfo");
void GameSettings_OnShowInfo()
{
	if (!CheckAttribute(&GameSettings_Screen, "rows")) return;
	switch (GetCurrentNode())
	{
		case "GAMMA_SLIDE": PostEventNoTimeScale("GameSettingsHint", 1, "sss", "GAMMA_SLIDE", "gamma", "gamma_descr"); break;
		case "BRIGHT_SLIDE": PostEventNoTimeScale("GameSettingsHint", 1, "sss", "BRIGHT_SLIDE", "Brightness", "brightness_descr"); break;
		case "CONTRAST_SLIDE": PostEventNoTimeScale("GameSettingsHint", 1, "sss", "CONTRAST_SLIDE", "Contrast", "Contrast_descr"); break;
	}
}

#event_handler("GameSettingsHint", "GameSettings_OnHint");
void GameSettings_OnHint()
{
	string node = GetEventData();
	string label = GetEventData();
	string hint = GetEventData();
	CloseTooltip();
	GameSettings_ShowHint(node, XI_ConvertString(label), XI_ConvertString(hint), "", "");
}

// .pages.p<n>: the pages behind the tabs; .page: the open one.
void GameSettings_ShowPage(int page)
{
	GameSettings_Screen.page = page;
	aref pages, nodes;
	makearef(pages, GameSettings_Screen.pages);
	for (int p = 0; p < GetAttributesNum(pages); p++)
	{
		aref at = GetAttributeN(pages, p);
		makearef(nodes, at.nodes);
		for (int n = 0; n < GetAttributesNum(nodes); n++) SetNodeUsing(GetAttributeName(GetAttributeN(nodes, n)), p + 1 == page);
		GameSettings_ShowTab(at.tab, p + 1 == page);
	}
}

// A tab was clicked, left and right go to the tab beside it, and from another node the keys come to the open one's.
#event_handler("GameSettingsTab", "GameSettings_OnTab");
void GameSettings_OnTab()
{
	int action = GetEventData();
	string node = GetEventData();
	aref pages;
	makearef(pages, GameSettings_Screen.pages);
	int count = GetAttributesNum(pages);
	int page = sti(GameSettings_Screen.page);
	for (int p = 1; p <= count; p++)
	{
		string at = "p" + p;
		if (GameSettings_Screen.pages.(at).tab != node) continue;
		page = p;
		if (action == ACTION_LEFTSTEP) page = p - 1;
		if (action == ACTION_RIGHTSTEP) page = p + 1;
		if (page < 1 || page > count) return;
	}
	if (page != sti(GameSettings_Screen.page)) GameSettings_ShowPage(page);
	string open = "p" + page;
	SetCurrentNode(GameSettings_Screen.pages.(open).tab);
}

// The way up from below the pages: the last row of the open one.
#event_handler("GameSettingsLast", "GameSettings_OnLast");
void GameSettings_OnLast()
{
	string open = "p" + GameSettings_Screen.page;
	SetCurrentNode(GameSettings_Screen.pages.(open).last);
}

#event_handler("eventBtnAction", "GameSettings_OnButton");
void GameSettings_OnButton()
{
	int action = GetEventData();
	string node = GetEventData();
	if (node == "BTN_OK" && (action == ACTION_ACTIVATE || action == ACTION_MOUSECLICK)) GameSettings_Keep("");
}

// The screen is left without «Ok».
#event_handler("exitCancel", "GameSettings_OnCancel");
#event_handler("InterfaceBreak", "GameSettings_OnCancel");
void GameSettings_OnCancel()
{
	if (CheckAttribute(&GameSettings_Screen, "rows")) GameSettings_Restore("");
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

void GameSettings_ShowHint(string node, string label, string hint, string reason, string note)
{
	int white = argb(255, 255, 255, 255);
	int red = argb(255, 255, 192, 192);
	CreateTooltip("#" + label, hint, white, reason, red, note, red, "", white, "none", "none", "none", 64, 64);
}

void GameSettings_HideHint()
{
	CloseTooltip();
}

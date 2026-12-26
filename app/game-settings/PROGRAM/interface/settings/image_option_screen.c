// SPDX-License-Identifier: GPL-3.0-only
// The options screen of «Caribbean Legend» with our settings (screens/image_option_screen.json): rows of ours on its
// graphics and sound pages, and on its image page, where the button «More» turns both panels over to a second set.
// The game takes and gives back its own rows there with «Apply» and «Cancel»; ours follow. It comes with the game's
// option_screen.c and uses that script's functions and state.
#include "interface\settings\image_option_screen_rows.h"
#include "interface\settings\settings.c"

bool GameSettings_More = false; // the image page shows the second set

#event_handler("ScreenExtended", "GameSettings_OnScreen");
void GameSettings_OnScreen()
{
	string description = GetEventData();
	if (description != "screens/image_option_screen.json") return;
	GameSettings_Open();
	GameSettings_Later();
}

// The screen has our rows: a changed layout of it has none, though this script comes with the game's.
bool GameSettings_Here()
{
	return CheckAttribute(&GameSettings_Screen, "rows");
}

// The game's handlers of an event come after ours, and paint its rows as it knows them.
void GameSettings_Later()
{
	PostEventNoTimeScale("GameSettingsSettle", 1);
}

#event_handler("GameSettingsSettle", "GameSettings_OnSettle");
void GameSettings_OnSettle()
{
	if (!GameSettings_Here()) return;
	bool editing = bGraphicsPreview && !bGraphicsCompare;
	if (!bGraphicsPreview) GameSettings_More = false;
	SetNodeUsing("GS_MORE_BUTTON", editing);
	SetNodeUsing("GS_MORE_BUTTON_SHADOW", editing);
	XI_WindowShow("GS_MORE_WINDOW", editing && GameSettings_More);
	XI_WindowDisable("GS_MORE_WINDOW", !(editing && GameSettings_More));
	GameSettings_Read();
	if (editing)
	{
		GameSettings_ShowGameWindow("SCREEN_WINDOW");
		GameSettings_ShowGameWindow("QUALITY_WINDOW");
		GameSettings_ShowGameWindow("EFFECTS_WINDOW");
		string turn = "settings.word.tab_more";
		if (GameSettings_More) turn = "settings.word.main_rows";
		Button_SetText("GS_MORE_BUTTON", turn);
		GameSettings_TellGame();
		if (!GameSettings_More) RefreshAAValueControl();
	}
	GameSettings_Refresh();
	GameSettings_PaintIdle();
}

void GameSettings_ShowGameWindow(string window)
{
	XI_WindowShow(window, !GameSettings_More);
	XI_WindowDisable(window, GameSettings_More);
}

// The game's own state of the row whose setting we keep: it compares, takes back and saves that.
void GameSettings_TellGame()
{
	int level = sti(GameSettings_Value("anti_aliasing"));
	iSSAA = -1;
	iDLSS = -1;
	iFSR = -1;
	iFXAA = -1;
	iAntialiasing = 0;
	if (level == 1)
	{
		iFXAA = 0;
		iAntialiasing = 1;
	}
	if (level > 1) iAntialiasing = 3;
	InterfaceStates.SSAA = iSSAA;
	InterfaceStates.DLSS = iDLSS;
	InterfaceStates.FSR = iFSR;
	InterfaceStates.FXAA = iFXAA;
	InterfaceStates.Antialiasing = iAntialiasing;
	InterfaceStates.TAA = level > 1;
	UpdateGraphicsCompareAvailability();
}

#event_handler("GameSettingsMore", "GameSettings_OnMore");
void GameSettings_OnMore()
{
	GameSettings_More = !GameSettings_More;
	CloseTooltipNew();
	GameSettings_OnSettle();
}

// The keys' way from the buttons under the panels to the rows, up to the last of them and down to the first.
#event_handler("GameSettingsUp", "GameSettings_OnUp");
void GameSettings_OnUp()
{
	GameSettings_Focus("last", "SIMPLIFIED_LIGHTING_CHECKBOX_FRAME");
}

#event_handler("GameSettingsDown", "GameSettings_OnDown");
void GameSettings_OnDown()
{
	GameSettings_Focus("first", "WARMTH_SLIDE_FRAME");
}

#event_handler("GraphicsCompareFocusUp", "GameSettings_OnCompareUp");
void GameSettings_OnCompareUp()
{
	if (GameSettings_Here() && !bGraphicsCompare) PostEventNoTimeScale("GameSettingsUp", 1);
}

#event_handler("GraphicsCompareFocusDown", "GameSettings_OnCompareDown");
void GameSettings_OnCompareDown()
{
	if (GameSettings_Here() && !bGraphicsCompare) PostEventNoTimeScale("GameSettingsDown", 1);
}

void GameSettings_Focus(string end, string own)
{
	string node = own;
	if (end == "last") node = GameSettings_Screen.ends.image.last;
	if (GameSettings_More)
	{
		if (end == "last") node = GameSettings_Screen.ends.more_right.last;
		else node = GameSettings_Screen.ends.more_left.first;
	}
	SetCurrentNode(node);
}

#event_handler("eventBtnAction", "GameSettings_OnButton");
void GameSettings_OnButton()
{
	int action = GetEventData();
	string node = GetEventData();
	if (!GameSettings_Here() || (action != ACTION_ACTIVATE && action != ACTION_MOUSECLICK)) return;
	switch (node)
	{
		case "BTN_IMAGE_SETTINGS": GameSettings_TellGame(); break;
		case "BTN_GRAPHICS_APPLY": GameSettings_Keep("image"); break;
		case "BTN_GRAPHICS_CANCEL": GameSettings_Restore("image"); break;
		case "BTN_GRAPHICS_DEFAULT": GameSettings_Reset("image"); break;
		case "BTN_SETTINGS_DEFAULT": if (!bControlsWin) GameSettings_Reset(""); break;
		case "BTN_OK": return; break; // it may ask first: GameSettings_OnAccepted
	}
	GameSettings_Later();
}

// The game has saved its options and closes the screen.
#event_handler("eventChangeOption", "GameSettings_OnAccepted");
void GameSettings_OnAccepted()
{
	if (GameSettings_Here()) GameSettings_Keep("");
}

// Escape, which the game acts on a moment later: from the comparison back to the rows, from the image page as its
// «Cancel», else off the screen.
#event_handler("OptionScreenCancelExit", "GameSettings_OnCancel");
void GameSettings_OnCancel()
{
	if (!GameSettings_Here() || !bCancelExitPending) return;
	if (!bCancelExitFromCompare)
	{
		if (bCancelExitFromGraphics) GameSettings_Restore("image");
		else GameSettings_Restore("");
	}
	if (bCancelExitFromCompare || bCancelExitFromGraphics) GameSettings_Later();
}

// The game's rows change by their arrows and boxes; ours and the greys go by them.
#event_handler("SelectorValueChanged", "GameSettings_OnGameRow");
#event_handler("CheckButtonChange", "GameSettings_OnGameRow");
void GameSettings_OnGameRow()
{
	if (GameSettings_Here() && bGraphicsPreview) GameSettings_Later();
}

void GameSettings_Colour(aref row, int colour)
{
	if (CheckAttribute(row, "strings")) StringCollection_ChangeColor(row.strings, sti(row.line), colour);
	if (CheckAttribute(row, "text")) Text_SetColor(row.text, colour);
	if (CheckAttribute(row, "nodes.label")) SetColorToFormatedText(row.nodes.label, 0, colour);
}

// The game's rows that this engine has nothing behind: grey, without a value to choose.
void GameSettings_PaintIdle()
{
	aref rows, hidden;
	makearef(rows, GameSettings_Screen.idle);
	for (int i = 0; i < GetAttributesNum(rows); i++)
	{
		aref row = GetAttributeN(rows, i);
		GameSettings_Colour(row, argb(128, 255, 255, 255));
		if (CheckAttribute(row, "strings")) StringCollection_SetText(row.strings, sti(row.line), row.label);
		if (CheckAttribute(row, "box")) CheckButton_SetDisable(row.box, 1, true);
		makearef(hidden, row.hide);
		for (int n = 0; n < GetAttributesNum(hidden); n++) SetNodeUsing(GetAttributeName(GetAttributeN(hidden, n)), false);
	}
}

void GameSettings_PaintRow(aref row, string text, bool open)
{
	if (row.kind == "check") return;
	SetFormatedText(row.nodes.value, text);
	int colour = argb(255, 255, 255, 255);
	if (!open) colour = argb(128, 255, 255, 255);
	GameSettings_Colour(row, colour);
	if (!CheckAttribute(row, "needs")) return;
	// closed, it has no value to choose; the rows that close are all of the second set
	open = open && GameSettings_More && bGraphicsPreview && !bGraphicsCompare;
	SetNodeUsing(row.nodes.left, open);
	SetNodeUsing(row.nodes.right, open);
	SetNodeUsing(row.nodes.value, open);
}

#event_handler("ShowInfo", "GameSettings_OnShowInfo");
#event_handler("ShowInfoWindow", "GameSettings_OnShowInfo");
void GameSettings_OnShowInfo()
{
	string node = GetEventData();
	if (!GameSettings_Here()) return;
	if (GameSettings_RowOf(node) == "" && !CheckAttribute(&GameSettings_Screen, "idle." + node)) return;
	PostEventNoTimeScale("GameSettingsHint", 1, "s", node); // over the empty one the game makes
}

#event_handler("GameSettingsHint", "GameSettings_OnHint");
void GameSettings_OnHint()
{
	string node = GetEventData();
	if (!GameSettings_Here()) return;
	CloseTooltipNew();
	if (GameSettings_RowOf(node) != "")
	{
		GameSettings_Info(node);
		return;
	}
	aref row;
	makearef(row, GameSettings_Screen.idle.(node));
	string hint = "";
	if (CheckAttribute(row, "hint")) hint = XI_ConvertString(row.hint);
	GameSettings_ShowHint(node, XI_ConvertString(row.label), hint, XI_ConvertString("settings.word.idle"), "");
}

void GameSettings_ShowHint(string node, string label, string hint, string reason, string note)
{
	CreateTooltipNew(node, label, hint, reason, note, "", "-1", "", "", 128, 128, false, false);
}

void GameSettings_HideHint()
{
	CloseTooltipNew();
}

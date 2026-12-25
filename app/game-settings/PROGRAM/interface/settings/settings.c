// SPDX-License-Identifier: GPL-3.0-only
// Our settings as rows of a game's own options screen: what the rows show, what a change does, what «Отмена» takes
// back. A screen's script includes this file and its generated rows (GameSettings_Rows) and defines how its game
// draws them: GameSettings_PaintRow, GameSettings_ShowHint, GameSettings_HideHint.

native int Graphics_SetOption(string name, int value);
native void Graphics_ListOptions(ref list);
#libriary "GraphicsOptionsScriptLib"
native void EngineIni_ListSettings(ref list);
native int EngineIni_SetSetting(string name, string value);
#libriary "EngineIniScriptLib"

object GameSettings_Screen; // .rows.<row>, .of.<node> (its row) and more of one screen: the generated description
object GameSettings_List;   // the engine's settings as they are now
object GameSettings_Before; // .<setting>: what a setting changed on this screen was kept as

void GameSettings_Open()
{
	DeleteAttribute(&GameSettings_Screen, "");
	DeleteAttribute(&GameSettings_Before, "");
	GameSettings_Rows(&GameSettings_Screen);
	GameSettings_Read();
	aref rows;
	makearef(rows, GameSettings_Screen.rows);
	for (int i = 0; i < GetAttributesNum(rows); i++)
	{
		aref row = GetAttributeN(rows, i);
		if (row.kind == "slider")
			SendMessage(&GameInterface, "lsll", MSG_INTERFACE_MSG_TO_NODE, GetAttributeName(row), 1, GameSettings_Steps(row));
	}
	GameSettings_Refresh();
}

void GameSettings_Read()
{
	Graphics_ListOptions(&GameSettings_List);
	EngineIni_ListSettings(&GameSettings_List);
}

// What the setting is: a live one what runs, one taken at the next start what is kept for it.
string GameSettings_Value(string setting)
{
	if (sti(GameSettings_List.(setting).start) || !CheckAttribute(&GameSettings_List, setting + ".value"))
		return GameSettings_List.(setting).kept;
	return GameSettings_List.(setting).value;
}

// The row's values in the order it shows them: the words' order, else the engine's choices, else a range in steps.
int GameSettings_Count(aref row)
{
	string setting = row.setting;
	aref values;
	if (CheckAttribute(row, "values"))
	{
		makearef(values, row.values);
		return GetAttributesNum(values);
	}
	if (CheckAttribute(&GameSettings_List, setting + ".choices"))
	{
		makearef(values, GameSettings_List.(setting).choices);
		return GetAttributesNum(values);
	}
	return (sti(GameSettings_List.(setting).max) - sti(GameSettings_List.(setting).min)) / sti(row.step) + 1;
}

string GameSettings_ValueAt(aref row, int n)
{
	string setting = row.setting;
	string entry = "v" + n;
	if (CheckAttribute(row, "values")) return row.values.(entry);
	if (CheckAttribute(&GameSettings_List, setting + ".choices")) return GameSettings_List.(setting).choices.(entry);
	return "" + (sti(GameSettings_List.(setting).min) + n * sti(row.step));
}

// The place of `value` in the row; of a number between two steps, the lower one's.
int GameSettings_Index(aref row, string value)
{
	int count = GameSettings_Count(row);
	bool range = CheckAttribute(&GameSettings_List, row.setting + ".min");
	int place = 0;
	for (int n = 0; n < count; n++)
	{
		if (GameSettings_ValueAt(row, n) == value) return n;
		if (range && sti(GameSettings_ValueAt(row, n)) < sti(value)) place = n;
	}
	return place;
}

// A slider has two steps at the least: one of two values goes from end to end, one of a single value stays.
int GameSettings_Steps(aref row)
{
	int steps = GameSettings_Count(row) - 1;
	if (steps < 2) return 2;
	return steps;
}

int GameSettings_StepOf(aref row, int index)
{
	if (GameSettings_Count(row) == 2) return index * 2;
	return index;
}

// Whether this computer draws the setting's value.
bool GameSettings_Allowed(string setting, string value)
{
	if (!CheckAttribute(&GameSettings_List, setting + ".choices")) return true;
	aref choices;
	makearef(choices, GameSettings_List.(setting).choices);
	for (int n = 0; n < GetAttributesNum(choices); n++)
	{
		aref choice = GetAttributeN(choices, n);
		if (GetAttributeValue(choice) == value && CheckAttribute(choice, "allowed")) return sti(choice.allowed);
	}
	return true;
}

// The name of the string that says why the row cannot be changed, "" when it can.
string GameSettings_Reason(aref row)
{
	string setting = row.setting;
	if (row.kind == "check" && !GameSettings_Allowed(setting, "1")) return row.unavailable;
	if (CheckAttribute(row, "needs") && GameSettings_Value(row.needs) == row.needsNot) return row.needsText;
	return "";
}

// The value in words where the row has one for it, or with its unit.
string GameSettings_Text(aref row, string value)
{
	string word = "words.v" + value;
	if (CheckAttribute(row, word)) return XI_ConvertString(row.(word));
	return value + row.unit;
}

void GameSettings_Refresh()
{
	aref rows;
	makearef(rows, GameSettings_Screen.rows);
	for (int i = 0; i < GetAttributesNum(rows); i++)
	{
		aref row = GetAttributeN(rows, i);
		string node = GetAttributeName(row);
		string value = GameSettings_Value(row.setting);
		bool open = GameSettings_Reason(row) == "";
		switch (row.kind)
		{
			case "slider":
				SendMessage(&GameInterface, "lsll", MSG_INTERFACE_MSG_TO_NODE, node, 2, GameSettings_StepOf(row, GameSettings_Index(row, value)));
			break;
			case "check":
				SendMessage(&GameInterface, "lslll", MSG_INTERFACE_MSG_TO_NODE, node, 2, 1, value == "1");
				SendMessage(&GameInterface, "lslll", MSG_INTERFACE_MSG_TO_NODE, node, 5, 1, !open);
			break;
			case "radio":
				SendMessage(&GameInterface, "lslll", MSG_INTERFACE_MSG_TO_NODE, node, 2, GameSettings_Index(row, value) + 1, true);
				for (int n = 0; n < GameSettings_Count(row); n++)
					SendMessage(&GameInterface, "lslll", MSG_INTERFACE_MSG_TO_NODE, node, 5, n + 1, !open || !GameSettings_Allowed(row.setting, GameSettings_ValueAt(row, n)));
			break;
		}
		GameSettings_PaintRow(row, GameSettings_Text(row, value), open);
	}
}

// Keeps `value`; false when the engine refused it (it says why in the log).
bool GameSettings_Set(string setting, string value)
{
	if (CheckAttribute(&GameSettings_List, setting + ".engine_ini")) return EngineIni_SetSetting(setting, value);
	return Graphics_SetOption(setting, sti(value));
}

// Sets the value and remembers what it was before.
void GameSettings_Change(string setting, string value)
{
	if (!CheckAttribute(&GameSettings_Before, setting)) GameSettings_Before.(setting) = GameSettings_List.(setting).kept;
	GameSettings_Set(setting, value);
}

// The player's choice in a row. The rows are drawn anew whatever came of it: one depends on another, and a refused
// value goes back to what is.
void GameSettings_Take(aref row, int index)
{
	string setting = row.setting;
	string value = GameSettings_ValueAt(row, index);
	if (GameSettings_Reason(row) == "" && GameSettings_Allowed(setting, value))
	{
		GameSettings_Change(setting, value);
		GameSettings_Read();
	}
	GameSettings_Refresh();
}

bool GameSettings_IsRow(string node)
{
	return CheckAttribute(&GameSettings_Screen, "rows." + node);
}

// The row a node belongs to, "" for none of ours.
string GameSettings_RowOf(string node)
{
	if (GameSettings_IsRow(node)) return node;
	if (CheckAttribute(&GameSettings_Screen, "of." + node)) return GameSettings_Screen.of.(node);
	return "";
}

// The rows of a page, "" for all, go to their defaults.
void GameSettings_Reset(string page)
{
	aref rows;
	makearef(rows, GameSettings_Screen.rows);
	for (int i = 0; i < GetAttributesNum(rows); i++)
	{
		aref row = GetAttributeN(rows, i);
		string setting = row.setting;
		if (page != "" && row.page != page) continue;
		if (!CheckAttribute(&GameSettings_List, setting + ".default")) continue;
		if (GameSettings_List.(setting).default == GameSettings_List.(setting).kept) continue;
		GameSettings_Change(setting, GameSettings_List.(setting).default);
	}
	GameSettings_Read();
	GameSettings_Refresh();
}

#event_handler("eSlideChange", "GameSettings_OnSlide");
void GameSettings_OnSlide()
{
	string node = GetEventData();
	int step = GetEventData();
	if (!GameSettings_IsRow(node)) return;
	aref row;
	makearef(row, GameSettings_Screen.rows.(node));
	int now = GameSettings_Index(row, GameSettings_Value(row.setting));
	int shown = GameSettings_StepOf(row, now);
	if (step == shown) return;
	int count = GameSettings_Count(row);
	int next = step;
	if (count < 3)
	{
		next = 0;
		if (step > shown) next = count - 1;
	}
	if (next == now) GameSettings_Refresh();
	else GameSettings_Take(row, next);
}

#event_handler("CheckButtonChange", "GameSettings_OnCheck");
void GameSettings_OnCheck()
{
	string node = GetEventData();
	int button = GetEventData();
	int state = GetEventData();
	if (!GameSettings_IsRow(node)) return;
	aref row;
	makearef(row, GameSettings_Screen.rows.(node));
	string value = GameSettings_Value(row.setting);
	if (row.kind == "check")
	{
		if (state != sti(value)) GameSettings_Take(row, state);
		return;
	}
	if (state && GameSettings_Index(row, value) != button - 1) GameSettings_Take(row, button - 1);
}

// A step in a row that is no slider. Enter turns a check box over; left and right, or an arrow of the row, go along
// the values that can be chosen.
#event_handler("GameSettingsStep", "GameSettings_OnStep");
void GameSettings_OnStep()
{
	int action = GetEventData();
	string node = GetEventData();
	aref row;
	string name = GameSettings_RowOf(node);
	makearef(row, GameSettings_Screen.rows.(name));
	int index = GameSettings_Index(row, GameSettings_Value(row.setting));
	if (row.kind == "check")
	{
		GameSettings_Take(row, 1 - index);
		return;
	}
	int way = 1;
	if (action == ACTION_LEFTSTEP || (CheckAttribute(row, "nodes.left") && row.nodes.left == node)) way = -1;
	index += way;
	while (index >= 0 && index < GameSettings_Count(row))
	{
		if (GameSettings_Allowed(row.setting, GameSettings_ValueAt(row, index)))
		{
			GameSettings_Take(row, index);
			return;
		}
		index += way;
	}
}

#event_handler("GameSettingsInfo", "GameSettings_OnInfo");
void GameSettings_OnInfo()
{
	int action = GetEventData();
	string node = GetEventData();
	GameSettings_Info(node); // the slider's, or a right click beside it from the row behind it
}

// The hint of the row that has the node.
void GameSettings_Info(string node)
{
	aref row;
	string name = GameSettings_RowOf(node);
	makearef(row, GameSettings_Screen.rows.(name));
	string setting = row.setting;
	string note = "";
	if (sti(GameSettings_List.(setting).start)) note = XI_ConvertString("settings.word.restart");
	string reason = GameSettings_Reason(row);
	bool choice = row.kind == "radio" || row.kind == "list";
	for (int n = 0; reason == "" && choice && n < GameSettings_Count(row); n++)
		if (!GameSettings_Allowed(setting, GameSettings_ValueAt(row, n))) reason = row.unavailable;
	if (reason != "") reason = XI_ConvertString(reason);
	GameSettings_Screen.hint = "1";
	GameSettings_ShowHint(node, XI_ConvertString(row.label), XI_ConvertString(row.hint), reason, note);
}

#event_handler("MouseRClickUP", "GameSettings_OnInfoEnd");
void GameSettings_OnInfoEnd()
{
	if (!CheckAttribute(&GameSettings_Screen, "hint")) return;
	DeleteAttribute(&GameSettings_Screen, "hint");
	GameSettings_HideHint();
}

// What was changed on the page, "" for all, stays.
void GameSettings_Keep(string page)
{
	GameSettings_Settle(page, false);
}

// What was changed on the page, "" for all, is taken back.
void GameSettings_Restore(string page)
{
	GameSettings_Settle(page, true);
	GameSettings_Read();
}

void GameSettings_Settle(string page, bool back)
{
	aref rows;
	makearef(rows, GameSettings_Screen.rows);
	for (int i = 0; i < GetAttributesNum(rows); i++)
	{
		aref row = GetAttributeN(rows, i);
		string setting = row.setting;
		if (!CheckAttribute(&GameSettings_Before, setting) || (page != "" && row.page != page)) continue;
		if (back) GameSettings_Set(setting, GameSettings_Before.(setting));
		DeleteAttribute(&GameSettings_Before, setting);
	}
}

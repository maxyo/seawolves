// SPDX-License-Identifier: GPL-3.0-only
// Settings: pages on a rail («Игра», «Управление», «Звук и графика», and «Отладка» where the application has it), each
// of groups of rows; a group of the game's options its window shows on another of its pages is one row, its name, that
// turns there. The game's own options (the adapter) act as they change and are kept with «done» or dropped with the way
// back. The application's (the engine's table "appOptions": what each one is, its values and why it cannot be set) are a
// draft of this opening the engine keeps, handed to the phone with «done». A question the game asks before it keeps
// its options is the player's to answer.

#event_handler("UiBuild", "TouchSettings_Build");
#event_handler("UiTap", "TouchSettings_Tap");

object TouchSettings;
object TouchSettings_App; // the engine's table of the last build
int TouchSettings_Page = 0;

// k of the entry of the application's group `id`, -1 for a group the engine does not offer.
int TouchSettings_Group(string id)
{
	return TouchLib_Find(&TouchSettings_App, "groups", "id", id);
}

aref TouchSettings_Column(aref columns, string title)
{
	aref column = TouchLib_Add(columns, "c");
	column.title = title;
	column.rows = "";
	return column;
}

aref TouchSettings_Row(aref column, string kind, string id, string key, string label)
{
	aref rows;
	makearef(rows, column.rows);
	aref row = TouchLib_Add(rows, "r");
	row.kind = kind;
	row.id = id;
	row.key = key;
	row.label = label;
	row.disabled = false;
	row.reason = "";
	return row;
}

// The game's group `group` of the adapter's state as rows. A group its window shows on another page is one row that
// turns to it, named by the adapter, else like the group: a column of nothing else has it in place of its title.
void TouchSettings_GameRows(aref column, aref game, string group)
{
	aref row;
	string hidden = "hidden." + group;
	if (CheckAttribute(game, hidden))
	{
		string name = game.(hidden).label;
		if (name == "")
		{
			name = column.title;
			if (TouchLib_Count(column, "rows") == 0) column.title = "";
		}
		row = TouchSettings_Row(column, "link", "show-" + group, group, name);
		row.disabled = !sti(game.(hidden).can);
		row.reason = game.(hidden).reason;
		UiOn(row.id, "");
		return;
	}
	for (int k = 0; k < TouchLib_Count(game, "groups." + group); k++)
	{
		aref option = TouchLib_Item(game, "groups." + group, k);
		row = TouchSettings_Row(column, option.kind, option.key, option.key, option.label);
		row.disabled = !sti(option.can);
		row.reason = option.reason;
		if (option.kind == "step")
		{
			row.kind = "stepper";
			DeleteAttribute(row, "key");
			row.text = option.text;
			row.left = option.left;
			row.right = option.right;
			UiOn(option.key + "-left", "");
			UiOn(option.key + "-right", "");
			continue;
		}
		if (option.kind == "toggle") row.on = option.on;
		if (option.kind == "slider") row.value = option.value;
		if (option.kind == "segment")
		{
			TouchLib_Copy(row, "options", option, "options");
			row.selected = option.selected;
		}
		UiOn(option.key, "");
	}
}

// The application's group `id` as rows.
void TouchSettings_AppRows(aref column, string id)
{
	int g = TouchSettings_Group(id);
	if (g < 0) return;
	aref group = TouchLib_Item(&TouchSettings_App, "groups", g);
	for (int k = 0; k < TouchLib_Count(group, "options"); k++)
	{
		aref option = TouchLib_Item(group, "options", k);
		aref row = TouchSettings_Row(column, option.kind, "app-" + option.key, option.key, option.label);
		TouchLib_Copy(row, "options", option, "options");
		row.selected = option.selected;
		row.on = option.on;
		row.restart = option.restart;
		row.disabled = option.disabled;
		row.reason = option.reason;
		row.hint = option.hint;
		UiOn(row.id, "change");
	}
}

void TouchSettings_Cache(aref column)
{
	if (!CheckAttribute(&TouchSettings_App, "cache")) return;
	aref cache;
	makearef(cache, TouchSettings_App.cache);
	aref row = TouchSettings_Row(column, "button", "app-cache-clear", "cache", cache.label);
	row.hint = cache.hint;
	row.display = cache.display;
	row.disabled = cache.disabled;
	row.reason = cache.reason;
	UiOn("app-cache-clear", "");
}

void TouchSettings_Columns(aref game, aref columns)
{
	aref column;
	if (TouchSettings_Page == 0)
	{
		column = TouchSettings_Column(columns, UiText("settings.sea_and_map"));
		TouchSettings_AppRows(column, "map");
		TouchSettings_GameRows(column, game, "sea");
		TouchSettings_GameRows(TouchSettings_Column(columns, UiText("settings.markers")), game, "marks");
		TouchSettings_GameRows(TouchSettings_Column(columns, UiText("settings.autosaves")), game, "autosaves");
		return;
	}
	if (TouchSettings_Page == 1)
	{
		TouchSettings_GameRows(TouchSettings_Column(columns, UiText("settings.camera")), game, "camera");
		TouchSettings_AppRows(TouchSettings_Column(columns, UiText("settings.screen_touch")), "screen");
		return;
	}
	if (TouchSettings_Page == 2)
	{
		TouchSettings_GameRows(TouchSettings_Column(columns, UiText("settings.volume")), game, "sound");
		column = TouchSettings_Column(columns, UiText("settings.graphics"));
		TouchSettings_AppRows(column, "graphics");
		TouchSettings_GameRows(column, game, "graphics");
		TouchSettings_Cache(column);
		int textures = TouchSettings_Group("textures");
		if (textures < 0) return;
		aref group = TouchLib_Item(&TouchSettings_App, "groups", textures);
		TouchSettings_Row(column, "heading", "texture-processing", "textures", group.title);
		TouchSettings_AppRows(column, "textures");
		return;
	}
	aref debug = TouchLib_Item(&TouchSettings_App, "groups", TouchSettings_Group("debug"));
	TouchSettings_AppRows(TouchSettings_Column(columns, debug.title), "debug");
}

// Groups that are only a row to another page of the game's window stand together where they follow each other: the
// groups keep their order whichever of them the window shows.
void TouchSettings_Links(aref columns)
{
	for (int c = GetAttributesNum(columns) - 1; c > 0; c--)
	{
		aref column = GetAttributeN(columns, c);
		aref before = GetAttributeN(columns, c - 1);
		if (column.title != "" || before.title != "") continue;
		aref rows;
		makearef(rows, before.rows);
		for (int k = 0; k < TouchLib_Count(column, "rows"); k++)
		{
			aref at = TouchLib_Add(rows, "r");
			CopyAttributes(at, TouchLib_Item(column, "rows", k));
		}
		DeleteAttribute(columns, GetAttributeName(column));
	}
}

void TouchSettings_View(aref game)
{
	DeleteAttribute(&TouchSettings, "");
	TouchSettings.title = UiText("settings.title");
	object pages;
	pages.p0 = UiText("settings.tab_game");
	pages.p1 = UiText("settings.tab_controls");
	pages.p2 = UiText("settings.tab_sound_graphics");
	int debug = TouchSettings_Group("debug");
	if (debug >= 0)
	{
		aref group = TouchLib_Item(&TouchSettings_App, "groups", debug);
		pages.p3 = group.tab;
	}
	aref tabs;
	makearef(tabs, TouchSettings.tabs);
	for (int p = 0; p < GetAttributesNum(&pages); p++)
	{
		aref tab = TouchLib_Add(tabs, "t");
		tab.label = GetAttributeValue(GetAttributeN(&pages, p));
		tab.selected = p == TouchSettings_Page;
	}
	UiOn("tabs", "select");
	aref columns;
	makearef(columns, TouchSettings.columns);
	TouchSettings_Columns(game, columns);
	// A group this game has nothing for has no heading either.
	for (int c = GetAttributesNum(columns) - 1; c >= 0; c--)
	{
		aref column = GetAttributeN(columns, c);
		if (TouchLib_Count(column, "rows") == 0) DeleteAttribute(columns, GetAttributeName(column));
	}
	TouchSettings_Links(columns);
	// The tab and the groups it shows: a tab or a group opened is another page and starts at its top.
	TouchSettings.page = TouchSettings_Page;
	for (int g = 0; g < GetAttributesNum(columns); g++)
	{
		aref shown = GetAttributeN(columns, g);
		TouchSettings.page = TouchSettings.page + "/" + shown.title;
	}
	object done = {id = "done", label = UiText("settings.done"), disabled = !sti(game.done.can),
	               reason = game.done.reason, busy = UiPending("done")};
	aref at;
	makearef(at, TouchSettings.done);
	CopyAttributes(at, &done);
	UiOn("done", "");
	UiOn("header-back", "");
	if (!CheckAttribute(game, "confirm")) return;
	makearef(at, TouchSettings.confirm);
	aref asked;
	makearef(asked, game.confirm);
	CopyAttributes(at, asked);
	UiOn("confirm-confirm", "");
	UiOn("confirm-cancel", "");
	UiModal("confirm", "confirm-cancel");
}

void TouchSettings_Build()
{
	aref ui = GetEventData();
	if (ui.screen != "settings") return;
	if (UiFirst())
	{
		TouchSettings_Page = 0;
		TouchLib_Command("settings", "verb", "open");
	}
	object game;
	TouchAdpSettings_State(ui, &game);
	UiState("appOptions", &TouchSettings_App);
	TouchSettings_View(&game);
	UiShow(&TouchSettings);
}

// The application's option `key` set to its choice `value` (the tap's: k of a segment, 1 or 0 of a toggle).
void TouchSettings_Set(string key, string value)
{
	UiState("appOptions", &TouchSettings_App);
	for (int g = 0; g < TouchLib_Count(&TouchSettings_App, "groups"); g++)
	{
		aref group = TouchLib_Item(&TouchSettings_App, "groups", g);
		int k = TouchLib_Find(group, "options", "key", key);
		if (k < 0) continue;
		aref option = TouchLib_Item(group, "options", k);
		object setting = {key = key, value = 0};
		if (option.kind == "toggle") setting.value = value == "1";
		else
		{
			aref values;
			makearef(values, option.values);
			int chosen = TouchLib_TapIndex(value, GetAttributesNum(values), "the choice of " + key);
			setting.value = GetAttributeValue(GetAttributeN(values, chosen));
		}
		UiCommand("setting", &setting);
		return;
	}
	UiError("settings: the engine offers no setting " + key);
}

// The game's switch `key` drawn where the finger put it in the tap's frame (the game's answer confirms it).
void TouchSettings_Predict(string key, string field, string value)
{
	aref columns;
	makearef(columns, TouchSettings.columns);
	for (int c = 0; c < GetAttributesNum(columns); c++)
	{
		aref column = GetAttributeN(columns, c);
		int k = TouchLib_Find(column, "rows", "key", key);
		if (k < 0) continue;
		aref row = TouchLib_Item(column, "rows", k);
		row.(field) = value;
		UiPredict(&TouchSettings);
		return;
	}
}

void TouchSettings_Tap()
{
	aref ui = GetEventData();
	if (ui.screen != "settings") return;
	string id = GetEventData(), verb = GetEventData(), value = GetEventData();
	if (id == "tabs")
	{
		int pages = 3;
		if (TouchSettings_Group("debug") >= 0) pages = 4;
		TouchSettings_Page = TouchLib_TapIndex(value, pages, "the page");
		// A game that shows its options by pages turns to the first group of ours, unless one is there already.
		object game;
		TouchAdpSettings_State(ui, &game);
		string first = "";
		string second = ""; // the page's other group, the same where it has one
		if (TouchSettings_Page == 0) { first = "sea"; second = "marks"; }
		if (TouchSettings_Page == 1) { first = "camera"; second = "camera"; }
		if (TouchSettings_Page == 2) { first = "sound"; second = "graphics"; }
		bool turn = false;
		if (first != "" && CheckAttribute(&game, "hidden." + first) && !CheckAttribute(&game, "groups." + second))
			turn = sti(game.hidden.(first).can);
		if (turn) TouchAdpSettings_Show(ui, first);
		else UiRebuild();
		return;
	}
	if (id == "header-back")
	{
		TouchLib_Command("settings", "verb", "drop");
		TouchAdpSettings_Leave(ui);
		return;
	}
	if (id == "done")
	{
		TouchLib_Command("settings", "verb", "keep");
		TouchAdpSettings_Keep(ui);
		return;
	}
	if (id == "confirm-confirm") { TouchAdpSettings_Answer(ui, true); return; }
	if (id == "confirm-cancel")
	{
		TouchLib_Command("settings", "verb", "drop");
		TouchAdpSettings_Answer(ui, false);
		return;
	}
	if (id == "app-cache-clear")
	{
		if (sti(TouchSettings_App.cache.clear)) TouchLib_Command("host", "action", "app-cache-clear");
		return;
	}
	if (TouchLib_StartsWith(id, "app-")) { TouchSettings_Set(TouchLib_Cut(id, 4, strlen(id)), value); return; }
	if (TouchLib_StartsWith(id, "show-")) { TouchAdpSettings_Show(ui, TouchLib_Cut(id, 5, strlen(id))); return; }
	// The game's options: a slider goes out where it is let go, not while it is dragged.
	object state;
	TouchAdpSettings_State(ui, &state);
	string kind = "";
	string key = id;
	bool right = TouchLib_EndsWith(id, "-right");
	if (right || TouchLib_EndsWith(id, "-left"))
	{
		key = TouchLib_Cut(id, 0, strlen(id) - 5);
		if (right) key = TouchLib_Cut(id, 0, strlen(id) - 6);
	}
	aref groups;
	makearef(groups, state.groups);
	for (int g = 0; g < GetAttributesNum(groups); g++)
	{
		string group = GetAttributeName(GetAttributeN(groups, g));
		int k = TouchLib_Find(groups, group, "key", key);
		if (k >= 0)
		{
			aref option = TouchLib_Item(groups, group, k);
			kind = option.kind;
		}
	}
	if (kind == "step") TouchAdpSettings_Step(ui, key, right);
	else if (kind == "toggle")
	{
		string on = "0";
		if (value == "1") on = "1";
		TouchSettings_Predict(id, "on", on);
		TouchAdpSettings_Toggle(ui, id, value == "1");
	}
	else if (kind == "segment")
	{
		int chosen = UiAmount(value, "the choice of " + id);
		TouchSettings_Predict(id, "selected", "" + chosen);
		TouchAdpSettings_Choose(ui, id, chosen);
	}
	else if (kind == "slider") { if (verb == "commit") TouchAdpSettings_Slide(ui, id, UiAmount(value, "the position of " + id)); }
	else UiError("settings: the game offers no option " + id);
}

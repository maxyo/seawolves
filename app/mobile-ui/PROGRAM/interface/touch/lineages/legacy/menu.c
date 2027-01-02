// SPDX-License-Identifier: GPL-3.0-only
// The menus of this lineage: the pause menu (game_menu: MB_* buttons, its exit question: TouchLegLib_Question), the
// quick save's plate (quick_save) and the death screen: the engine's model of the game's death picture (game_over: KIND,
// END) or the game's death window, whose binding names its text, picture and buttons (data.text, data.picture,
// data.buttons.<id>: node; lineages/*/menu_windows.c). The engine adds ANDROID_GAME (context gameDate YYYY-MM-DD),
// ANDROID_RECORDS (every record, the newest first: the quick saves among them, records.c) and MB_RESUME's
// context resumeOnCancel. Implements contracts/menu.c.

void TouchLegMenu_Button(aref model, string node, aref buttons, string id)
{
	if (!CheckAttribute(model, node)) return;
	object button = {node = node, label = model.(node).label, can = UiOffers(node, "press"),
	                 reason = model.(node).reason};
	aref at;
	makearef(at, buttons.(id));
	CopyAttributes(at, &button);
}

// The game's exit: to its own main menu where it has one, else out of the program.
string TouchLegMenu_Exit(aref model)
{
	if (CheckAttribute(model, "MB_EXITMENU")) return "MB_EXITMENU";
	if (CheckAttribute(model, "MB_EXITGAME")) return "MB_EXITGAME";
	if (CheckAttribute(model, "MB_QUIT")) return "MB_QUIT";
	return "";
}

// The number of the profile's newest quick save among every record the engine lists (ANDROID_RECORDS), -1 for none.
int TouchLegMenu_QuickNumber(aref model)
{
	if (!CheckAttribute(&PlayerProfile, "name")) return -1;
	for (int k = 0; k < TouchLib_Count(model, "ANDROID_RECORDS.rows"); k++)
	{
		aref row = TouchLib_Item(model, "ANDROID_RECORDS.rows", k);
		if (TouchLegLib_RecordKey(row) != PlayerProfile.name + "/" + row.label) continue;
		int number = TouchAdpRecords_QuickNumber(row.label);
		if (number >= 0) return number;
	}
	return -1;
}

void TouchAdpMenu_Pause(aref ui, aref out)
{
	aref model = TouchLegLib_Model(ui);
	out.hero = "";
	out.place = "";
	if (CheckAttribute(model, "ANDROID_GAME.context.hero")) out.hero = model.ANDROID_GAME.context.hero;
	if (CheckAttribute(model, "ANDROID_GAME.context.location")) out.place = model.ANDROID_GAME.context.location;
	out.year = 0;
	out.month = 0;
	out.day = 0;
	if (CheckAttribute(model, "ANDROID_GAME.context.gameDate"))
	{
		string date = model.ANDROID_GAME.context.gameDate;
		if (strlen(date) != 10) UiError("menu: the game's date " + date + " is not YYYY-MM-DD");
		out.year = UiAmount(TouchLib_Cut(date, 0, 4), "the game's year");
		out.month = UiAmount(TouchLib_Cut(date, 5, 7), "the game's month");
		out.day = UiAmount(TouchLib_Cut(date, 8, 10), "the game's day");
	}
	// «Продолжить» is the menu's cancel (the route of MB_RESUME's own command), honoured while the engine's
	// resumeOnCancel is 1, also where the game greys the button out itself (TEHO's boarding).
	if (!CheckAttribute(model, "MB_RESUME.context.resumeOnCancel"))
		UiError("menu: MB_RESUME has no resumeOnCancel");
	object resume = {label = model.MB_RESUME.label, can = model.MB_RESUME.context.resumeOnCancel == "1",
	                 reason = model.MB_RESUME.reason};
	aref at;
	makearef(at, out.resume);
	CopyAttributes(at, &resume);
	aref buttons;
	makearef(buttons, out.buttons);
	TouchLegMenu_Button(model, "MB_SAVE", buttons, "save");
	TouchLegMenu_Button(model, "MB_LOAD", buttons, "load");
	TouchLegMenu_Button(model, "MB_OPTIONS", buttons, "options");
	TouchLegMenu_Button(model, "MB_ENCYCLOPEDIA", buttons, "encyclopedia");
	string way = TouchLegMenu_Exit(model);
	if (way != "") TouchLegMenu_Button(model, way, buttons, "exit");
	TouchLegMenu_Button(model, "MB_UPDATES", buttons, "updates");
	out.home = way == "MB_EXITMENU";
	out.quickLoad = TouchLegMenu_QuickNumber(model) >= 0;
	object set;
	if (!TouchLegLib_Question(model, &set)) return;
	makearef(at, out.confirm);
	TouchLegLib_Asked(model, at);
}

void TouchAdpMenu_Press(aref ui, string id)
{
	object state;
	TouchAdpMenu_Pause(ui, &state);
	if (!CheckAttribute(&state, "buttons." + id)) UiError("menu: the game's pause menu has no button " + id);
	string node = state.buttons.(id).node;
	if (sti(state.buttons.(id).can)) UiSend(node, "press", "");
}

string TouchAdpMenu_NoSave()
{
	if (questMovieProcess > 0) return "scene";
	if (bAbordageStarted) return "boarding";
	if (LAi_IsFightMode(GetMainCharacter())) return "fight";
	return "episode";
}

void TouchAdpMenu_Resume(aref ui)
{
	UiBack("");
}

void TouchAdpMenu_Quick(aref ui)
{
	int number = TouchLegMenu_QuickNumber(TouchLegLib_Model(ui));
	if (number >= 0) PlayerProfile.QuickSaveIndex = number;
}

void TouchAdpMenu_Answer(aref ui, bool yes)
{
	UiSend(TouchLegLib_Reply(TouchLegLib_Model(ui), yes), "press", "");
}

void TouchAdpMenu_Saving(aref ui, aref out)
{
	aref model = TouchLegLib_Model(ui);
	out.title = UiOneLine(TouchLegLib_Label(model, "INFO_WINDOW_CAPTION"));
	out.text = UiOneLine(TouchLegLib_Label(model, "INFO_TEXT"));
}

void TouchAdpMenu_Over(aref ui, aref out)
{
	aref model = TouchLegLib_Model(ui);
	if (!CheckAttribute(ui, "data.buttons"))
	{
		// The game takes its picture down by a timer (StartPictureAsVideo); with choices over it the picture waits for
		// one, and that ends it (END).
		ClearPostEventsForEvent("PictureAsVideoBreak");
		out.kind = TouchLegLib_Label(model, "KIND");
		out.text = "";
		return;
	}
	out.kind = "";
	out.text = UiOneLine(TouchLegLib_Label(model, ui.data.text));
	object picture;
	if (TouchLegLib_NodeImage(model, ui.data.picture, &picture))
	{
		aref shown;
		makearef(shown, out.picture);
		CopyAttributes(shown, &picture);
	}
	aref ways;
	makearef(ways, ui.data.buttons);
	for (int k = 0; k < GetAttributesNum(ways); k++)
	{
		aref way = GetAttributeN(ways, k);
		string id = GetAttributeName(way);
		string node = ways.(id);
		// The game shows its buttons a moment after the window opens: until then it offers none.
		if (!CheckAttribute(model, node) || !UiOffers(node, "press")) continue;
		out.buttons.(id).label = model.(node).label;
	}
}

void TouchAdpMenu_OverPress(aref ui, string id)
{
	if (!CheckAttribute(ui, "data.buttons." + id)) UiError("menu: the game's death window has no button " + id);
	string node = ui.data.buttons.(id);
	if (UiOffers(node, "press")) UiSend(node, "press", "");
}

void TouchAdpMenu_End(aref ui)
{
	UiSend("END", "press", "");
}

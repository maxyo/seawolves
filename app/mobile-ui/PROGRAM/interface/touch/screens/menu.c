// SPDX-License-Identifier: GPL-3.0-only
// The menus: the pause menu over the paused game, the sign of a quick save being written and the death screen. The
// look's mode ("pause", "saving", "over") says which. The quick save and load are the engine's (UiCommand); what the
// death screen chose the title opens once (a note, UiPass: screens/title.c).

#event_handler("UiBuild", "TouchMenu_Build");
#event_handler("UiTap", "TouchMenu_Tap");

object TouchMenu;

// «Сен-Пьер, улицы · 1 окт. 1654»
string TouchMenu_Line(aref game)
{
	string place = TouchLib_Place(game.place);
	if (sti(game.month) < 1 || sti(game.month) > 12) return place;
	string date = game.day + " " + UiText("common.month_" + game.month) + " " + game.year;
	if (place == "") return date;
	return place + " · " + date;
}

void TouchMenu_Button(aref list, aref game, string id)
{
	if (!CheckAttribute(game, "buttons." + id)) return;
	aref button;
	makearef(button, game.buttons.(id));
	TouchLib_Button(list, id, button.label, "", button);
}

// A way on of the end of a game: always open.
void TouchMenu_Way(aref list, string id, string label)
{
	object open = {can = true, reason = ""};
	TouchLib_Button(list, id, label, "", &open);
}

// Quick save and quick load, the game's own keys pressed by the engine once the menu has resumed: offered while the
// menu can resume, the save where the game lets the player save, the load while its record exists.
void TouchMenu_Quick(aref list, aref game, string id, bool can, string reason)
{
	object offer = {can = can, reason = ""};
	if (!can && sti(game.resume.can)) offer.reason = reason;
	aref at = TouchLib_Button(list, id, UiText("menu." + TouchLib_Cut(id, 0, 5) + "_" + TouchLib_Cut(id, 6, strlen(id))), "",
	                          &offer);
	at.hold = id == "quick-load";
}

void TouchMenu_Pause(aref ui)
{
	object game;
	TouchAdpMenu_Pause(ui, &game);
	TouchMenu.line = TouchMenu_Line(&game);
	TouchMenu.hero = game.hero;
	TouchMenu.front = "";
	aref at, plate, pairs, rare;
	makearef(plate, TouchMenu.front.main);
	makearef(pairs, TouchMenu.front.pairs);
	makearef(rare, TouchMenu.front.rare);
	makearef(at, game.resume);
	at = TouchLib_Button(plate, "resume", game.resume.label, "", at);
	at.icon = "play";
	bool resumes = sti(game.resume.can);
	bool saves = false;
	string saveReason = "";
	if (CheckAttribute(&game, "buttons.save"))
	{
		saves = sti(game.buttons.save.can);
		// The game greys its save out where its own scripts forbid saving (a tutorial, a place it keeps saves from):
		// without a word the player takes the grey button for a fault.
		if (!saves && game.buttons.save.reason == "") game.buttons.save.reason = UiText("menu.save_not_allowed");
		saveReason = game.buttons.save.reason;
	}
	TouchMenu_Button(pairs, &game, "save");
	TouchMenu_Button(pairs, &game, "load");
	TouchMenu_Quick(pairs, &game, "quick-save", resumes && saves, saveReason);
	TouchMenu_Quick(pairs, &game, "quick-load", resumes && sti(game.quickLoad), UiText("menu.no_quick_save"));
	TouchMenu_Button(rare, &game, "options");
	TouchMenu_Button(rare, &game, "encyclopedia");
	// Optional in game variants; shown only while the game offers it.
	if (CheckAttribute(&game, "buttons.updates"))
	{
		if (sti(game.buttons.updates.can)) TouchMenu_Button(rare, &game, "updates");
	}
	// The game's label of its program exit («Выход») would promise leaving the game.
	if (CheckAttribute(&game, "buttons.exit") && !sti(game.home)) game.buttons.exit.label = UiText("menu.exit");
	TouchMenu_Button(rare, &game, "exit");
	if (!CheckAttribute(&game, "confirm"))
	{
		TouchMenu.confirm = "";
		return;
	}
	// The game's question of its own exit to the main menu is kept; its question of the program exit is not what
	// happens here, so ours replaces it.
	object confirm = {preset = "danger", title = game.confirm.question, text = "", yes = UiText("menu.exit"),
	                  no = game.confirm.no};
	if (!sti(game.home)) confirm.title = UiText("menu.exit_to_main_menu_question");
	if (confirm.no == "") confirm.no = UiText("common.cancel");
	makearef(at, TouchMenu.confirm);
	CopyAttributes(at, &confirm);
	UiOn("confirm-confirm", "");
	UiOn("confirm-cancel", "");
	if (sti(game.confirm.canNo)) UiModal("confirm", "confirm-cancel");
	else UiModal("confirm", "");
}

void TouchMenu_Saving(aref ui)
{
	object game;
	TouchAdpMenu_Saving(ui, &game);
	TouchMenu.title = game.title;
	if (game.title == "") TouchMenu.title = game.text;
	if (TouchMenu.title == "") TouchMenu.title = UiText("menu.quick_save");
	UiOn("header-back", ""); // the game closes it once the record is written
}

void TouchMenu_Over(aref ui)
{
	object game;
	TouchAdpMenu_Over(ui, &game);
	TouchMenu.front = "";
	aref plate, pairs, rare;
	makearef(plate, TouchMenu.front.main);
	makearef(pairs, TouchMenu.front.pairs);
	makearef(rare, TouchMenu.front.rare);
	if (game.kind == "")
	{
		// The game's death window: its words and the ways on it offers.
		TouchMenu.title = game.text;
		TouchLib_Copy(&TouchMenu, "picture", &game, "picture");
		UiOn("header-back", ""); // the game leaves its window by itself
		if (!CheckAttribute(&game, "buttons")) return;
		aref ways;
		makearef(ways, game.buttons);
		for (int k = 0; k < GetAttributesNum(ways); k++)
		{
			aref way = GetAttributeN(ways, k);
			// The first is the way on; the others leave.
			if (k == 0) TouchMenu_Way(plate, "way-" + GetAttributeName(way), way.label);
			else TouchMenu_Way(rare, "way-" + GetAttributeName(way), way.label);
		}
		return;
	}
	TouchMenu.title = UiText("menu.game_over_" + game.kind);
	TouchMenu_Way(plate, "go-on", UiText("menu.continue"));
	aref on = GetAttributeN(plate, 0);
	on.icon = "play";
	TouchMenu_Way(pairs, "go-load", UiText("menu.load"));
	TouchMenu_Way(rare, "go-options", UiText("menu.settings"));
	TouchMenu_Way(rare, "go-title", UiText("menu.main_menu"));
	UiBackTo("go-title"); // the picture waits: back leaves it for the title
}

void TouchMenu_Build()
{
	aref ui = GetEventData();
	if (ui.screen != "menu") return;
	DeleteAttribute(&TouchMenu, "");
	if (ui.look.mode == "pause") TouchMenu_Pause(ui);
	if (ui.look.mode == "saving") TouchMenu_Saving(ui);
	if (ui.look.mode == "over") TouchMenu_Over(ui);
	UiShow(&TouchMenu);
}

void TouchMenu_PauseTap(aref ui, string id)
{
	object game;
	TouchAdpMenu_Pause(ui, &game);
	bool resumes = sti(game.resume.can);
	if (id == "resume") { if (resumes) TouchAdpMenu_Resume(ui); return; }
	if (id == "quick-save" || id == "quick-load")
	{
		bool can = resumes && sti(game.quickLoad);
		if (id == "quick-save") can = resumes && CheckAttribute(&game, "buttons.save");
		if (id == "quick-save" && can) can = sti(game.buttons.save.can);
		if (!can) return;
		TouchAdpMenu_Quick(ui);
		TouchAdpMenu_Resume(ui);
		TouchLib_Command("quick", "which", TouchLib_Cut(id, 6, strlen(id)));
		return;
	}
	if (id == "confirm-confirm")
	{
		// Before the answer: the host must know why the engine ends before it ends.
		if (!sti(game.home)) TouchLib_Command("host", "action", "app-exit-to-main-menu");
		TouchAdpMenu_Answer(ui, true);
		return;
	}
	if (id == "confirm-cancel") { if (sti(game.confirm.canNo)) TouchAdpMenu_Answer(ui, false); return; }
	TouchAdpMenu_Press(ui, id);
}

void TouchMenu_Tap()
{
	aref ui = GetEventData();
	if (ui.screen != "menu") return;
	string id = GetEventData(), verb = GetEventData(), value = GetEventData();
	if (id == "header-back") return;
	if (ui.look.mode == "pause") { TouchMenu_PauseTap(ui, id); return; }
	if (ui.look.mode == "over" && TouchLib_StartsWith(id, "way-"))
	{
		TouchAdpMenu_OverPress(ui, TouchLib_Cut(id, 4, strlen(id)));
		return;
	}
	if (ui.look.mode == "over")
	{
		// The choice ends the death picture at once; the title screen opens it.
		string intent = "";
		if (id == "go-on") intent = "Continue";
		if (id == "go-load") intent = "Load";
		if (id == "go-options") intent = "Options";
		object asked = {intent = intent};
		UiPass("title", &asked);
		TouchAdpMenu_End(ui);
		return;
	}
	UiError("menu: no tap of " + id);
}

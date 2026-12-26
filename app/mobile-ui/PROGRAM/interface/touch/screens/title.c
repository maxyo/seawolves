// SPDX-License-Identifier: GPL-3.0-only
// The title: the game's logo and its main menu commands over the game's menu scene, the game's exit question when it asks
// one. The main plate is the first way to play that works now: the newest record, else a new game, else the list of
// saves (a game that starts anew only after a restart). What the death screen chose or the host asked (a note, UiTake)
// is done once the title is up.

#event_handler("UiBuild", "TouchTitle_Build");
#event_handler("UiTap", "TouchTitle_Tap");

object TouchTitle;

// A command of the game's; the save list it opens loads a record without a question (no game is in progress).
void TouchTitle_Command(aref ui, string id)
{
	if (id == "load")
	{
		object from = {from = "title"};
		UiPass("saves", &from);
	}
	TouchAdpTitle_Command(ui, id);
}

// A command as a button of `list` under the game's caption, else ours (string `text`); absent: none.
void TouchTitle_Button(aref game, aref list, string id, string text)
{
	if (!CheckAttribute(game, "commands." + id)) return;
	aref command;
	makearef(command, game.commands.(id));
	string label = command.label;
	if (label == "") label = UiText(text);
	TouchLib_Button(list, id, label, "", command);
}

// The ways to play: one on the main plate, the others beside each other under it.
void TouchTitle_Play(aref game, aref front)
{
	aref plate, pairs;
	makearef(plate, front.main);
	makearef(pairs, front.pairs);
	// Nothing to continue: a dead plate would stand first.
	bool goes = CheckAttribute(game, "commands.continue") && sti(game.commands.("continue").can);
	if (goes)
	{
		TouchTitle_Button(game, plate, "continue", "menu.continue");
		aref go = GetAttributeN(plate, 0);
		go.icon = "play";
		go.sub = TouchLib_Place(game.last);
	}
	else
	{
		if (sti(game.noRecord) && CheckAttribute(game, "commands.load"))
		{
			game.commands.load.can = false;
			game.commands.load.reason = UiText("menu.no_saves");
		}
	}
	bool fresh = !goes && CheckAttribute(game, "commands.new") && sti(game.commands.new.can);
	bool loads = !goes && !fresh && CheckAttribute(game, "commands.load") && sti(game.commands.load.can);
	if (fresh) TouchTitle_Button(game, plate, "new", "menu.new_game");
	if (loads) TouchTitle_Button(game, plate, "load", "menu.load");
	else TouchTitle_Button(game, pairs, "load", "menu.load");
	if (!fresh) TouchTitle_Button(game, pairs, "new", "menu.new_game");
}

// An intent of the death screen or the host: its command's name.
string TouchTitle_Intent(string intent)
{
	if (intent == "Continue") return "continue";
	if (intent == "Load") return "load";
	if (intent == "Options") return "options";
	UiError("title: no intent " + intent);
	return "";
}

// Chosen on the death screen, or asked by the host: done once the title is up.
void TouchTitle_Asked(aref ui, aref game)
{
	object asked;
	if (!UiTake("title", &asked)) return;
	if (asked.intent == "") return;
	string id = TouchTitle_Intent(asked.intent);
	if ((id == "continue" || id == "load") && sti(game.noRecord)) { UiToast(UiText("menu.no_saves")); return; }
	if (!CheckAttribute(game, "commands." + id)) UiError("title: the game's main menu has no command " + id);
	if (sti(game.commands.(id).can)) TouchTitle_Command(ui, id);
}

void TouchTitle_Build()
{
	aref ui = GetEventData();
	if (ui.screen != "title") return;
	DeleteAttribute(&TouchTitle, "");
	object game;
	TouchAdpTitle_State(ui, &game);
	aref at, rare;
	if (CheckAttribute(&game, "logo"))
	{
		TouchLib_Copy(&TouchTitle, "logo", &game, "logo.picture");
		TouchTitle.logoAspect = game.logo.aspect;
	}
	TouchTitle.front = "";
	makearef(at, TouchTitle.front);
	TouchTitle_Play(&game, at);
	makearef(rare, TouchTitle.front.rare);
	TouchTitle_Button(&game, rare, "options", "menu.settings");
	TouchTitle_Button(&game, rare, "encyclopedia", "");
	TouchTitle_Button(&game, rare, "credits", "menu.credits");
	object about = {can = true, reason = ""};
	TouchLib_Button(rare, "about", UiText("menu.about"), "", &about);
	TouchTitle_Button(&game, rare, "exit", "menu.exit");
	if (CheckAttribute(&game, "confirm"))
	{
		object confirm = {preset = "danger", title = game.confirm.question, text = "", yes = UiText("menu.exit"),
		                  no = game.confirm.no};
		if (confirm.no == "") confirm.no = UiText("common.cancel");
		makearef(at, TouchTitle.confirm);
		CopyAttributes(at, &confirm);
		UiOn("confirm-confirm", "");
		UiOn("confirm-cancel", "");
		if (sti(game.confirm.canNo)) UiModal("confirm", "confirm-cancel");
		else UiModal("confirm", "");
	}
	TouchTitle_Asked(ui, &game);
	UiShow(&TouchTitle);
}

void TouchTitle_Tap()
{
	aref ui = GetEventData();
	if (ui.screen != "title") return;
	string id = GetEventData(), verb = GetEventData(), value = GetEventData();
	if (id == "about") { TouchLib_Command("host", "action", "app-about"); return; }
	object game;
	TouchAdpTitle_State(ui, &game);
	if (id == "confirm-confirm") { TouchAdpTitle_Answer(ui, true); return; }
	if (id == "confirm-cancel") { if (sti(game.confirm.canNo)) TouchAdpTitle_Answer(ui, false); return; }
	if (!CheckAttribute(&game, "commands." + id)) { UiError("title: no tap of " + id); return; }
	if (sti(game.commands.(id).can)) TouchTitle_Command(ui, id);
}

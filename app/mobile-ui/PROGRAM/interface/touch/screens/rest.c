// SPDX-License-Identifier: GPL-3.0-only
// Rest: how long to rest, as a segment of the usual spans in a dialog over the paused scene; a span the segment does
// not offer is named by the game's own text.

#event_handler("UiBuild", "TouchRest_Build");
#event_handler("UiTap", "TouchRest_Tap");

object TouchRest;
object TouchRest_Game; // the adapter's state of the last build
int TouchRest_Spans[5] = {1, 3, 6, 12, 24};
string TouchRest_Labels[5] = {"rest.h1", "rest.h3", "rest.h6", "rest.h12", "rest.day"};

void TouchRest_View(aref game, string kind, int hours)
{
	DeleteAttribute(&TouchRest, "");
	TouchRest.title = UiText("rest.title");
	bool preset = false;
	aref at;
	string slot;
	bool counted = kind != "night" && kind != "morning";
	for (int i = 0; i < 7; i++)
	{
		if (kind != "days" && i == 5) break;
		slot = "s" + i;
		makearef(at, TouchRest.hours.(slot));
		int span = i + 1;
		at.label = span;
		if (kind != "days")
		{
			span = TouchRest_Spans[i];
			at.label = UiText(TouchRest_Labels[i]);
		}
		at.id = span;
		at.selected = counted && span == hours;
		if (!counted) at.disabled = true;
		preset = preset || span == hours;
	}
	if (kind != "") TouchRest_Kinds(game, kind);
	makearef(at, TouchRest.actions.go);
	at.id = "go";
	at.label = UiText("rest.go");
	at.variant = "primary";
	at.disabled = !sti(game.canGo);
	at.reason = game.reason;
	at.busy = UiPending("go");
	if (!preset) at.sub = game.note;
}

// The window's kinds of rest, and from when until when the hero sleeps by the game's clock.
void TouchRest_Kinds(aref game, string kind)
{
	for (int k = 0; k < TouchLib_Count(game, "kinds"); k++)
	{
		aref from = TouchLib_Item(game, "kinds", k);
		aref tab;
		string slot = "k" + k;
		makearef(tab, TouchRest.kinds.(slot));
		tab.id = from.id;
		tab.label = UiText("rest." + from.id);
		tab.selected = from.id == kind;
		tab.disabled = !sti(from.can);
		tab.reason = from.reason;
	}
	aref now, until;
	makearef(now, TouchRest.times.now);
	now.k = UiText("rest.now");
	now.v = game.now;
	makearef(until, TouchRest.times.until);
	until.k = UiText("rest.until");
	until.v = game.until;
}

void TouchRest_Build()
{
	aref ui = GetEventData();
	if (ui.screen != "rest") return;
	aref game;
	makearef(game, TouchRest_Game);
	TouchAdpRest_State(ui, game);
	TouchRest_View(game, game.kind, sti(game.hours));
	if (game.kind != "") UiOn("kinds", "select");
	UiOn("hours", "select");
	UiOn("go", "");
	UiOn("rest-close", "");
	UiModal("rest", "rest-close");
	UiShow(&TouchRest);
}

void TouchRest_Tap()
{
	aref ui = GetEventData();
	if (ui.screen != "rest") return;
	string id = GetEventData(), verb = GetEventData(), value = GetEventData();
	if (id == "go") { TouchAdpRest_Go(ui); return; }
	if (id == "rest-close") { TouchAdpRest_Close(ui); return; }
	// The tapped span is drawn selected from this frame (over the state of the last build); the game's answer confirms
	// it.
	if (id == "kinds")
	{
		TouchRest_View(&TouchRest_Game, value, sti(TouchRest_Game.hours));
		UiPredict(&TouchRest);
		TouchAdpRest_Kind(ui, value);
		UiHold();
		return;
	}
	TouchRest_View(&TouchRest_Game, TouchRest_Game.kind, sti(value));
	UiPredict(&TouchRest);
	if (TouchAdpRest_Choose(ui, sti(value))) UiHold();
}

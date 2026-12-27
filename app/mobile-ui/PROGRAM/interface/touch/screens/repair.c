// SPDX-License-Identifier: GPL-3.0-only
// Self repair: a line for the hull, the masts and the sails, its name and amount on one plate, from what the part is now
// to the whole, with the end the materials aboard allow and what a whole repair takes; the planks and sailcloth aboard
// and the ship selector in the header; the orders of everything and the repair with its time and materials (pack screen
// s-repair). A part's amount is the game's order: a move asks the game for it and the row shows where the game stopped.

#event_handler("UiBuild", "TouchRepair_Build");
#event_handler("UiTap", "TouchRepair_Tap");

// The adapter's state of the last build (the taps act on what it showed) and the view; the masts asked for (.masts).
object TouchRepair;
object TouchRepair_View;

void TouchRepair_Build()
{
	aref ui = GetEventData();
	if (ui.screen != "repair") return;
	aref game;
	makearef(game, TouchRepair.game);
	TouchAdpRepair_State(ui, game);
	aref view;
	makearef(view, TouchRepair_View);
	DeleteAttribute(view, "");
	view.title = UiText("repair.title");
	aref parts;
	makearef(parts, view.parts);
	for (int k = 0; k < TouchLib_Count(game, "parts"); k++)
		TouchRepair_Part(game, TouchLib_Item(game, "parts", k), TouchLib_Add(parts, "p"));
	if (GetAttributesNum(parts) == 0) view.parts = "";
	aref stats;
	makearef(stats, view.stats);
	TouchLib_Stat(stats, UiText("repair.planks"), game.stock.planks, "planks");
	TouchLib_Stat(stats, UiText("repair.sailcloth"), game.stock.sailcloth, "sailcloth");
	aref ships;
	makearef(ships, game.ships);
	TouchLib_Stepper(view, ships, TouchRepair_Current(game), true);
	aref actions;
	makearef(actions, view.actions);
	TouchRepair_Order(game, actions, "ship", "repair.this_ship");
	// (with one ship it is the same order)
	if (TouchLib_Count(game, "ships") > 1) TouchRepair_Order(game, actions, "all", "repair.all_ships");
	if (GetAttributesNum(actions) == 0) view.actions = "";
	TouchRepair_Primary(game, view);
	UiOn("header-back", "");
	UiShow(view);
}

void TouchRepair_Order(aref game, aref actions, string order, string word)
{
	if (!CheckAttribute(game, order)) return;
	aref offer;
	makearef(offer, game.(order));
	aref at = TouchLib_Button(actions, "all-" + order, UiText(word), "secondary", offer);
	if (sti(at.disabled) && at.reason == "") at.reason = UiText("repair.all_sound");
}

// A part's line: the scale 0…full with the knob at the game's order, a floor at what the part is now and the end the
// materials aboard allow; what making it whole takes, in warning where they do not allow it.
void TouchRepair_Part(aref game, aref part, aref at)
{
	int full = sti(part.full);
	int state = sti(part.state);
	int reach = sti(part.reach);
	bool pieces = sti(part.pieces);
	bool whole = state >= full || !sti(game.confirm); // the game's own word goes over a figure a point short of the whole
	string material = part.material;
	at.id = part.key;
	at.icon = "hull";
	if (part.key == "masts") at.icon = "sail-furled";
	if (part.key == "sails") at.icon = "sail-full";
	object q = {value = part.amount, min = 0, max = full, floor = state, label = part.label, unit = "%", summary = "-",
	            moreReason = "", all = true, allLabel = UiText("repair.full"), disabled = !sti(part.can)};
	q.steps.s0 = 1;
	q.steps.s1 = 10;
	if (pieces)
	{
		q.unit = "";
		q.summary = UiText("common.of") + " " + full;
	}
	else if (sti(part.amount) > state) q.summary = "· " + UiText("repair.now") + " " + TouchLib_Percent(state);
	if (!whole && reach < full)
	{
		if (reach < sti(part.amount)) reach = sti(part.amount);
		q.ceiling = reach;
		q.moreReason = UiText("repair.no_" + material);
	}
	at.sound = "";
	if (whole)
	{
		if (!pieces) q.summary = TouchLib_Percent(state);
		else if (full > 0) q.summary = state + " " + q.summary;
		else q.summary = "";
		at.sound.label = q.label;
		at.sound.value = q.summary;
		at.q = "";
	}
	else
	{
		aref to;
		makearef(to, at.q);
		CopyAttributes(to, &q);
	}
	at.short = !whole && (sti(part.reach) < full || sti(game.stock.(material)) == 0);
	at.takes = "";
	at.note = UiText("repair.sound");
	if (!whole)
	{
		at.takes = UiText("repair." + material) + " " + part.takes;
		at.note = UiText("repair.whole");
	}
	if (!whole)
	{
		UiOn(part.key, "change");
		UiOn(part.key, "commit");
	}
	// The game leaves the masts down while the hull is too weak to carry them, and says nothing.
	if (part.key != "masts" || !CheckAttribute(&TouchRepair, "masts")) return;
	if (UiAnswer() == "waiting") return;
	int asked = sti(TouchRepair.masts);
	DeleteAttribute(&TouchRepair, "masts");
	aref hull = TouchLib_Item(game, "parts", TouchRepair_Index(game, "hull"));
	if (sti(part.amount) < asked && sti(hull.amount) < sti(hull.full)) UiToast(UiText("repair.hull_first"));
}

int TouchRepair_Index(aref game, string key)
{
	for (int k = 0; k < TouchLib_Count(game, "parts"); k++)
	{
		aref part = TouchLib_Item(game, "parts", k);
		if (part.key == key) return k;
	}
	return -1;
}

int TouchRepair_Current(aref game)
{
	return TouchLib_Current(game, "ships", "repair: the ships");
}

// «Починить» with the game's time of the order and the materials it takes; nothing ordered, nothing to do.
void TouchRepair_Primary(aref game, aref view)
{
	int hours = sti(game.hours);
	string sub = "";
	if (hours > 0) sub = hours + " " + UiText("save.hours");
	sub = TouchRepair_Takes(sub, "repair.planks", sti(game.takes.planks));
	sub = TouchRepair_Takes(sub, "repair.sailcloth", sti(game.takes.sailcloth));
	object primary = {label = UiText("repair.do"), sub = sub, disabled = !sti(game.confirm) || hours <= 0,
	                  reason = game.reason, busy = UiPending("primary")};
	if (sti(primary.disabled) && primary.reason == "")
	{
		// The game takes the repair whenever a ship of the squadron has something to mend, and gives no words when not.
		primary.reason = UiText("repair.choose");
		if (!sti(game.confirm)) primary.reason = UiText("repair.all_sound");
	}
	aref at;
	makearef(at, view.primary);
	CopyAttributes(at, &primary);
	UiOn("primary", "");
}

string TouchRepair_Takes(string sub, string word, int takes)
{
	if (takes <= 0) return sub;
	if (sub != "") sub += " · ";
	return sub + UiText(word) + " " + takes;
}

void TouchRepair_Tap()
{
	aref ui = GetEventData();
	if (ui.screen != "repair") return;
	string id = GetEventData(), verb = GetEventData(), value = GetEventData();
	aref game;
	makearef(game, TouchRepair.game);
	if (id == "header-back") { TouchAdpRepair_Leave(ui); return; }
	if (id == "primary") { TouchAdpRepair_Do(ui); UiHold(); return; }
	if (id == "all-ship") { TouchAdpRepair_Whole(ui); UiHold(); return; }
	if (id == "all-all") { TouchAdpRepair_All(ui); UiHold(); return; }
	if (id == "header")
	{
		TouchAdpRepair_Ship(ui, TouchLib_StepTap(verb, TouchRepair_Current(game), TouchLib_Count(game, "ships"),
		                                         "the ship"));
		UiHold();
		return;
	}
	int part = TouchRepair_Index(game, id);
	if (part < 0) UiError("repair: no tap of " + id);
	int amount = UiAmount(value, "the part's amount");
	aref at = TouchLib_Item(game, "parts", part);
	if (amount == sti(at.amount)) { UiRebuild(); return; }
	if (id == "masts") TouchRepair.masts = amount;
	TouchAdpRepair_Set(ui, part, amount);
	UiHold();
}

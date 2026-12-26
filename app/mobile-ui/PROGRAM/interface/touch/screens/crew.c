// SPDX-License-Identifier: GPL-3.0-only
// Crew hire: the ship's crew and the tavern's side by side, a man's price and the amount in the dock; one slider for
// both directions (the crew the window started from is its origin, dismissing to its left, hiring to its right) that
// follows what the game's window makes of each move (pack screen s-crew).

#event_handler("UiBuild", "TouchCrew_Build");
#event_handler("UiTap", "TouchCrew_Tap");

// The adapter's state of the last build (the taps act on what it showed) and the view.
object TouchCrew;
object TouchCrew_View;

void TouchCrew_Build()
{
	aref ui = GetEventData();
	if (ui.screen != "crew") return;
	aref game;
	makearef(game, TouchCrew.game);
	TouchAdpCrew_State(ui, game);
	aref view;
	makearef(view, TouchCrew_View);
	DeleteAttribute(view, "");
	view.title = game.title;
	if (view.title == "") view.title = UiText("crew.title");
	object deal;
	TouchCrew_Deal(game, &deal);
	aref ships;
	makearef(ships, game.ships);
	TouchLib_Stepper(view, ships, TouchCrew_Current(game), true);
	TouchCrew_Stats(game, view);
	TouchCrew_Crews(game, view);
	TouchCrew_Effects(game, view);
	TouchCrew_Dock(game, &deal, view);
	UiOn("header-back", "");
	UiShow(view);
}

// The amount as the player sets it (UiDeal: value, change, button) over every man of the ship and the tavern, as many as
// the ship takes.
void TouchCrew_Deal(aref game, aref deal)
{
	int ship = TouchCrew_Current(game);
	aref at = TouchLib_Item(game, "ships", ship);
	int most = sti(game.base) + sti(game.baseAshore);
	object spec = {key = at.key, element = "crew", origin = game.base, other = game.baseAshore, low = 0,
	               high = most, answer = game.aboard,
	               moreReason = game.more, lessReason = UiText("trade.limit"), more = "crew.hire", less = "crew.fire",
	               reason = game.reason, disabled = !sti(game.confirm) || !sti(game.edit),
	               commit = "crew-commit", offer = "crew-offer"};
	if (sti(game.ship.holds) < most) spec.high = sti(game.ship.holds);
	if (sti(spec.high) < sti(game.base)) spec.high = game.base; // more men aboard than it takes: they may stay
	UiDeal(&spec, deal);
	deal.most = most;
	deal.high = spec.high;
}

int TouchCrew_Current(aref game)
{
	int k = TouchLib_Selected(game, "ships");
	if (k < 0) UiError("crew: no ship is chosen");
	return k;
}

void TouchCrew_Stats(aref game, aref view)
{
	view.stats = "";
	if (game.purse == "") return;
	aref stats;
	makearef(stats, view.stats);
	aref purse = TouchLib_Stat(stats, "", game.purse, "money");
	purse.tone = "gold";
}

// Both crews: the men before the amount and, once the game has it, with it.
void TouchCrew_Crews(aref game, aref view)
{
	aref ship = TouchLib_Item(game, "ships", TouchCrew_Current(game));
	view.heads.h0.title = UiText("crew.on_ship");
	view.heads.h0.sub = ship.label;
	view.heads.h1.title = UiText("crew.in_tavern");
	view.heads.h1.sub = "";
	aref ours, theirs, rows;
	makearef(ours, game.ship);
	ours.men = game.base;
	ours.after = game.aboard;
	makearef(theirs, game.tavern);
	theirs.men = game.baseAshore;
	theirs.after = game.ashore;
	theirs.least = 0;
	theirs.most = 0;
	makearef(rows, view.rows);
	TouchLib_Crews(rows, ours, theirs);
}

// What draws men to the hero or keeps them away, under the crews; the game's words of it behind the heading's button.
void TouchCrew_Effects(aref game, aref view)
{
	if (!CheckAttribute(game, "effects")) return;
	view.effects.title = game.effects.title;
	aref items;
	makearef(items, view.effects.items);
	for (int k = 0; k < TouchLib_Count(game, "effects.items"); k++)
	{
		aref effect = TouchLib_Item(game, "effects.items", k);
		aref at = TouchLib_Add(items, "i");
		at.label = effect.label;
		at.up = sti(effect.level) > 0;
		at.level = abs(sti(effect.level));
	}
	UiOn("effects-help", "");
}

void TouchCrew_Help(aref game)
{
	string text = game.effects.text;
	string gap = TouchLib_Newline() + TouchLib_Newline();
	for (int k = 0; k < TouchLib_Count(game, "effects.items"); k++)
	{
		aref effect = TouchLib_Item(game, "effects.items", k);
		text += gap + effect.label + ". " + effect.text;
	}
	UiRead(game.effects.title, text);
}

// A man's price, what the ship lives on, the amount and «Нанять / Уволить N» with the game's cost of it (at rest
// while no amount is set). Fewer men than she sails with is a danger: the dismissal is held.
void TouchCrew_Dock(aref game, aref deal, aref view)
{
	view.price = game.price;
	view.hiring = sti(deal.value) >= sti(game.base);
	TouchLib_Notes(game, view);
	object q = {value = deal.value, min = 0, max = deal.most, ceiling = deal.high, moreReason = game.more, zones = true, origin = game.base,
	            lessLabel = UiText("crew.fire"), moreLabel = UiText("crew.hire"), label = UiText("crew.on_ship"),
	            summary = "-", all = true,
	            disabled = !sti(game.edit)};
	q.steps.s0 = 1;
	q.steps.s1 = 10;
	aref at;
	makearef(at, view.q);
	CopyAttributes(at, &q);
	if (!CheckAttribute(deal, "button"))
	{
		string way = "crew.hire";
		if (sti(deal.high) == sti(game.base)) way = "crew.fire";
		TouchLib_Rest(view, way);
		return;
	}
	TouchLib_Copy(view, "primary", deal, "button");
	bool strands = sti(deal.value) < sti(game.base) && sti(deal.value) < sti(game.ship.least);
	view.primary.variant = "primary";
	if (strands) view.primary.variant = "danger";
	view.primary.hold = strands;
	view.primary.sub = "";
	if (sti(game.cost) > 0) view.primary.sub = TouchLib_Thousands(sti(game.cost));
}

void TouchCrew_Tap()
{
	aref ui = GetEventData();
	if (ui.screen != "crew") return;
	string id = GetEventData(), verb = GetEventData(), value = GetEventData();
	aref game;
	makearef(game, TouchCrew.game);
	if (id == "header-back") { TouchAdpCrew_Leave(ui); return; }
	if (id == "effects-help") { TouchCrew_Help(game); return; }
	if (id == "crew-offer") { TouchAdpCrew_Offer(ui, sti(value)); UiHold(); return; }
	if (id == "crew-commit") { TouchAdpCrew_Commit(ui, sti(value)); UiHold(); return; }
	if (id != "header") UiError("crew: no tap of " + id);
	TouchAdpCrew_Ship(ui, TouchLib_StepTap(verb, TouchCrew_Current(game), TouchLib_Count(game, "ships"), "the ship"));
	UiHold();
}

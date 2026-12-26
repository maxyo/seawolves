// SPDX-License-Identifier: GPL-3.0-only
// The ship, a hero section (pack screen s-ship): the squadron's ships in the header, three tabs of ours over the one
// game window. «Обзор»: the ship's picture with her name and captain, the gauges of her state over the guns and the
// exchange, her papers (the game's other figures); the guns' window is a sheet (a calibre from the hold fitted on every
// side, or the guns of a side one arrow press per gun); «Команда»: the crew and its quality, food and upkeep, the
// morale over its raise and the shares; «Трюм»: the goods, the chosen one in the dock over the deadweight, with the
// game's overboard window as its amount once open. The game's questions are dialogs with its own words;
// a companion's captain is changed by the button at the captain's name, in the shipyard's captain sheet.

#event_handler("UiBuild", "TouchShip_Build");
#event_handler("UiTap", "TouchShip_Tap");

// The adapter's state of the last build (.game), the tab, the squadron's list open, the good whose window is open as
// it was when the window opened (.held: the game takes the amount out of the hold while it is set, so its row may
// leave the list), the good to open once the game closed another's window (.reopen), the good last shown (.good).
object TouchShip;
object TouchShip_View;
object TouchShip_Header; // the section tapped while the game opens it (TouchLib_Section)

int TouchShip_Percent(int now, int most)
{
	if (most <= 0) return 0;
	int percent = now * 100 / most;
	if (percent < 0) return 0;
	if (percent > 100) return 100;
	return percent;
}

// The figure of the adapter's `key`, absent: an object with no `now`.
aref TouchShip_Figure(aref game, string key)
{
	for (int k = 0; k < TouchLib_Count(game, "figures"); k++)
	{
		aref figure = TouchLib_Item(game, "figures", k);
		if (figure.key == key) return figure;
	}
	aref none;
	makearef(none, TouchShip.none);
	return none;
}

// A line of the ship's papers: the value, and what follows it in the common weight («13» « из 15 уз»).
aref TouchShip_Paper(aref papers, string icon, string label, string value, string rest)
{
	aref paper = TouchLib_Add(papers, "p");
	object line = {icon = icon, image = "", label = label, value = TouchLib_Quantity(value), rest = TouchLib_Quantity(rest)};
	CopyAttributes(paper, &line);
	return paper;
}

// A gauge of the ship's state: how much of its most is there.
void TouchShip_Gauge(aref view, string icon, string label, string kind, int now, int most, string unit)
{
	aref gauges;
	makearef(gauges, view.gauges);
	aref gauge = TouchLib_Add(gauges, "g");
	object line = {icon = icon, label = label, kind = kind, text = TouchLib_Thousands(now), rest = unit, value = TouchShip_Percent(now, most),
	               low = false};
	if (most >= 0) line.rest = " " + UiText("common.of") + " " + TouchLib_Thousands(most) + unit;
	CopyAttributes(gauge, &line);
}

void TouchShip_Card(aref game, aref view)
{
	aref card;
	makearef(card, view.card);
	aref ship;
	makearef(ship, game.ship);
	card.title = ship.name;
	card.sub = ship.type;
	if (ship.rank != "") card.sub = ship.type + " · " + UiText("yard.class") + " " + ship.rank;
	card.captain = UiText("ship.captain") + " " + ship.captain;
	if (sti(ship.companion)) card.captain = UiText("ship.companion") + " " + ship.captain;
	card.rename = ship.rename;
	card.about = ship.about;
	card.recaptain = CheckAttribute(ship, "recaptain") && sti(ship.recaptain);
	if (sti(card.recaptain)) UiOn("ship-captain", "");
	// An empty picture is none; the adapter gives one only when the game draws the ship.
	card.image = "";
	TouchLib_Copy(card, "image", ship, "image");
	UiOn("ship-rename", "");
	if (sti(ship.about)) UiOn("ship-about", "");
}

void TouchShip_Gauges(aref game, aref view)
{
	aref hull = TouchShip_Figure(game, "hull");
	if (CheckAttribute(hull, "now"))
		TouchShip_Gauge(view, "hull", UiText("ship.hull"), "health", sti(hull.now), sti(hull.most), "");
	aref sails = TouchShip_Figure(game, "sails");
	if (CheckAttribute(sails, "now"))
		TouchShip_Gauge(view, "sail-full", UiText("ship.sails"), "sails", sti(sails.now), sti(sails.most), "");
	int count = sti(game.crew.count);
	int least = sti(game.crew.least);
	int full = sti(game.crew.full);
	if (full >= 0)
	{
		TouchShip_Gauge(view, "crew", UiText("ship.crew"), "crew", count, full, "");
		if (least >= 0)
		{
			aref crew = TouchLib_Item(view, "gauges", TouchLib_Count(view, "gauges") - 1);
			crew.mark = TouchShip_Percent(least, full);
			crew.low = count < least;
		}
	}
	aref capacity = TouchShip_Figure(game, "capacity");
	if (!CheckAttribute(capacity, "now")) return;
	TouchShip_Gauge(view, "capacity", UiText("ship.tab_cargo"), "brass", sti(capacity.now), sti(capacity.most),
	                game.unit);
	aref load = TouchLib_Item(view, "gauges", TouchLib_Count(view, "gauges") - 1);
	load.low = sti(capacity.now) > sti(capacity.most);
}

void TouchShip_ShipActions(aref game, aref view)
{
	aref actions;
	makearef(actions, view.shipActions);
	if (CheckAttribute(game, "guns.text"))
	{
		object guns = {id = "ship-guns", label = game.guns.label, sub = TouchLib_Guns(game.guns.text), disabled = !sti(game.guns.can), busy = false};
		aref gunsAt = TouchLib_Add(actions, "a");
		CopyAttributes(gunsAt, &guns);
		UiOn("ship-guns", "");
	}
	if (sti(game.ship.exchange))
	{
		object exchange = {id = "ship-exchange", label = UiText("ship.exchange"), sub = "", disabled = false,
		                   busy = UiPending("ship-exchange")};
		aref exchangeAt = TouchLib_Add(actions, "a");
		CopyAttributes(exchangeAt, &exchange);
		UiOn("ship-exchange", "");
	}
}

void TouchShip_Papers(aref game, aref view)
{
	aref papers, paper;
	makearef(papers, view.papers);
	object icons = {speed = "speed", turn = "maneuver", upwind = "upwind"};
	int k;
	for (k = 0; k < TouchLib_Count(game, "figures"); k++)
	{
		aref figure = TouchLib_Item(game, "figures", k);
		string key = figure.key;
		if (!CheckAttribute(&icons, key)) continue;
		object shown = {now = figure.now + "°", rest = ""};
		if (key != "upwind") TouchLib_OfMost(figure.text, &shown);
		if (key == "speed") shown.rest = shown.rest + " " + UiText("common.knots_short");
		TouchShip_Paper(papers, icons.(key), figure.label, shown.now, shown.rest);
	}
	// The lines the window writes in words of its own.
	for (k = 0; k < TouchLib_Count(game, "written"); k++)
	{
		aref line = TouchLib_Item(game, "written", k);
		TouchLib_OfMost(line.value, &shown);
		paper = TouchShip_Paper(papers, line.icon, line.label, shown.now, shown.rest);
		TouchLib_Copy(paper, "image", line, "image");
	}
	if (CheckAttribute(game, "guns.caliber"))
	{
		TouchShip_Paper(papers, "caliber", UiText("ship.caliber"), TouchLib_GunsUpTo(game.guns.caliber, game.guns.most), "");
	}
	for (k = 0; k < TouchLib_Count(game, "facts"); k++)
	{
		aref fact = TouchLib_Item(game, "facts", k);
		if (fact.icon == "money")
		{
			// a sum beside the coins, without the game's word for them
			TouchShip_Paper(papers, "money", UiText("ship.upkeep"), TouchLib_FigureOf(fact.title), " " + UiText("hero.per_month"));
			continue;
		}
		// The game's sentence ends with how long the food lasts: the figure to the end of it is what is read.
		string food = fact.title;
		int from = TouchLib_FindDigit(food, 0, true);
		if (from < 0) TouchShip_Paper(papers, fact.icon, food, "", "");
		else TouchShip_Paper(papers, fact.icon, UiText("ship.food"), TouchLib_Cut(food, from, strlen(food)), "");
	}
	// The supplies as the window writes them, a picture, the good's name and its stock each.
	for (k = 0; k < TouchLib_Count(game, "supplies"); k++)
	{
		aref supply = TouchLib_Item(game, "supplies", k);
		paper = TouchShip_Paper(papers, "", supply.name, supply.value, "");
		TouchLib_Copy(paper, "image", supply, "image");
	}
	// What the game marks of the ship: where she lies, what is wrong with her and what to do.
	aref alerts;
	makearef(alerts, view.alerts);
	for (k = 0; k < TouchLib_Count(game, "alerts"); k++)
	{
		aref alert = TouchLib_Item(game, "alerts", k);
		aref mark = TouchLib_Add(alerts, "a");
		mark.title = alert.title;
		mark.text = alert.text;
		mark.wrong = !sti(alert.place);
		if (sti(alert.place))
		{
			mark.title = alert.text;
			mark.text = alert.title;
		}
		mark.image = "";
		TouchLib_Copy(mark, "image", alert, "image");
		if (CheckAttribute(alert, "image")) mark.image.kind = "plain"; // the game's sign, not a thing in a slot
	}
	// The ship's traits: a row each, its description read on a tap.
	aref traits;
	makearef(traits, view.traits);
	for (k = 0; k < TouchLib_Count(game, "traits"); k++)
	{
		aref trait = TouchLib_Item(game, "traits", k);
		aref at = TouchLib_Add(traits, "t");
		at.id = "trait-" + k;
		at.title = trait.name;
		at.meta = trait.title;
		at.image = "";
		TouchLib_Copy(at, "image", trait, "image");
		UiOn(at.id, "");
	}
}

void TouchShip_Overview(aref game, aref view)
{
	if (!CheckAttribute(game, "ship")) return;
	TouchShip_Card(game, view);
	TouchShip_Gauges(game, view);
	TouchShip_ShipActions(game, view);
	TouchShip_Papers(game, view);
}

void TouchShip_Crew(aref game, aref view)
{
	if (CheckAttribute(game, "ship"))
	{
		aref crew;
		makearef(crew, view.crew);
		int full = sti(game.crew.full);
		crew.count = game.crew.count;
		crew.limits = "";
		crew.value = 0;
		crew.low = false;
		if (full >= 0)
		{
			crew.limits = UiText("common.of") + " " + full;
			crew.value = TouchShip_Percent(sti(game.crew.count), full);
			// a window that writes no least crew (-1) has no mark of it
			if (sti(game.crew.least) >= 0)
			{
				crew.limits = crew.limits + " · " + UiText("ship.min_short") + " " + game.crew.least;
				crew.mark = TouchShip_Percent(sti(game.crew.least), full);
				crew.low = sti(game.crew.count) < sti(game.crew.least);
			}
		}
		crew.groups = "";
		aref groups;
		makearef(groups, crew.groups);
		for (int g = 0; g < TouchLib_Count(game, "quality.groups"); g++)
		{
			aref group = TouchLib_Item(game, "quality.groups", g);
			aref bar = TouchLib_Add(groups, "g");
			bar.label = group.label;
			bar.value = group.value;
			bar.word = group.word;
		}
		crew.moraleLabel = UiText("ship.morale");
		crew.morale = game.quality.morale;
		crew.moraleWord = game.quality.moraleWord;
	}
	TouchLib_Copy(view, "facts", game, "facts");
	aref actions, from2;
	makearef(actions, view.crewActions);
	if (CheckAttribute(game, "shares"))
	{
		makearef(from2, game.shares);
		TouchLib_Button(actions, "crew-shares", UiText("ship.shares"), "secondary", from2);
	}
	if (CheckAttribute(game, "morale"))
	{
		makearef(from2, game.morale);
		TouchLib_Button(actions, "crew-morale", UiText("ship.raise_morale"), "primary", from2);
	}
	if (CheckAttribute(game, "training"))
	{
		makearef(from2, game.training);
		TouchLib_Button(actions, "crew-training", UiText("ship.train_crew"), "secondary", from2);
	}
}

// A good's pack and its weight, as the hold's columns name them; "" for goods counted one by one.
string TouchShip_Pack(aref game, aref good)
{
	if (good.pack == "" || good.pack == "1") return "";
	return game.heads.pack + " " + good.pack + " · " + game.heads.packWeight + " " + good.packWeight;
}

// The row of the open good, as it was when its window opened.
void TouchShip_Open(aref rows)
{
	aref row = TouchLib_Add(rows, "r");
	row.id = "open";
	row.name = TouchShip.held.label;
	row.image = "";
	TouchLib_Copy(row, "image", &TouchShip, "held.image");
	row.cells.c0 = TouchShip.held.count;
	row.cells.c1 = TouchShip.held.weight;
	row.selected = true;
}

// The chosen good in the dock: what it is, what of it is in the hold.
void TouchShip_Chosen(aref view, string id, aref good, string pack)
{
	aref chosen;
	makearef(chosen, view.chosen);
	object plain = {id = id, name = good.label, image = "", text = "", described = false, sides = ""};
	CopyAttributes(chosen, &plain);
	TouchLib_Copy(chosen, "image", good, "image");
	aref facts;
	makearef(facts, chosen.facts);
	string before = "";
	if (id == "open" && CheckAttribute(view, "load.before")) before = view.load.before;
	if (before == "")
	{
		TouchLib_Fact(facts, "weight", good.weight + TouchShip.unit, "");
		if (pack != "") TouchLib_Fact(facts, "", pack, "");
		return;
	}
	// while an amount is set: what a pack frees and what becomes of the hold's load
	if (pack != "") TouchLib_Fact(facts, "weight", pack, "");
	string load = view.load.label + " " + before + view.load.text + view.load.rest;
	string tone = "";
	if (sti(view.load.low)) tone = "danger";
	TouchLib_Fact(facts, "capacity", load, tone);
}

// The open good's amount: what stays in the hold.
void TouchShip_Amount(aref game, aref view)
{
	int total = sti(game.drop.total);
	int dropping = sti(game.drop.dropping);
	string summary = "";
	if (dropping > 0) summary = "−" + TouchLib_Thousands(dropping);
	object q = {value = total - dropping, min = 0, max = total, label = UiText("ship.in_hold"), summary = summary,
	            all = false, disabled = !sti(game.drop.can)};
	aref to;
	makearef(to, view.deal);
	CopyAttributes(to, &q);
}

// The good shown while no window is open: the last one the player had, else the first.
int TouchShip_Good(aref game)
{
	if (CheckAttribute(&TouchShip, "good"))
	{
		int k = TouchLib_Find(game, "goods", "key", TouchShip.good);
		if (k >= 0) return k;
	}
	if (TouchLib_Count(game, "goods") == 0) return -1;
	return 0;
}

void TouchShip_Cargo(aref game, aref view)
{
	bool open = CheckAttribute(game, "drop");
	int k;
	aref good;
	if (!open) DeleteAttribute(&TouchShip, "held");
	if (open && !CheckAttribute(&TouchShip, "held"))
	{
		// The window just opened: its good's row as it is now, before an amount is set.
		for (k = 0; k < TouchLib_Count(game, "goods"); k++)
		{
			good = TouchLib_Item(game, "goods", k);
			if (good.label == game.drop.label)
			{
				object held = {label = good.label, index = k, pack = TouchShip_Pack(game, good), count = good.count,
				               weight = good.weight};
				aref to;
				makearef(to, TouchShip.held);
				CopyAttributes(to, &held);
				TouchLib_Copy(&TouchShip, "held.image", good, "image");
				TouchShip.good = good.key;
				aref capacity = TouchShip_Figure(game, "capacity");
				if (CheckAttribute(capacity, "now")) TouchShip.held.capacity = capacity.now;
			}
		}
		if (!CheckAttribute(&TouchShip, "held")) UiError("ship: the overboard window is open on " + game.drop.label + ", which the hold does not list");
	}
	view.list.label = UiText("ship.goods");
	view.list.cols.c0.label = game.heads.count; // a window may write no heads
	if (game.heads.count == "") view.list.cols.c0.label = UiText("ship.in_hold");
	view.list.cols.c0.icon = "";
	view.list.cols.c1.label = game.heads.weight;
	if (game.heads.weight == "") view.list.cols.c1.label = UiText("items.weight");
	view.list.cols.c1.icon = "";
	aref rows;
	makearef(rows, view.list.rows);
	int shown = -1;
	if (!open) shown = TouchShip_Good(game);
	bool listed = false;
	for (k = 0; k < TouchLib_Count(game, "goods"); k++)
	{
		good = TouchLib_Item(game, "goods", k);
		if (open && !listed && k == sti(TouchShip.held.index) && good.label != TouchShip.held.label)
		{
			TouchShip_Open(rows);
			listed = true;
		}
		if (open && good.label == TouchShip.held.label)
		{
			TouchShip_Open(rows);
			listed = true;
			continue;
		}
		aref row = TouchLib_Add(rows, "r");
		row.id = good.key;
		row.name = good.label;
		row.image = "";
		TouchLib_Copy(row, "image", good, "image");
		row.cells.c0 = good.count;
		row.cells.c1 = good.weight;
		row.selected = k == shown;
	}
	if (open && !listed) TouchShip_Open(rows);
	if (view.empty == "" && TouchLib_Count(game, "goods") == 0 && !open) view.empty = UiText("ship.no_cargo");
	TouchLib_Copy(view, "facts", game, "facts");
	UiOn("goods", "row");
	TouchShip_Load(game, view);
	aref actions, from2;
	makearef(actions, view.cargoActions);
	if (!open)
	{
		if (shown < 0) return;
		good = TouchLib_Item(game, "goods", shown);
		TouchShip_Chosen(view, good.key, good, TouchShip_Pack(game, good));
		object offer = {can = good.can, reason = ""};
		aref choose = TouchLib_Button(actions, "goods-open", UiText("ship.overboard"), "secondary", &offer);
		choose.hold = false;
		return;
	}
	makearef(good, TouchShip.held);
	TouchShip_Chosen(view, "open", good, good.pack);
	TouchShip_Amount(game, view);
	UiOn("goods", "change");
	UiOn("goods", "commit");
	if (CheckAttribute(game, "drop.mine"))
	{
		makearef(from2, game.drop.mine);
		aref mine = TouchLib_Button(actions, "goods-mine", from2.label, "secondary", from2);
		mine.hold = false;
	}
	int dropping = sti(game.drop.dropping);
	string label = UiText("ship.overboard");
	if (dropping > 0) label += " " + dropping;
	makearef(from2, game.drop.ok);
	aref drop = TouchLib_Button(actions, "goods-drop", label, "danger", from2);
	drop.hold = true;
	drop.disabled = !sti(game.drop.ok.can) || dropping <= 0;
	// The window takes the back key: it closes, the ship screen stays.
	UiBackTo("window-close");
}

// The deadweight, with what the hold had when the open good's window opened.
void TouchShip_Load(aref game, aref view)
{
	aref capacity = TouchShip_Figure(game, "capacity");
	if (!CheckAttribute(capacity, "now")) return;
	int now = sti(capacity.now);
	int most = sti(capacity.most);
	if (most <= 0) return;
	object load = {label = capacity.label, before = "", text = TouchLib_Thousands(now), low = now > most,
	               value = TouchShip_Percent(now, most),
	               rest = " " + UiText("common.of") + " " + TouchLib_Thousands(most) + game.unit};
	aref to;
	makearef(to, view.load);
	CopyAttributes(to, &load);
	if (!CheckAttribute(game, "drop") || sti(game.drop.dropping) <= 0 || !CheckAttribute(&TouchShip, "held.capacity")) return;
	int before = sti(TouchShip.held.capacity);
	// A few light goods may weigh less than the unit the game counts the load in: then it has not changed.
	if (before != now) to.before = TouchLib_Thousands(before) + " › ";
}

// The game's question: its caption and text; the shares as their lines ("label: value"), in the groups the game
// parts with its rule of asterisks.
void TouchShip_Dialog(aref game, aref view)
{
	if (!CheckAttribute(game, "question")) return;
	aref question;
	makearef(question, game.question);
	aref dialog;
	makearef(dialog, view.dialog);
	dialog.kind = question.kind;
	dialog.title = question.title;
	dialog.text = question.text;
	if (question.kind == "shares")
	{
		dialog.title = UiText("ship.shares");
		aref groups;
		makearef(groups, dialog.groups);
		aref group = TouchLib_Add(groups, "g");
		aref items;
		makearef(items, group.items);
		for (int k = 0; k < TouchLib_Count(question, "lines"); k++)
		{
			aref line = TouchLib_Item(question, "lines", k);
			string text = TouchLib_Trim(line.text);
			if (TouchLib_StartsWith(text, "***"))
			{
				if (GetAttributesNum(items) > 0)
				{
					group = TouchLib_Add(groups, "g");
					makearef(items, group.items);
				}
				continue;
			}
			aref item = TouchLib_Add(items, "i");
			item.k = text;
			item.v = "";
			int colon = findSubStr(text, ":", 0);
			if (colon > 0)
			{
				item.k = TouchLib_Trim(TouchLib_Cut(text, 0, colon));
				item.v = TouchLib_AfterColon(text);
			}
		}
		if (GetAttributesNum(items) == 0) DeleteAttribute(groups, "g" + (GetAttributesNum(groups) - 1));
	}
	aref actions;
	makearef(actions, dialog.actions);
	aref close = TouchLib_Add(actions, "a");
	close.id = "dialog-close";
	close.label = UiText("common.cancel");
	close.variant = "quiet";
	if (question.kind == "message")
	{
		close.label = UiText("common.close");
		close.variant = "primary";
	}
	else
	{
		aref accept;
		makearef(accept, question.accept);
		if (accept.label != "") TouchLib_Button(actions, "dialog-accept", accept.label, "primary", accept);
	}
	UiOn("dialog-close", "");
	UiModal("dialog", "dialog-close");
}

void TouchShip_Sheet(aref game, aref view)
{
	if (!CheckAttribute(game, "cannons")) return;
	aref cannons;
	makearef(cannons, game.cannons);
	aref sheet;
	makearef(sheet, view.sheet);
	sheet.title = cannons.title;
	string limit = "";
	if (CheckAttribute(game, "guns.caliber"))
		limit = UiText("ship.caliber") + " " + TouchLib_GunsUpTo(game.guns.caliber, game.guns.most);
	sheet.subtitle = limit;
	if (cannons.fitted != "")
	{
		sheet.subtitle = UiText("ship.guns_fitted") + " " + cannons.fitted;
		if (limit != "") sheet.subtitle = sheet.subtitle + " · " + limit;
	}
	sheet.calibres.label = cannons.stock.label;
	sheet.calibres.count = cannons.stock.count;
	sheet.calibres.empty = UiText("ship.no_spare_guns");
	aref rows;
	makearef(rows, sheet.calibres.rows);
	// «Fit all» fits the calibre picked in the game's table, else the fitted one again.
	string picked = cannons.fitted;
	for (int k = 0; k < TouchLib_Count(cannons, "calibres"); k++)
	{
		aref calibre = TouchLib_Item(cannons, "calibres", k);
		if (sti(calibre.selected)) picked = calibre.label;
		aref row = TouchLib_Add(rows, "r");
		row.id = calibre.key;
		row.cells.c0.text = calibre.label;
		row.cells.c0.sub = calibre.sub;
		TouchLib_Copy(row, "cells.c0.image", calibre, "image");
		row.cells.c1 = calibre.count;
		row.selected = calibre.selected;
	}
	UiOn("cannons-stock", "row");
	aref sides;
	makearef(sides, sheet.sides);
	for (int s = 0; s < TouchLib_Count(cannons, "sides"); s++)
	{
		aref side = TouchLib_Item(cannons, "sides", s);
		int now = sti(side.now);
		int most = sti(side.most);
		int ports = most;
		if (now > ports) ports = now;
		aref at = TouchLib_Add(sides, "s");
		at.id = "guns-" + side.key;
		string named = UiText("yard." + side.key);
		if (side.text != "") named = side.text; // the game's words of a side name it
		at.name = named;
		object q = {value = now, min = 0, max = ports, all = false,
		            disabled = most <= 0 || !sti(side.can)};
		q.steps.s0 = 1;
		aref to;
		makearef(to, at.q);
		CopyAttributes(to, &q);
		UiOn(at.id, "change");
		UiOn(at.id, "commit");
	}
	// A place takes the guns chosen in the hold: without any there only what stands on it can be taken off.
	int stock = TouchLib_Count(cannons, "calibres");
	aref places;
	makearef(places, sheet.places);
	for (int p = 0; p < TouchLib_Count(cannons, "places"); p++)
	{
		aref place = TouchLib_Item(cannons, "places", p);
		aref spot = TouchLib_Add(places, "p");
		spot.id = "place-" + place.key;
		spot.title = place.label;
		spot.text = place.text;
		if (place.text == "") spot.text = UiText("ship.no_guns_there");
		spot.count = place.now + " / " + place.most;
		spot.set = stock > 0 && sti(place.can);
		if (sti(spot.set)) UiOn(spot.id, "");
		spot.off.id = "unfit-" + place.key;
		spot.off.label = place.off.label;
		spot.off.disabled = !sti(place.off.can);
		spot.off.none = sti(place.now) <= 0;
		if (sti(place.now) > 0) UiOn(spot.off.id, "");
	}
	sheet.placesHint = "";
	if (stock > 0 && TouchLib_Count(cannons, "places") > 0)
	{
		if (sti(cannons.chosen)) sheet.placesHint = UiText("ship.place_guns");
		else sheet.placesHint = UiText("ship.choose_guns");
	}
	// What acts on the calibres stands under them, the way out under the sides.
	aref actions, from2;
	makearef(actions, sheet.stockActions);
	if (CheckAttribute(cannons, "fit"))
	{
		makearef(from2, cannons.fit);
		aref fit = TouchLib_Button(actions, "cannons-fit", from2.label, "secondary", from2);
		fit.sub = picked;
	}
	if (CheckAttribute(cannons, "remove"))
	{
		makearef(from2, cannons.remove);
		aref remove = TouchLib_Button(actions, "cannons-remove", from2.label, "secondary", from2);
		remove.sub = "";
	}
	if (CheckAttribute(cannons, "ok"))
	{
		makearef(from2, cannons.ok);
		makearef(actions, sheet.actions);
		TouchLib_Button(actions, "cannons-ok", from2.label, "primary", from2);
	}
	UiOn("sheet-close", "");
	UiModal("sheet", "sheet-close");
}

// The captain choice of a companion's ship, the shipyard's sheet: ✕, the scrim and back are the game's «Cancel».
void TouchShip_Captains(aref game, aref view)
{
	if (!CheckAttribute(game, "captains")) return;
	aref from, captains;
	makearef(from, game.captains);
	makearef(captains, view.captains);
	captains.title = from.title;
	TouchLib_Captains(from, captains);
	UiOn("captains-close", "");
	UiModal("captains", "captains-close");
}

// The squadron's ships in the header, none for a ship alone.
void TouchShip_Subject(aref game, aref view, int shown, bool open)
{
	aref ships;
	makearef(ships, game.ships);
	if (GetAttributesNum(ships) < 2) return;
	object people;
	for (int k = 0; k < GetAttributesNum(ships); k++)
	{
		aref ship = GetAttributeN(ships, k);
		aref person = TouchLib_Add(&people, "p");
		person.key = ship.key;
		person.label = ship.label;
		person.meta = "";
		person.image = "";
	}
	aref subject;
	makearef(subject, view.subject);
	TouchLib_Subject(subject, &people, shown, open);
	subject.title = UiText("ship.squadron");
	for (k = 0; k < TouchLib_Count(subject, "rows"); k++)
	{
		aref row = TouchLib_Item(subject, "rows", k);
		row.icon = "ship";
	}
	TouchLib_SubjectOn(&people, open);
}

int TouchShip_Shown(aref game)
{
	return TouchLib_Current(game, "ships", "ship: the squadron");
}

bool TouchShip_Window(aref game)
{
	return CheckAttribute(game, "drop") || CheckAttribute(game, "question") || CheckAttribute(game, "cannons") ||
	       CheckAttribute(game, "captains");
}

void TouchShip_Build()
{
	aref ui = GetEventData();
	if (ui.screen != "ship") return;
	if (UiFirst())
	{
		DeleteAttribute(&TouchShip, "");
		TouchShip.tab = "overview";
		TouchShip.open = false;
	}
	DeleteAttribute(&TouchShip, "game");
	aref game;
	makearef(game, TouchShip.game);
	TouchAdpShip_State(ui, game);
	TouchShip.unit = game.unit;
	// A squadron ship tapped on the world map opened the screen: the game shows that one.
	object asked;
	if (UiTake("ship", &asked))
	{
		int position = sti(asked.position);
		int count = TouchLib_Count(game, "ships");
		if (position < 0 || (position >= count && !(count == 0 && position == 0)))
			UiError("ship: the HUD asks for squadron ship " + position + " of " + count);
		if (count > 0)
		{
			aref wanted = TouchLib_Item(game, "ships", position);
			if (!sti(wanted.selected))
			{
				TouchAdpShip_Ship(ui, position);
				UiHold();
			}
		}
	}
	// A good tapped while another's window was open: it opens once the game closed that one.
	if (CheckAttribute(&TouchShip, "reopen") && !CheckAttribute(game, "drop"))
	{
		string key = TouchShip.reopen;
		DeleteAttribute(&TouchShip, "reopen");
		for (int g = 0; g < TouchLib_Count(game, "goods"); g++)
		{
			aref good = TouchLib_Item(game, "goods", g);
			if (good.key == key && sti(good.can))
			{
				TouchAdpShip_Good(ui, g);
				UiHold();
			}
		}
	}
	DeleteAttribute(&TouchShip_View, "");
	aref view;
	makearef(view, TouchShip_View);
	view.title = game.title;
	aref sections;
	makearef(sections, game.sections);
	TouchLib_SectionHead(view, &TouchShip_Header, "ship", sections);
	string tab = TouchShip.tab;
	aref tabs;
	makearef(tabs, view.tabs);
	object ids = {t0 = "overview", t1 = "crew", t2 = "cargo"};
	for (int t = 0; t < 3; t++)
	{
		string id = GetAttributeValue(GetAttributeN(&ids, t));
		aref at = TouchLib_Add(tabs, "t");
		at.id = id;
		at.label = UiText("ship.tab_" + id);
		at.selected = id == tab;
	}
	view.tab = tab;
	UiOn("header-tabs", "select");
	TouchShip_Subject(game, view, TouchShip_Shown(game), sti(TouchShip.open));
	view.empty = "";
	if (!CheckAttribute(game, "ship")) view.empty = UiText("ship.no_ship");
	if (tab == "overview") TouchShip_Overview(game, view);
	if (tab == "crew") TouchShip_Crew(game, view);
	if (tab == "cargo") TouchShip_Cargo(game, view);
	TouchShip_Dialog(game, view);
	TouchShip_Sheet(game, view);
	TouchShip_Captains(game, view);
	UiOn("header-back", "");
	UiOn("window-close", "");
	UiShow(view);
}

void TouchShip_Tap()
{
	aref ui = GetEventData();
	if (ui.screen != "ship") return;
	string id = GetEventData(), verb = GetEventData(), value = GetEventData();
	aref game;
	makearef(game, TouchShip.game);
	bool window = TouchShip_Window(game);
	if (id == "header" && verb == "section")
	{
		if (!TouchLib_SectionTap(&TouchShip_Header, &TouchShip_View, "ship", value)) return;
		TouchAdpShip_Section(ui, value);
		UiHold();
		return;
	}
	if (id == "header-back" || id == "window-close" || id == "dialog-close" || id == "sheet-close" ||
	    id == "captains-close")
	{
		if (window) { TouchAdpShip_Close(ui); UiHold(); return; }
		if (id == "header-back") TouchAdpShip_Leave(ui);
		return;
	}
	if (id == "header-tabs")
	{
		if (value == TouchShip.tab) return;
		TouchShip.tab = value;
		if (window) { TouchAdpShip_Close(ui); UiHold(); return; }
		// The game shows its hold on a page of its own: the cargo comes with its answer.
		if (value == "cargo" && sti(game.holdPage)) { TouchAdpShip_Hold(ui); UiHold(); return; }
		UiRebuild();
		return;
	}
	aref ships;
	makearef(ships, game.ships);
	int ship = TouchLib_SubjectTap(&TouchShip, id, verb, TouchShip_Shown(game), ships);
	if (ship >= 0)
	{
		if (window) { TouchAdpShip_Close(ui); UiHold(); return; }
		TouchAdpShip_Ship(ui, ship);
		UiHold();
		return;
	}
	if (id == "header" || TouchLib_StartsWith(id, "header-subject")) return;
	if (id == "ship-rename") { TouchAdpShip_Rename(ui, UiText("ship.rename")); return; }
	if (id == "ship-about")
	{
		object about;
		TouchAdpShip_About(ui, &about);
		UiRead(about.title, about.text);
		return;
	}
	if (TouchLib_StartsWith(id, "trait-"))
	{
		aref read = TouchLib_Item(game, "traits", UiAmount(TouchLib_Cut(id, 6, strlen(id)), "a trait"));
		UiRead(read.name, read.body);
		return;
	}
	if (id == "goods" && verb == "row")
	{
		// A row is its good's key; "open" is the good whose window is open.
		string key = value;
		if (value == "open") key = "";
		if (window)
		{
			// The window holds the list: another good opens once the game closed it.
			if (key != "") TouchShip.reopen = key;
			TouchAdpShip_Close(ui);
			UiHold();
			return;
		}
		int g = TouchLib_Find(game, "goods", "key", key);
		if (g < 0) return; // the good tapped is no longer in the hold
		aref good = TouchLib_Item(game, "goods", g);
		TouchShip.good = key;
		if (!sti(good.can)) { UiRebuild(); return; }
		TouchAdpShip_Good(ui, g);
		UiHold();
		return;
	}
	if (id == "goods-open")
	{
		int shown = TouchShip_Good(game);
		if (shown < 0) return;
		TouchAdpShip_Good(ui, shown);
		UiHold();
		return;
	}
	if (id == "goods")
	{
		// The amount control shows what stays in the hold; the game's field takes what goes.
		int total = sti(game.drop.total);
		int keep = UiAmount(value, "the goods kept");
		if (keep < 0) keep = 0;
		if (keep > total) keep = total;
		if (total - keep == sti(game.drop.dropping)) { UiRebuild(); return; }
		TouchAdpShip_Drop(ui, total - keep);
		UiHold();
		return;
	}
	if (TouchLib_StartsWith(id, "place-"))
	{
		TouchAdpShip_PlaceSet(ui, TouchLib_Cut(id, 6, strlen(id)));
		UiHold();
		return;
	}
	if (TouchLib_StartsWith(id, "unfit-"))
	{
		TouchAdpShip_PlaceOff(ui, TouchLib_Cut(id, 6, strlen(id)));
		UiHold();
		return;
	}
	if (TouchLib_StartsWith(id, "guns-"))
	{
		string key = TouchLib_Cut(id, 5, strlen(id));
		for (int s = 0; s < TouchLib_Count(game, "cannons.sides"); s++)
		{
			aref side = TouchLib_Item(game, "cannons.sides", s);
			if (side.key == key)
			{
				int guns = UiAmount(value, "the guns of a side");
				if (guns == sti(side.now)) { UiRebuild(); return; }
				TouchAdpShip_Side(ui, s, guns);
				UiHold();
				return;
			}
		}
		UiError("ship: no side " + key);
	}
	if (id == "cannons-stock")
	{
		int c = TouchLib_Find(game, "cannons.calibres", "key", value);
		if (c < 0) return; // the guns tapped are no longer in the hold
		aref calibre = TouchLib_Item(game, "cannons.calibres", c);
		if (sti(calibre.selected) || !sti(calibre.can)) return;
		TouchAdpShip_Calibre(ui, c);
		UiHold();
		return;
	}
	if (TouchLib_StartsWith(id, "candidate-"))
	{
		int person = TouchLib_Find(game, "captains.candidates", "key", TouchLib_Cut(id, 10, strlen(id)));
		if (person < 0) return; // the captain tapped is no longer listed
		aref chosen = TouchLib_Item(game, "captains.candidates", person);
		if (sti(chosen.selected)) return;
		TouchAdpShip_Candidate(ui, person);
		UiHold();
		return;
	}
	if (id == "ship-guns") TouchAdpShip_Guns(ui);
	else if (id == "ship-captain") TouchAdpShip_Recaptain(ui);
	else if (id == "sheet-ok") TouchAdpShip_Appoint(ui);
	else if (id == "ship-exchange") TouchAdpShip_Exchange(ui);
	else if (id == "crew-shares") TouchAdpShip_Shares(ui);
	else if (id == "crew-morale") TouchAdpShip_Morale(ui);
	else if (id == "crew-training") TouchAdpShip_Training(ui);
	else if (id == "dialog-accept") TouchAdpShip_Accept(ui);
	else if (id == "goods-drop") TouchAdpShip_Overboard(ui);
	else if (id == "goods-mine") TouchAdpShip_Mine(ui);
	else if (id == "cannons-fit") TouchAdpShip_Fit(ui);
	else if (id == "cannons-remove") TouchAdpShip_RemoveGuns(ui);
	else if (id == "cannons-ok") TouchAdpShip_GunsOk(ui);
	else UiError("ship: no tap of " + id);
	UiHold();
}

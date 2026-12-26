// SPDX-License-Identifier: GPL-3.0-only
// Shipyard: one list on the left, our ships (each with what the yard pays for it, one free place) over the yard's
// offers; beside it the ship being looked at, her picture and name, and her figures: ours as they are, an offer's with
// how far each is from our ship's, over what can be done with her; the game's windows (its question before a deal, the
// repair, the captain, the guns) as sheets (pack screen s-shipyard). A deal is the game's button, held: the game asks
// its question with the price and the hold has answered it with the game's own ok where it names the sum the button
// did; any other question is shown.

#event_handler("UiBuild", "TouchShipyard_Build");
#event_handler("UiTap", "TouchShipyard_Tap");

// The adapter's state of the last build and the view. Kept across the builds: the figures our ships had when they were
// on the card (own.<place>), the place whose ship an offer is compared with (against), the offer looked at last
// (looked), what was chosen for an empty card (sought), the repair window's parts as it opened (floor.<part>), the
// deal held and not yet asked about (held: "buy", "sell") and the sum its button named (stated).
object TouchShipyard;
object TouchShipyard_View;

void TouchShipyard_Build()
{
	aref ui = GetEventData();
	if (ui.screen != "shipyard") return;
	if (UiFirst())
	{
		DeleteAttribute(&TouchShipyard, "");
		TouchShipyard.against = "";
		TouchShipyard.looked = "";
		TouchShipyard.sought = "";
		TouchShipyard.opened = false;
	}
	aref game;
	makearef(game, TouchShipyard.game);
	TouchAdpShipyard_State(ui, game);
	aref view;
	makearef(view, TouchShipyard_View);
	DeleteAttribute(view, "");
	view.title = game.title;
	if (view.title == "") view.title = UiText("yard.title");
	view.subject = "";
	view.stats = "";
	if (game.money != "")
	{
		aref stats;
		makearef(stats, view.stats);
		aref purse = TouchLib_Stat(stats, "", TouchLib_Quantity(game.money), "money");
		purse.tone = "gold";
	}
	TouchShipyard_Fleet(game, view);
	TouchShipyard_Offers(game, view);
	view.detail = "";
	view.empty = "";
	bool sent = true;
	if (TouchShipyard_Taken(game)) sent = TouchShipyard_Fill(ui, game);
	if (CheckAttribute(game, "card")) TouchShipyard_Detail(game, view);
	else if (!sent)
	{
		view.empty = UiText("yard.empty_slot");
		int chosen = TouchShipyard_Chosen(game);
		if (chosen >= 0)
		{
			aref ship = TouchLib_Item(game, "fleet", chosen);
			if (!sti(ship.free)) view.empty = ship.label;
		}
	}
	view.sheet = "";
	bool answered = TouchShipyard_Held(ui, game);
	if (!answered && CheckAttribute(game, "window")) TouchShipyard_Sheet(game, view);
	else DeleteAttribute(&TouchShipyard, "floor");
	UiOn("header-back", "");
	TouchLib_Next(view, game);
	UiShow(view);
}

// The game deals with the place it holds, which it takes from the list a frame after the choice and only while nothing
// else is chosen: until then no offer is asked for and the shown frame stays (no model tells of it: built again).
bool TouchShipyard_Taken(aref game)
{
	if (sti(game.taken)) return true;
	string answer = UiAnswer();
	if (answer == "late") return false; // (its deals stay dimmed)
	if (answer == "") UiHold();
	UiRebuild();
	UiAwait();
	return false;
}

// The card is never left without a ship while there is one to look at: opened on a place without a ship it takes our
// first ship (what the offers are compared with), else the first offer; with a free place chosen, the offer looked at
// last. Each is asked for once: true while the game answers, the shown frame staying until then.
bool TouchShipyard_Fill(aref ui, aref game)
{
	if (CheckAttribute(game, "card"))
	{
		TouchShipyard.opened = true;
		TouchShipyard.sought = "";
		int offer = TouchLib_Selected(game, "offers");
		if (offer >= 0) TouchShipyard.looked = TouchShipyard_Key(game, "offers", offer);
		return false;
	}
	if (CheckAttribute(game, "window")) return false;
	int k = -1;
	string list = "fleet";
	if (!sti(TouchShipyard.opened)) k = TouchLib_Find(game, "fleet", "owned", "1");
	if (k < 0)
	{
		list = "offers";
		k = TouchLib_Find(game, "offers", "key", TouchShipyard.looked);
		if (k < 0) k = TouchLib_Find(game, "offers", "can", "1");
	}
	if (k < 0) return false;
	string key = list + " " + TouchShipyard_Key(game, list, k);
	if (TouchShipyard.sought != key)
	{
		TouchShipyard.sought = key;
		if (list == "fleet") TouchAdpShipyard_Fleet(ui, k);
		else TouchAdpShipyard_Offer(ui, k);
		UiHold();
	}
	else if (UiAnswer() != "waiting") return false;
	UiAwait();
	return true;
}

string TouchShipyard_Key(aref game, string list, int k)
{
	aref entry = TouchLib_Item(game, list, k);
	return entry.key;
}

// The game's question about the deal just held, with the sum its button named: answered with its ok in this build
// (true), not shown. The hold lapses once its press is answered without that question.
bool TouchShipyard_Held(aref ui, aref game)
{
	if (!CheckAttribute(&TouchShipyard, "held")) return false;
	string held = TouchShipyard.held;
	bool asked = CheckAttribute(game, "window") && game.window.kind == "confirm";
	if (asked && game.window.deal == held && sti(game.window.ok.can) && TouchShipyard_Stated(game.window.text))
	{
		DeleteAttribute(&TouchShipyard, "held");
		TouchAdpShipyard_Ok(ui);
		UiAwait();
		return true;
	}
	if (asked || UiAnswer() != "waiting") DeleteAttribute(&TouchShipyard, "held");
	return false;
}

// Whether the game's question names the sum the held button did.
bool TouchShipyard_Stated(string question)
{
	string stated = TouchShipyard.stated;
	if (!UiHasAmount(stated) || !UiHasAmount(question)) return false;
	return UiAmount(stated, "the held deal's sum") == UiAmount(question, "the sum the game asks about");
}

int TouchShipyard_Chosen(aref game)
{
	return TouchLib_Current(game, "fleet", "shipyard: our ships");
}

// Our ships and one free place: the chosen one where it is free, else the first. While the card shows an offer our
// chosen ship is not the one looked at (the game's yard is on top): the offer is marked, and the place it goes to says so.
void TouchShipyard_Fleet(aref game, aref view)
{
	bool onOffer = CheckAttribute(game, "card") && sti(game.card.offer);
	int chosen = TouchShipyard_Chosen(game);
	int place = -1;
	for (int k = 0; k < TouchLib_Count(game, "fleet"); k++)
	{
		aref ship = TouchLib_Item(game, "fleet", k);
		if (sti(ship.free) && (place < 0 || k == chosen)) place = k;
	}
	aref fleet;
	makearef(fleet, view.fleet);
	view.buyout = "";
	for (k = 0; k < TouchLib_Count(game, "fleet"); k++)
	{
		ship = TouchLib_Item(game, "fleet", k);
		bool free = sti(ship.free);
		if (free && k != place) continue;
		string id = "fleet-" + ship.key;
		object row = {id = id, title = ship.label, meta = ship.meta, metaTone = "", value = TouchShipyard_Price(ship.value),
		              image = "", icon = "ship", selected = sti(ship.selected) && !onOffer,
		              disabled = CheckAttribute(game, "window")};
		// (a ship already looked at needs no choosing: she is not dimmed for it)
		if (!sti(ship.can) && !sti(ship.selected)) row.disabled = true;
		if (free)
		{
			row.title = UiText("yard.empty_slot");
			row.icon = "plus";
		}
		if (onOffer && k == chosen)
		{
			row.metaTone = "gold";
			row.meta = UiText("yard.goes_here");
			if (sti(ship.owned)) row.meta = UiText("yard.traded_in");
		}
		aref at = TouchLib_Add(fleet, "f");
		CopyAttributes(at, &row);
		aref image;
		makearef(image, ship.image);
		if (GetAttributesNum(image) > 0)
		{
			aref to;
			makearef(to, at.image);
			CopyAttributes(to, image);
		}
		if (ship.value != "") view.buyout = UiText("yard.buyout");
		UiOn(id, "");
	}
	if (GetAttributesNum(fleet) == 0) view.fleet = "";
}

void TouchShipyard_Offers(aref game, aref view)
{
	aref offers;
	makearef(offers, view.offers);
	for (int k = 0; k < TouchLib_Count(game, "offers"); k++)
	{
		aref offer = TouchLib_Item(game, "offers", k);
		string id = "offer-" + offer.key;
		// her name stands with her picture
		object row = {id = id, title = offer.type, meta = offer.guns, value = TouchShipyard_Price(offer.value), image = "",
		              selected = offer.selected, disabled = !sti(offer.can) || CheckAttribute(game, "window"),
		              reason = offer.reason};
		if (offer.meta != "" && offer.guns != "") row.meta = row.meta + " · ";
		if (offer.meta != "") row.meta = row.meta + UiText("yard.class") + " " + offer.meta;
		aref at = TouchLib_Add(offers, "o");
		CopyAttributes(at, &row);
		aref image;
		makearef(image, offer.image);
		if (GetAttributesNum(image) > 0)
		{
			aref to;
			makearef(to, at.image);
			CopyAttributes(to, image);
		}
		UiOn(id, "");
	}
	view.noOffers = "";
	if (GetAttributesNum(offers) == 0)
	{
		view.offers = "";
		view.noOffers = UiText("yard.no_ships");
	}
}

// A price as the game writes it, its digits grouped.
string TouchShipyard_Price(string text)
{
	if (!UiHasAmount(text)) return text;
	return TouchLib_Grouped(text);
}

// What a deal's button says under its word: the guns' as the screens write them, a price grouped.
string TouchShipyard_Deal(aref deal)
{
	if (deal.key == "guns") return TouchLib_Guns(deal.sub);
	return TouchShipyard_Price(deal.sub);
}

// The sum of an exchange, which way it goes said in words.
string TouchShipyard_Total(string total)
{
	if (!UiHasAmount(total)) return total;
	int sum = UiAmount(total, "the sum of the exchange");
	if (sum < 0) return UiFill(UiText("yard.gives_back"), TouchLib_Thousands(-sum));
	return UiFill(UiText("yard.to_pay"), TouchLib_Thousands(sum));
}

// The card: her name, type and class, her figures and her deals.
void TouchShipyard_Detail(aref game, aref view)
{
	aref card;
	makearef(card, game.card);
	aref detail;
	makearef(detail, view.detail);
	detail.title = card.name;
	detail.sub = card.type;
	if (card.rank != "") detail.sub = detail.sub + " · " + UiText("yard.class") + " " + card.rank;
	detail.about = card.text != "";
	if (card.text != "")
	{
		UiOn("ship-about", "");
		UiOn("ship-read", "");
	}
	detail.image = "";
	TouchLib_Copy(detail, "image", card, "image");
	// her own traits, a name each, the game's words read on a tap
	aref traits;
	makearef(traits, detail.traits);
	for (int n = 0; n < TouchLib_Count(card, "traits"); n++)
	{
		aref trait = TouchLib_Item(card, "traits", n);
		aref shown = TouchLib_Add(traits, "t");
		shown.id = "trait-" + n;
		shown.label = trait.name;
		TouchLib_Copy(shown, "image", trait, "image");
		UiOn(shown.id, "");
		UiOn("read-" + shown.id, "");
	}
	if (GetAttributesNum(traits) == 0) detail.traits = "";
	int chosen = TouchShipyard_Chosen(game);
	bool offer = sti(card.offer);
	detail.compared = "";
	string against = "p" + chosen;
	if (offer) against = TouchShipyard_Against(game, chosen);
	else
	{
		aref ours = TouchLib_Item(game, "fleet", chosen);
		TouchShipyard.against = against;
		DeleteAttribute(&TouchShipyard, "own." + against);
		TouchShipyard.own.(against).label = ours.label;
	}
	if (offer && against != "") detail.compared = UiFill(UiText("yard.compared"), TouchShipyard.own.(against).label);
	aref facts;
	makearef(facts, detail.facts);
	int best = -1;
	if (offer) best = TouchLib_Find(card, "facts", "key", "MaxSpeed");
	for (int k = 0; k < TouchLib_Count(card, "facts"); k++)
	{
		aref fact = TouchLib_Item(card, "facts", k);
		string key = fact.key;
		if (!offer) TouchShipyard.own.(against).(key) = fact.value;
		// a ship for sale is whole and lies empty: her sails say nothing, and her best speed is her speed
		if (offer && key == "Sails") continue;
		if (key == "Speed" && best >= 0) continue;
		if (k == best)
		{
			int speed = TouchLib_Find(card, "facts", "key", "Speed");
			if (speed >= 0)
			{
				aref plain = TouchLib_Item(card, "facts", speed);
				fact.label = plain.label;
			}
		}
		if (offer) TouchShipyard_Figure(facts, fact, true, against);
		else TouchShipyard_Figure(facts, fact, false, "");
	}
	if (GetAttributesNum(facts) == 0) detail.facts = "";
	TouchShipyard_Deals(game, detail);
}

// What the deal does with our place: our ship traded in and what the yard pays for her, or a free place taken. Then what
// can be done with the card's ship; buying is the screen's one plate, for our ship her repair while she needs one.
void TouchShipyard_Deals(aref game, aref detail)
{
	detail.deal = "";
	int chosen = TouchShipyard_Chosen(game);
	if (sti(game.card.offer) && chosen >= 0)
	{
		// (a captain without a ship simply gets her)
		aref ship = TouchLib_Item(game, "fleet", chosen);
		if (sti(ship.owned))
		{
			detail.deal.k = UiFill(UiText("yard.for_ship"), ship.label);
			detail.deal.v = TouchShipyard_Price(game.card.tradeIn);
		}
		if (sti(ship.free))
		{
			detail.deal.k = UiText("yard.to_free");
			detail.deal.v = "";
		}
	}
	aref actions;
	makearef(actions, detail.actions);
	for (int k = TouchLib_Count(game, "deals") - 1; k >= 0; k--)
	{
		aref deal = TouchLib_Item(game, "deals", k);
		string id = deal.key;
		object action = {id = id, label = deal.label, sub = TouchShipyard_Deal(deal), variant = "secondary",
		                 hold = id == "buy" || id == "sell",
		                 disabled = !sti(deal.can) || !sti(game.taken) || CheckAttribute(game, "window"),
		                 reason = deal.reason, busy = UiPending(id)};
		if (id == "repair" && sti(deal.can)) action.variant = "primary";
		if (id == "buy")
		{
			action.id = "primary";
			action.variant = "primary";
			action.busy = UiPending("primary");
			if (game.card.total != "") action.sub = TouchShipyard_Total(game.card.total);
		}
		aref at = TouchLib_Add(actions, "a");
		CopyAttributes(at, &action);
		UiOn(action.id, "");
	}
	if (GetAttributesNum(actions) == 0) detail.actions = "";
}

// The ship of ours an offer is compared with, as the place its figures are kept under: the one it is traded in for, else
// the one looked at last, "" while none of ours has been on the card.
string TouchShipyard_Against(aref game, int chosen)
{
	string place = TouchShipyard.against;
	if (chosen >= 0)
	{
		aref ship = TouchLib_Item(game, "fleet", chosen);
		if (sti(ship.owned)) place = "p" + chosen;
	}
	if (place == "" || !CheckAttribute(&TouchShipyard, "own." + place)) return "";
	int k = sti(TouchLib_Cut(place, 1, strlen(place)));
	if (k >= TouchLib_Count(game, "fleet")) return "";
	aref ours = TouchLib_Item(game, "fleet", k);
	if (!sti(ours.owned) || ours.label != TouchShipyard.own.(place).label) return "";
	return place;
}

// A figure of the card: what it is now and of how much, for an offer her most (nothing of hers is used up) with how far
// it is from our ship's.
void TouchShipyard_Figure(aref facts, aref fact, bool offer, string against)
{
	object larger = {Hull = true, Speed = true, MaxSpeed = true, Maneuver = true, Capacity = true, Crew = true,
	                 sCannons = true};
	string key = fact.key;
	string text = TouchLib_Trim(fact.value);
	string now = text;
	string rest = "";
	int slash = findSubStr(text, "/", 0);
	bool guns = TouchLib_IsGuns(text);
	if (guns && key == "CannonType") now = TouchLib_Guns(text);
	else if (guns && key == "sCannons")
	{
		now = TouchLib_GunsLimit(text);
		if (TouchLib_Last(text) == 0) now = UiText("yard.no_guns");
	}
	else if (slash >= 0)
	{
		now = TouchLib_Bare(TouchLib_Cut(text, 0, slash));
		string most = TouchLib_Bare(TouchLib_Cut(text, slash + 1, strlen(text)));
		int colon = findSubStr(now, ":", 0);
		if (key == "AgainstWind") now += "°"; // the best course to the wind, then the other end of the scale
		else if (offer)
		{
			// "0 : 9 / 44": aboard : the least / the most
			if (colon >= 0) rest = UiFill(UiText("yard.crew_least"), TouchLib_Trim(TouchLib_Cut(now, colon + 1, strlen(now))));
			now = most;
		}
		else
		{
			if (colon >= 0) now = TouchLib_Trim(TouchLib_Cut(now, 0, colon));
			rest = UiText("common.of") + " " + TouchLib_Quantity(most);
		}
	}
	object figure = {k = TouchLib_ShipFigureLabel(key, fact.label), icon = TouchLib_ShipFigureIcon(key), v = TouchLib_Quantity(now), rest = rest, low = false, d = "", dTone = ""};
	if (figure.icon == "") figure.icon = "ship";
	if ((key == "Hull" || key == "Sails") && slash >= 0) figure.low = TouchLib_Last(now) < TouchLib_Last(text) / 2.0;
	if (against != "" && CheckAttribute(&larger, key) && CheckAttribute(&TouchShipyard, "own." + against + "." + key))
	{
		string ours = TouchShipyard.own.(against).(key);
		figure.d = TouchLib_Difference(text, ours);
		if (figure.d != "")
		{
			figure.dTone = "danger";
			if (TouchLib_Last(text) > TouchLib_Last(ours)) figure.dTone = "ok";
		}
	}
	aref at = TouchLib_Add(facts, "f");
	CopyAttributes(at, &figure);
}

void TouchShipyard_Sheet(aref game, aref view)
{
	aref window;
	makearef(window, game.window);
	aref sheet;
	makearef(sheet, view.sheet);
	sheet.kind = window.kind;
	sheet.title = window.title;
	sheet.closable = true;
	sheet.width = 420;
	aref actions;
	makearef(actions, sheet.actions);
	if (window.kind == "confirm")
	{
		sheet.closable = false;
		sheet.text = window.text;
		sheet.width = 400;
		TouchShipyard_Button(actions, "sheet-cancel", window.cancel.label, "", "quiet", window, "cancel");
		TouchShipyard_Button(actions, "sheet-ok", window.ok.label, "", "primary", window, "ok");
	}
	if (window.kind == "repair") TouchShipyard_Repair(window, sheet, actions);
	if (window.kind == "captain") TouchLib_Captains(window, sheet);
	if (window.kind == "guns")
	{
		sheet.kind = "cannons";
		sheet.subtitle = window.text;
		sheet.width = 480;
		TouchShipyard_Side(sheet, "bow", "yard.bow", window.bow);
		TouchShipyard_Side(sheet, "stern", "yard.stern", window.stern);
		TouchShipyard_Side(sheet, "port", "yard.port", window.port);
		TouchShipyard_Side(sheet, "starboard", "yard.starboard", window.starboard);
		// The deck plan lies in the middle band of its square picture (the game's window stretches it to 584 x 412).
		if (CheckAttribute(window, "plan.kind"))
		{
			if (window.plan.kind != "texture") UiError("shipyard: the deck plan is not a texture of the game");
			sheet.plan.texture = window.plan.image;
			sheet.plan.uv = "0,0.31,1,0.75";
		}
	}
	if (GetAttributesNum(actions) == 0) sheet.actions = "";
	UiOn("sheet-ok", "");
	UiOn("sheet-cancel", "");
	UiOn("sheet-close", "");
	UiModal("sheet", "sheet-close");
}

// A button of the sheet for the window's press `which` (ok, cancel, all).
void TouchShipyard_Button(aref actions, string id, string label, string sub, string variant, aref window, string which)
{
	aref press;
	makearef(press, window.(which));
	object button = {id = id, label = label, sub = sub, variant = variant, disabled = !sti(press.can),
	                 reason = press.reason, busy = UiPending(id)};
	aref at = TouchLib_Add(actions, "a");
	CopyAttributes(at, &button);
}

void TouchShipyard_Side(aref sheet, string side, string key, string value)
{
	sheet.(side).label = UiText(key);
	sheet.(side).value = value;
}

// The repair: each part on the whole 0…100 % from what it was when the window opened, or a check where the game repairs a
// part whole; the game's arrows stop where its purse does, and «Все», the price and the time are the game's.
void TouchShipyard_Repair(aref window, aref sheet, aref actions)
{
	sheet.width = 460;
	if (window.time != "") sheet.subtitle = window.time;
	bool ordered = false;
	aref parts;
	makearef(parts, sheet.parts);
	for (int k = 0; k < TouchLib_Count(window, "parts"); k++)
	{
		aref part = TouchLib_Item(window, "parts", k);
		string key = part.key;
		aref at = TouchLib_Add(parts, "p");
		at.id = key;
		at.label = part.label;
		at.on = false;
		at.disabled = false;
		at.state = "";
		at.price = "";
		at.q = "";
		UiOn(key, "change");
		if (sti(part.whole))
		{
			at.on = sti(part.amount) > 0;
			at.disabled = sti(part.sound);
			at.price = TouchShipyard_Price(part.price);
			at.state = part.state;
			if (sti(part.sound)) at.state = UiText("repair.sound");
			else if (sti(part.percent) >= 0) at.state = UiText("repair.now") + " " + TouchLib_Percent(sti(part.percent));
			if (sti(part.amount) > 0) ordered = true;
			continue;
		}
		if (!CheckAttribute(&TouchShipyard, "floor." + key)) TouchShipyard.floor.(key) = part.amount;
		int floor = sti(TouchShipyard.floor.(key));
		object q = {value = part.amount, min = 0, max = 100, floor = floor, unit = "%", summary = "-", label = part.label,
		            disabled = false};
		q.steps.s0 = 1;
		q.steps.s1 = 5;
		if (sti(part.amount) > floor)
		{
			ordered = true;
			q.summary = UiText("repair.now") + " " + TouchLib_Percent(floor);
		}
		aref to;
		makearef(to, at.q);
		CopyAttributes(to, &q);
		UiOn(key, "commit");
	}
	if (CheckAttribute(window, "all"))
	{
		TouchShipyard_Button(actions, "sheet-all", UiText("repair.full"), "", "secondary", window, "all");
		UiOn("sheet-all", "");
	}
	// named as the self repair names it (the game says «Ок»)
	TouchShipyard_Button(actions, "sheet-ok", UiText("repair.do"), TouchShipyard_Price(window.price), "primary",
	                     window, "ok");
	aref ok = GetAttributeN(actions, GetAttributesNum(actions) - 1);
	if (!ordered)
	{
		ok.disabled = true;
		ok.sub = "";
	}
}

void TouchShipyard_Tap()
{
	aref ui = GetEventData();
	if (ui.screen != "shipyard") return;
	string id = GetEventData(), verb = GetEventData(), value = GetEventData();
	aref game;
	makearef(game, TouchShipyard.game);
	if (id == "ship-about" || id == "ship-read") { UiRead(game.card.type, game.card.text); return; }
	if (TouchLib_StartsWith(id, "read-")) id = TouchLib_Cut(id, 5, strlen(id)); // the same over the figures
	if (TouchLib_StartsWith(id, "trait-"))
	{
		aref read = TouchLib_Item(game, "card.traits", UiAmount(TouchLib_Cut(id, 6, strlen(id)), "a trait"));
		// the game's text opens with the trait's name, which is the title here
		string words = read.text;
		if (TouchLib_StartsWith(words, read.name + TouchLib_Newline()))
			words = TouchLib_Trim(TouchLib_Cut(words, strlen(read.name) + strlen(TouchLib_Newline()), strlen(words)));
		UiRead(read.name, words);
		return;
	}
	if (id == "next") { TouchAdpShipyard_Next(ui); return; }
	bool open = CheckAttribute(game, "window");
	if (id == "header-back")
	{
		if (open) TouchAdpShipyard_Close(ui);
		else TouchAdpShipyard_Leave(ui);
		if (open) UiHold();
		return;
	}
	if (id == "sheet-ok") { TouchAdpShipyard_Ok(ui); UiHold(); return; }
	if (id == "sheet-cancel" || id == "sheet-close") { TouchAdpShipyard_Close(ui); UiHold(); return; }
	if (id == "sheet-all") { TouchAdpShipyard_RepairAll(ui); UiHold(); return; }
	string key = id;
	if (id == "primary") key = "buy";
	if (key == "repair" || key == "guns" || key == "buy" || key == "sell")
	{
		// A deal of the frame shown while the game takes another place is not carried over to that one.
		int d = TouchLib_Find(game, "deals", "key", key);
		if (d < 0 || !sti(game.taken) || open) return;
		TouchAdpShipyard_Deal(ui, key);
		// A held deal: the game asks its question, which the next build answers with the game's ok.
		if (key == "buy" || key == "sell")
		{
			aref deal = TouchLib_Item(game, "deals", d);
			TouchShipyard.held = key;
			TouchShipyard.stated = deal.sub;
			if (key == "buy" && game.card.total != "") TouchShipyard.stated = game.card.total;
		}
		UiHold();
		return;
	}
	// A part of the repair window by its key: the window's parts are the adapter's, in its order.
	int part = TouchLib_Find(game, "window.parts", "key", id);
	if (part >= 0)
	{
		aref at = TouchLib_Item(game, "window.parts", part);
		int amount = UiAmount(value, "the part's amount");
		if (sti(at.whole)) amount = amount * 100;
		if (amount == sti(at.amount)) { UiRebuild(); return; }
		TouchAdpShipyard_Repair(ui, part, amount);
		UiHold();
		return;
	}
	int k;
	if (TouchLib_StartsWith(id, "fleet-"))
	{
		// Rows by their identity: a row gone since the tapped frame ends the tap.
		k = TouchLib_Find(game, "fleet", "key", TouchLib_Cut(id, 6, strlen(id)));
		if (k < 0) return;
		aref ship = TouchLib_Item(game, "fleet", k);
		// Our chosen ship again while an offer is shown: the game's ProcessFrame takes the card back from the yard
		// when its scroll is chosen, so the same select is sent.
		if (sti(ship.selected) && !(CheckAttribute(game, "card") && sti(game.card.offer))) return;
		TouchShipyard.sought = "";
		TouchAdpShipyard_Fleet(ui, k);
		UiHold();
		return;
	}
	if (TouchLib_StartsWith(id, "offer-"))
	{
		k = TouchLib_Find(game, "offers", "key", TouchLib_Cut(id, 6, strlen(id)));
		if (k < 0) return;
		aref offer = TouchLib_Item(game, "offers", k);
		if (sti(offer.selected)) return;
		TouchAdpShipyard_Offer(ui, k);
		UiHold();
		return;
	}
	if (TouchLib_StartsWith(id, "candidate-"))
	{
		k = TouchLib_Find(game, "window.candidates", "key", TouchLib_Cut(id, 10, strlen(id)));
		if (k < 0) return; // the captain tapped is no longer listed
		aref person = TouchLib_Item(game, "window.candidates", k);
		if (sti(person.selected)) return;
		TouchAdpShipyard_Candidate(ui, k);
		UiHold();
		return;
	}
	UiError("shipyard: no tap of " + id);
}

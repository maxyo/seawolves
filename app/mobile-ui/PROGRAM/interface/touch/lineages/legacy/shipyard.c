// SPDX-License-Identifier: GPL-3.0-only
// The shipyard from the interface shipyard: our ships' scroll SHIPS_SCROLL (what shipyard.c FillShipsScroll writes of
// each place: its captain, class and price; a game that hides it with one ship shows that ship alone), the yard's
// TABLE_SHIPYARD, the card's figures TABLE_OTHER, the deals BUTTON_BUY / BUTTON_SELL / BUTTON_REPAIR, and the windows
// the game opens over them: its question (MSG_WINDOW, or the popup of the common question sets, with what a deal
// costs, a trade-in's difference included), REPAIR_WINDOW (amount arrows, or a check per part), the captain's
// OFFICERS_WINDOW, the guns' CANNONS_WINDOW and a look window (PAINT_*, as a question without a deal). A window is
// open while its nodes are in the model. data: title, money, caption, repairPrice (the candidates of the nodes of
// each). Implements contracts/shipyard.c.

void TouchAdpShipyard_State(aref ui, aref out)
{
	aref model = TouchLegLib_Model(ui);
	DeleteAttribute(out, "");
	out.title = TouchLib_Trim(TouchLegLib_Label(model, TouchLegLib_Exit(model, ui.data.title)));
	out.money = TouchLib_Trim(TouchLegLib_Label(model, TouchLegLib_Exit(model, ui.data.money)));
	TouchLegLib_Next(ui, model, out);
	aref fleet;
	makearef(fleet, out.fleet);
	string tradeIn = "";
	bool tradedIn = false;
	int k;
	if (CheckAttribute(model, "SHIPS_SCROLL"))
	{
		for (k = 0; k < TouchLib_Count(model, "SHIPS_SCROLL.rows"); k++)
		{
			aref ship = TouchLib_Add(fleet, "f");
			TouchLegShipyard_Place(TouchLib_Item(model, "SHIPS_SCROLL.rows", k), ship);
			if (sti(ship.selected) && sti(ship.owned))
			{
				// a scroll without prices: the window's line has our chosen ship's while the card shows it
				if (ship.value == "" && !TouchLegShipyard_Offered(model)) ship.value = TouchLegShipyard_Line(model);
				tradeIn = ship.value;
				tradedIn = true;
			}
		}
	}
	else
	{
		tradeIn = TouchLegShipyard_Alone(model, fleet);
		tradedIn = true;
	}
	aref offers;
	makearef(offers, out.offers);
	int chosen = -1;
	for (k = 0; k < TouchLib_Count(model, "TABLE_SHIPYARD.rows"); k++)
	{
		aref offer = TouchLib_Add(offers, "o");
		TouchLegShipyard_Offer(model, TouchLib_Item(model, "TABLE_SHIPYARD.rows", k), offer);
		if (sti(offer.selected)) chosen = k;
	}
	aref deals;
	makearef(deals, out.deals);
	// ProcessFrame clears the yard's choice when our scroll is chosen: a chosen offer is what the card shows.
	if (chosen >= 0)
	{
		aref shown = TouchLib_Item(out, "offers", chosen);
		TouchLegShipyard_Card(ui, shown.name, true, out);
		out.card.tradeIn = tradeIn;
		if (tradedIn) out.card.total = TouchLegShipyard_Total(model, shown.value, tradeIn);
		TouchLegShipyard_Button(model, "buy", "BUTTON_BUY", shown.value, deals);
	}
	else if (TouchLegShipyard_Owned(fleet))
	{
		string named;
		if (CheckAttribute(model, "EDIT_BOX")) named = model.EDIT_BOX.value;
		else
		{
			// a window without the name box: the chosen place names her
			aref ours = TouchLib_Item(out, "fleet", TouchLib_Selected(out, "fleet"));
			named = ours.label;
		}
		TouchLegShipyard_Card(ui, named, false, out);
		TouchLegShipyard_Button(model, "repair", "BUTTON_REPAIR", "", deals);
		TouchLegShipyard_Guns(model, deals);
		TouchLegShipyard_Button(model, "sell", "BUTTON_SELL", tradeIn, deals);
	}
	TouchLegShipyard_Window(ui, out);
	out.taken = CheckAttribute(out, "window") || TouchLegShipyard_Taken(model);
}

// Whether the game holds the place its scroll shows chosen: shipyard.c ProcessFrame takes it into nCurScrollNum in its
// next frame, while the scroll is the current node, and deals with that one. (Its windows use the number for lists of
// their own.)
bool TouchLegShipyard_Taken(aref model)
{
	int k = TouchLegLib_Selected(model, "SHIPS_SCROLL");
	if (k < 0) return true; // a window without the scroll: our one ship
	aref row = TouchLib_Item(model, "SHIPS_SCROLL.rows", k);
	return UiGameInt("nCurScrollNum") == sti(row.index);
}

// Our one ship when the game hides the scroll (it shows the shipyard's card of it): the hero's, always the chosen
// place; the price the yard pays for it is the window's line of it. Its trade-in value ("" while not shown).
string TouchLegShipyard_Alone(aref model, aref fleet)
{
	ref hero = GetMainCharacter();
	aref ship = TouchLib_Add(fleet, "f");
	object place = {key = "own", label = "", meta = "", value = "", free = false, owned = true, selected = true,
	                can = false};
	if (CheckAttribute(hero, "Ship.Name")) place.label = hero.Ship.Name;
	// The price and class lines are our ship's while no offer is chosen (then they are the offer's).
	bool offered = TouchLegShipyard_Offered(model);
	if (!offered) place.value = TouchLegShipyard_Line(model);
	if (!offered && CheckAttribute(model, "SHIP_RANK"))
		place.meta = TouchLegShipyard_Class(TouchLib_Trim(model.SHIP_RANK.label));
	CopyAttributes(ship, &place);
	aref image;
	makearef(image, ship.image);
	if (offered || !TouchLegLib_NodeImage(model, "SHIP_BIG_PICTURE", image))
		TouchLegLib_NodeImage(model, "MAIN_CHARACTER_PICTURE", image);
	return place.value;
}

// An offer of the yard is chosen.
bool TouchLegShipyard_Offered(aref model)
{
	for (int k = 0; k < TouchLib_Count(model, "TABLE_SHIPYARD.rows"); k++)
	{
		aref row = TouchLib_Item(model, "TABLE_SHIPYARD.rows", k);
		if (row.value == "1") return true;
	}
	return false;
}

// The window's line of the card's price (its words after the colon): what the yard pays for our ship, or what an offer
// costs, our ship traded in already taken off. "" where the window has none.
string TouchLegShipyard_Line(aref model)
{
	if (!CheckAttribute(model, "BUYSELL_PRICE")) return "";
	return TouchLib_AfterColon(model.BUYSELL_PRICE.label);
}

// What is left to pay for an offer with our ship traded in: the window's line of it, else, where the game says it only
// in its question, the difference of the two prices it shows ("" while one is not shown).
string TouchLegShipyard_Total(aref model, string price, string tradeIn)
{
	string line = TouchLegShipyard_Line(model);
	if (line != "" || !UiHasAmount(price) || !UiHasAmount(tradeIn)) return line;
	return "" + (UiAmount(price, "the offer's price") - UiAmount(tradeIn, "our ship's price"));
}

// A place of our ships' scroll: a ship of ours, a captain without one ("Нет корабля") or a free place.
void TouchLegShipyard_Place(aref row, aref at)
{
	string pic = "pic" + (sti(row.index) + 1);
	if (!CheckAttribute(&GameInterface, "SHIPS_SCROLL." + pic + ".character"))
		UiError("shipyard: the game's scroll has no captain for its " + pic);
	aref place;
	makearef(place, GameInterface.SHIPS_SCROLL.(pic));
	bool free = place.character == "-1";
	bool owned = !free;
	if (CheckAttribute(place, "str2")) owned = owned && place.str2 != "NoneBoat";
	// a captain without a ship: the class is empty too
	if (CheckAttribute(place, "str1")) owned = owned && place.str1 != "#";
	object ship = {key = row.id, label = row.label, meta = "", value = "", free = free, owned = owned,
	               selected = row.value == "1", can = CheckAttribute(row, "offers.select")};
	if (owned)
	{
		ship.meta = TouchLegShipyard_Class(TouchLib_Trim(TouchLegShipyard_Literal(place.str1)));
		if (CheckAttribute(place, "str3")) ship.value = TouchLegShipyard_Literal(place.str3);
	}
	CopyAttributes(at, &ship);
	aref image;
	makearef(image, at.image);
	if (!free) TouchLegLib_Image(row, image);
}

// A ship's class as the window writes it: a later game writes the figure alone ("# 4"), said here with its word.
string TouchLegShipyard_Class(string text)
{
	if (strlen(text) == 1) return UiText("yard.class_alone") + " " + text;
	return text;
}

// The scroll's own texts are "#"-marked as written, not keys of its strings.
string TouchLegShipyard_Literal(string text)
{
	if (TouchLib_StartsWith(text, "#")) return TouchLib_Cut(text, 1, strlen(text));
	return text;
}

bool TouchLegShipyard_Owned(aref fleet)
{
	for (int k = 0; k < GetAttributesNum(fleet); k++)
	{
		aref ship = GetAttributeN(fleet, k);
		if (sti(ship.selected)) return sti(ship.owned);
	}
	return false;
}

// An offer of the yard: its type and name ("Тартана\n\nПальмье", the game's line breaks as written), class and
// price, its guns with the column's word.
void TouchLegShipyard_Offer(aref model, aref row, aref at)
{
	string named = TouchLegLib_Cell(row, 0);
	string type = named;
	string name = "";
	int gap = findSubStr(named, "\n", 0);
	if (gap >= 0)
	{
		type = TouchLib_Trim(TouchLib_Cut(named, 0, gap));
		name = TouchLib_Trim(TouchLib_Cut(named, gap, strlen(named)));
		while (TouchLib_StartsWith(name, "\n")) name = TouchLib_Trim(TouchLib_Cut(name, 2, strlen(name)));
	}
	object offer = {key = row.id, type = type, name = name, meta = TouchLegLib_Cell(row, 1), guns = "",
	                value = TouchLegLib_Cell(row, 4), selected = row.value == "1",
	                can = CheckAttribute(row, "offers.select"), reason = row.reason};
	if (CheckAttribute(model, "TABLE_SHIPYARD.headers.c2"))
		offer.guns = TouchLib_Trim(model.TABLE_SHIPYARD.headers.c2) + " " + TouchLegLib_Cell(row, 2);
	offer.label = type;
	if (name != "") offer.label = type + " «" + name + "»";
	CopyAttributes(at, &offer);
	aref image;
	makearef(image, at.image);
	TouchLegLib_Picture(row, 0, image);
}

// The card: the ship FillShipParam shows, named by the offer or, ours, by the name box.
void TouchLegShipyard_Card(aref ui, string name, bool isOffer, aref out)
{
	aref model = TouchLegLib_Model(ui);
	aref card;
	makearef(card, out.card);
	string type = TouchLib_Trim(TouchLegLib_Label(model, TouchLegLib_Exit(model, ui.data.caption)));
	card.offer = isOffer;
	card.type = type;
	card.name = TouchLib_Trim(name);
	card.rank = TouchLib_Trim(TouchLegLib_Label(model, "SHIP_RANK"));
	card.text = TouchLegLib_Label(model, "INFO_TEXT");
	card.tradeIn = "";
	card.total = "";
	aref image;
	makearef(image, card.image);
	TouchLegLib_NodeImage(model, "SHIP_BIG_PICTURE", image);
	if (CheckAttribute(ui, "data.traits") && CheckAttribute(model, "SHIP_PERK1"))
	{
		// the captain of the ship shown, as the window's own hints take him: the yard's keeper has the offer
		string captain = ui.data.traits.ours;
		if (isOffer) captain = ui.data.traits.offer;
		object holder;
		holder.Ship.Type = UiGameInt(captain + ".Ship.Type");
		TouchLegLib_Traits(model, ui.data.traits.describe, &holder, card);
	}
	aref facts;
	makearef(facts, card.facts);
	for (int k = 0; k < TouchLib_Count(model, "TABLE_OTHER.rows"); k++)
	{
		aref row = TouchLib_Item(model, "TABLE_OTHER.rows", k);
		// the guns fitted are a deal of their own (TouchLegShipyard_Guns) where they have a window
		if ((row.id != "CannonType" || TouchLegShipyard_GunsShown(model)) && TouchLegLib_Cell(row, 1) != "")
		{
			object fact = {key = row.id, label = TouchLegLib_Cell(row, 1), value = TouchLegLib_Cell(row, 2)};
			aref at = TouchLib_Add(facts, "f");
			CopyAttributes(at, &fact);
		}
	}
}

void TouchLegShipyard_Button(aref model, string key, string node, string sub, aref deals)
{
	if (!CheckAttribute(model, node)) return;
	aref at = TouchLib_Add(deals, "d");
	at.key = key;
	at.sub = sub;
	TouchLegLib_Button(model, node, at);
}

// The guns' figures stand on the card itself: CANNONS_QTY_* with no window's CANNONS_CANCEL.
bool TouchLegShipyard_GunsShown(aref model)
{
	return CheckAttribute(model, "CANNONS_QTY_F") && !CheckAttribute(model, "CANNONS_CANCEL");
}

// The guns: the figures' row CannonType, which opens the guns' window (ShowOtherClick); a game that shows them on the
// card has no such deal.
void TouchLegShipyard_Guns(aref model, aref deals)
{
	int k = TouchLegLib_RowOf(model, "TABLE_OTHER", "CannonType");
	if (k < 0) return;
	aref row = TouchLib_Item(model, "TABLE_OTHER.rows", k);
	if (TouchLegShipyard_GunsShown(model)) return;
	object deal = {key = "guns", label = TouchLegLib_Cell(row, 1), sub = TouchLegLib_Cell(row, 2),
	               can = CheckAttribute(row, "offers.activate"), reason = row.reason};
	aref at = TouchLib_Add(deals, "d");
	CopyAttributes(at, &deal);
}

// The window of the game open over the shipyard, by its nodes, with its ok and cancel.
string TouchLegShipyard_Open(aref model)
{
	object question;
	if (CheckAttribute(model, "MSG_OK") || TouchLegLib_Question(model, &question)) return "confirm";
	if (TouchLegShipyard_PaintOk(model) != "") return "paint";
	if (CheckAttribute(model, "REPAIR_OK")) return "repair";
	if (CheckAttribute(model, "ACCEPT_ADD_OFFICER")) return "captain";
	if (CheckAttribute(model, "CANNONS_CANCEL")) return "guns";
	return "";
}

// The look window a game opens over a ship of ours (after a purchase, or by its paint button): its accept, "" while
// it is not open. Its arrows through the looks stay in the Other sheet.
string TouchLegShipyard_PaintOk(aref model)
{
	return TouchLegLib_Exit(model, "PAINT_OK2 PAINT_OK");
}

string TouchLegShipyard_OkNode(aref model, string kind)
{
	if (kind == "paint") return TouchLegShipyard_PaintOk(model);
	if (kind == "confirm" && !CheckAttribute(model, "MSG_OK")) return TouchLegLib_Reply(model, true);
	if (kind == "confirm") return "MSG_OK";
	if (kind == "repair") return "REPAIR_OK";
	if (kind == "captain") return "ACCEPT_ADD_OFFICER";
	return "";
}

// "" where the window has no cancel of its own (it closes by the back key).
string TouchLegShipyard_CancelNode(aref model, string kind)
{
	if (kind == "confirm" && !CheckAttribute(model, "MSG_OK")) return TouchLegLib_Reply(model, false);
	if (kind == "confirm") return "MSG_CANCEL";
	if (kind == "repair" && !CheckAttribute(model, "REPAIR_CANCEL")) return "";
	if (kind == "paint") return TouchLegLib_Exit(model, "PAINT_CANCEL");
	if (kind == "repair") return "REPAIR_CANCEL";
	if (kind == "captain") return "CANCEL_ADD_OFFICER";
	if (kind == "guns") return "CANNONS_CANCEL";
	UiError("shipyard: no cancel of the window " + kind);
	return "";
}

void TouchLegShipyard_Window(aref ui, aref out)
{
	aref model = TouchLegLib_Model(ui);
	string kind = TouchLegShipyard_Open(model);
	if (kind == "") return;
	aref window;
	makearef(window, out.window);
	window.kind = kind;
	// The contract's question shape carries the look window: its caption and price, no deal.
	if (kind == "paint") window.kind = "confirm";
	window.text = "";
	aref ok;
	makearef(ok, window.ok);
	TouchLegLib_Button(model, TouchLegShipyard_OkNode(model, kind), ok);
	aref cancel;
	makearef(cancel, window.cancel);
	string cancelNode = TouchLegShipyard_CancelNode(model, kind);
	TouchLegLib_Button(model, cancelNode, cancel);
	if (cancelNode == "") cancel.can = true; // the back key
	if (kind == "paint")
	{
		window.title = TouchLib_Trim(TouchLegLib_Label(model, "PAINT_CAPTION"));
		window.text = TouchLib_Trim(TouchLegLib_Label(model, "PAINT_MONEY"));
		window.deal = "";
	}
	else if (kind == "confirm" && !CheckAttribute(model, "MSG_OK"))
	{
		object asked;
		TouchLegLib_Asked(model, &asked);
		window.title = "";
		window.text = asked.question;
		window.deal = "";
		if (CheckAttribute(model, "TABLE_SHIPYARD"))
		{
			// Which deal the popup confirms: the yard's offer chosen is a purchase, our ship a sale.
			window.deal = "sell";
			for (int r = 0; r < TouchLib_Count(model, "TABLE_SHIPYARD.rows"); r++)
			{
				aref chosen = TouchLib_Item(model, "TABLE_SHIPYARD.rows", r);
				if (chosen.value == "1") window.deal = "buy";
			}
		}
	}
	else if (kind == "confirm")
	{
		window.title = TouchLib_Trim(TouchLegLib_Label(model, "MSG_WINDOW_CAPTION"));
		window.text = TouchLib_Trim(TouchLegLib_Label(model, "MSG_WINDOW_TEXT"));
		// what MessageOk will do (shipyard.c ShowMessageInfo sets it with the question)
		object deals = {ShipBuy = "buy", ShipSell = "sell"};
		string mode = UiGameText("sMessageMode");
		window.deal = "";
		if (mode != "" && CheckAttribute(&deals, mode)) window.deal = deals.(mode);
	}
	if (kind == "repair")
	{
		window.title = TouchLib_Trim(TouchLegLib_Label(model, "REPAIR_WINDOW_CAPTION"));
		window.price = TouchLib_Trim(TouchLegLib_Label(model, TouchLegLib_Exit(model, ui.data.repairPrice)));
		aref parts;
		makearef(parts, window.parts);
		TouchLegShipyard_Part(model, "hull", "H", "Hull", parts);
		TouchLegShipyard_Part(model, "sails", "S", "Sails", parts);
		if (CheckAttribute(model, "CHECKBOX_CANNONS")) TouchLegShipyard_Part(model, "cannons", "C", "Cannons", parts);
		window.time = TouchLib_Trim(TouchLegLib_Label(model, "REPAIR_TIME_TEXT"));
		TouchLegLib_ButtonAs(model, "REPAIR_ALL", window, "all");
	}
	if (kind == "captain") TouchLegLib_Officers(model, window); // a captain for a ship bought for a free place
	if (kind == "guns")
	{
		window.title = TouchLib_Trim(TouchLegLib_Label(model, "CANNONS_CAPTION"));
		window.text = TouchLib_Trim(TouchLegLib_Label(model, "CANNONS_TEXT"));
		aref plan;
		makearef(plan, window.plan);
		TouchLegLib_NodeImage(model, "CANNONS_SHIP", plan);
		window.bow = TouchLib_Trim(TouchLegLib_Label(model, "CANNONS_QTY_F"));
		window.stern = TouchLib_Trim(TouchLegLib_Label(model, "CANNONS_QTY_B"));
		window.port = TouchLib_Trim(TouchLegLib_Label(model, "CANNONS_QTY_L"));
		window.starboard = TouchLib_Trim(TouchLegLib_Label(model, "CANNONS_QTY_R"));
	}
}

// The check of a part where the repair window has checks.
string TouchLegShipyard_Check(string key)
{
	object checks = {hull = "CHECKBOX_HULL", sails = "CHECKBOX_SAILS", cannons = "CHECKBOX_CANNONS"};
	return checks.(key);
}

// A part of the repair as RepairStatShow writes it ("55%": what it is and what the order adds), or a check of the part
// (all or none: 100 or 0), named by its figure.
void TouchLegShipyard_Part(aref model, string key, string node, string figure, aref parts)
{
	string qty = "REPAIR_QTY_" + node;
	string check = TouchLegShipyard_Check(key);
	object part = {key = key, label = "", whole = false, amount = 0};
	if (CheckAttribute(model, qty)) part.amount = UiAmount(model.(qty).label, qty);
	else
	{
		if (!CheckAttribute(model, check)) UiError("shipyard: the repair window has neither " + qty + " nor " + check);
		part.whole = true;
		if (model.(check).value == "1") part.amount = 100;
		part.label = TouchLib_Trim(model.(check).label);
	}
	for (int k = 0; k < TouchLib_Count(model, "TABLE_OTHER.rows"); k++)
	{
		aref row = TouchLib_Item(model, "TABLE_OTHER.rows", k);
		if (row.id == figure && !sti(part.whole)) part.label = TouchLegLib_Cell(row, 1);
	}
	aref at = TouchLib_Add(parts, "p");
	CopyAttributes(at, &part);
}

void TouchAdpShipyard_Fleet(aref ui, int ship)
{
	TouchLegLib_Choose(TouchLegLib_Model(ui), "SHIPS_SCROLL", ship);
}

void TouchAdpShipyard_Offer(aref ui, int offer)
{
	TouchLegLib_Choose(TouchLegLib_Model(ui), "TABLE_SHIPYARD", offer);
}

void TouchAdpShipyard_Deal(aref ui, string key)
{
	aref model = TouchLegLib_Model(ui);
	if (key == "guns")
	{
		int k = TouchLegLib_RowOf(model, "TABLE_OTHER", "CannonType");
		if (k < 0) UiError("shipyard: no guns' row to open");
		TouchLegLib_Act(model, "TABLE_OTHER", k, "activate");
		return;
	}
	object nodes = {buy = "BUTTON_BUY", sell = "BUTTON_SELL", repair = "BUTTON_REPAIR"};
	if (!CheckAttribute(&nodes, key)) UiError("shipyard: no deal " + key);
	UiSend(nodes.(key), "press", "");
}

// The arrows of a part move its order by one a press (shipyard.c ProcessCommandExecute: a click is ±1) and
// ClickRepairArror stops them where the purse or the part ends; the build shows where it stopped.
void TouchAdpShipyard_Repair(aref ui, int part, int amount)
{
	object state;
	TouchAdpShipyard_State(ui, &state);
	if (!CheckAttribute(&state, "window.parts")) UiError("shipyard: no repair window is open");
	aref at = TouchLib_Item(&state, "window.parts", part);
	int shown = sti(at.amount);
	string check = TouchLegShipyard_Check(at.key);
	if (CheckAttribute(ui, "model." + check))
	{
		// A check repairs its part whole or not at all: toggled when the order asked differs from it.
		if ((amount > 0) != (shown > 0)) UiSend(check, "toggle", "");
		return;
	}
	string node = "H";
	if (at.key == "sails") node = "S";
	string arrow = "REPAIR_RIGHT_" + node;
	if (amount < shown) arrow = "REPAIR_LEFT_" + node;
	for (int i = 0; i < abs(amount - shown); i++) UiSend(arrow, "press", "");
}

void TouchAdpShipyard_RepairAll(aref ui)
{
	UiSend("REPAIR_ALL", "press", "");
}

void TouchAdpShipyard_Candidate(aref ui, int candidate)
{
	TouchLegLib_Choose(TouchLegLib_Model(ui), "PASSENGERSLIST", candidate);
}

void TouchAdpShipyard_Ok(aref ui)
{
	aref model = TouchLegLib_Model(ui);
	string node = TouchLegShipyard_OkNode(model, TouchLegShipyard_Open(model));
	if (node == "") UiError("shipyard: the open window has no ok");
	UiSend(node, "press", "");
}

void TouchAdpShipyard_Close(aref ui)
{
	aref model = TouchLegLib_Model(ui);
	string kind = TouchLegShipyard_Open(model);
	if (kind == "") UiError("shipyard: no window of the game is open");
	string node = TouchLegShipyard_CancelNode(model, kind);
	if (node == "") UiBack("");
	else UiSend(node, "press", "");
}

void TouchAdpShipyard_Next(aref ui)
{
	UiSend(ui.data.next.node, "press", "");
}

void TouchAdpShipyard_Leave(aref ui)
{
	UiBack(TouchLegLib_Exit(TouchLegLib_Model(ui), "EXIT_BTN"));
}

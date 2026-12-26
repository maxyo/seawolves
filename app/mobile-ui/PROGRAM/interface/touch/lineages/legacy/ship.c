// SPDX-License-Identifier: GPL-3.0-only
// The ship from the interface ship: the squadron's SHIPS_SCROLL, the shown captain's ship (ship.c xi_refCharacter):
// its name EDIT_BOX, the figures TABLE_OTHER, the crew TABLE_CREW and CREW_MORALE_TEXT, the hold TABLE_LIST, the food
// and upkeep lines, and the windows the game opens over them: the good's QTY_WINDOW (ChangeQTY_EDIT takes the amount
// out of the hold while it is set, iShipQty keeps what there was), the question REMOVE_OFFICER_WINDOW (the morale's
// price, the exchange), the shares' PARTITION_WINDOW, the guns' CANNONS_WINDOW and Caribbean Legend's captain choice
// CHANGE_CAPTAIN_WINDOW. A window is open while its nodes
// are in the model. The ship's own lines (its card, figures and crew) are read by contracts/ship_figures.c (a part each set replaces).
// Implements contracts/ship.c.

// The sides of CANNONS_WINDOW: ours, the letter of their nodes, the game's name of the side.
string TouchLegShip_Sides[4] = {"bow", "port", "starboard", "stern"};
string TouchLegShip_Letters[4] = {"F", "L", "R", "B"};
string TouchLegShip_Borts[4] = {"cannonf", "cannonl", "cannonr", "cannonb"};
// CANNONS_OK last: a guns window without a way out of its own is left by its «done».
string TouchLegShip_Closers[10] = {"CANCEL_CHANGE_CAPTAIN", "QTY_CANCEL_BUTTON", "CANNONS_CANCEL", "CANNONS_EXIT_BTN", "PARTITION_CANCEL",
                                  "PARTITION_EXIT_BTN", "REMOVE_CANCEL_OFFICER", "REMOVE_EXIT_BTN", "REMOVE_OK_OFFICER", "CANNONS_OK"};

// The captain whose ship the window shows.
ref TouchLegShip_Captain()
{
	return GetCharacter(UiGameInt("xi_refCharacter.index"));
}

void TouchAdpShip_State(aref ui, aref out)
{
	aref model = TouchLegLib_Model(ui);
	DeleteAttribute(out, "");
	out.title = TouchLib_Trim(UiOneLine(TouchLegLib_Title(model)));
	TouchLegLib_Sections(model, out);
	aref ships;
	makearef(ships, out.ships);
	TouchLegLib_Choices(model, "SHIPS_SCROLL", ships);
	ref chr = TouchLegShip_Captain();
	// OnShipScrollChange fills the figures only for a captain with a ship.
	if (TouchLib_Count(model, "TABLE_OTHER.rows") > 0)
	{
		TouchAdpShipFigures_Read(ui, model, chr, out);
		// The game offers the exchange (its other refusals are its own question); a game that cannot say offers none.
		if (sti(ui.data.optional.ship_change) && TouchAdpShipChange_Offered(chr))
			out.ship.exchange = TouchLegShip_Current(model) >= 0;
		if (sti(ui.data.optional.ship_change)) out.ship.recaptain = TouchAdpShipChange_Captain(chr);
		// A window without the squadron's list shows its one ship.
		if (TouchLib_Count(model, "SHIPS_SCROLL.rows") == 0)
		{
			object only = {key = chr.index, label = out.ship.name, selected = true, can = false};
			aref at = TouchLib_Add(ships, "s");
			CopyAttributes(at, &only);
		}
	}
	TouchLegLib_ButtonAs(model, "CREW_PARTITION", out, "shares");
	TouchLegShip_Facts(model, out);
	out.holdPage = !CheckAttribute(model, "TABLE_LIST") && CheckAttribute(ui, "data.hold");
	TouchLegShip_Goods(model, out);
	TouchLegShip_Drop(model, out);
	TouchLegShip_Question(model, out);
	TouchLegShip_Captains(model, out);
	TouchLegShip_Cannons(ui, model, chr, out);
}

void TouchLegShip_Captains(aref model, aref out)
{
	if (!CheckAttribute(model, "CANCEL_CHANGE_CAPTAIN")) return;
	object nodes = {title = "CHANGE_CAPTAIN_WINDOW_CAPTION", facts = "TABLE_SMALLOTHER2", skills = "TABLE_SMALLSKILL2", accept = "ACCEPT_CHANGE_CAPTAIN"};
	aref captains;
	makearef(captains, out.captains);
	TouchLegLib_OfficersOf(model, &nodes, captains);
}

// k of the squadron's ship shown, -1 when its row offers no exchange (ShipChange is the row's activate).
int TouchLegShip_Current(aref model)
{
	for (int k = 0; k < TouchLib_Count(model, "SHIPS_SCROLL.rows"); k++)
	{
		aref row = TouchLib_Item(model, "SHIPS_SCROLL.rows", k);
		if (row.value == "1" && CheckAttribute(row, "offers.activate")) return k;
	}
	return -1;
}

void TouchLegShip_Facts(aref model, aref out)
{
	aref facts;
	makearef(facts, out.facts);
	aref fact;
	string food = UiOneLine(TouchLegLib_Label(model, "FOOD_SHIP"));
	if (food != "")
	{
		fact = TouchLib_Add(facts, "f");
		fact.icon = "food";
		fact.title = food;
		fact.meta = UiOneLine(TouchLegLib_Label(model, "FOOD"));
	}
	string money = UiOneLine(TouchLegLib_Label(model, "MONEY_SHIP"));
	if (money == "") return;
	fact = TouchLib_Add(facts, "f");
	fact.icon = "money";
	fact.title = money;
	fact.meta = "";
	int colon = findSubStr(money, ":", 0);
	if (colon < 0) return;
	fact.title = TouchLib_AfterColon(money);
	fact.meta = TouchLib_Trim(TouchLib_Cut(money, 0, colon));
}

// TABLE_LIST (FillGoodsTable): name, quantity, weight, and where the window writes them, pack and pack weight.
void TouchLegShip_Goods(aref model, aref out)
{
	out.unit = TouchAdpCargoWeight_Unit();
	object heads = {name = "", count = "", weight = "", pack = "", packWeight = ""};
	bool packs = CheckAttribute(model, "TABLE_LIST.headers.c4");
	if (CheckAttribute(model, "TABLE_LIST.headers.c2"))
	{
		heads.name = UiOneLine(model.TABLE_LIST.headers.c0);
		heads.count = UiOneLine(model.TABLE_LIST.headers.c1);
		heads.weight = UiOneLine(model.TABLE_LIST.headers.c2);
	}
	if (packs)
	{
		heads.pack = UiOneLine(model.TABLE_LIST.headers.c3);
		heads.packWeight = UiOneLine(model.TABLE_LIST.headers.c4);
	}
	aref to;
	makearef(to, out.heads);
	CopyAttributes(to, &heads);
	aref goods;
	makearef(goods, out.goods);
	for (int k = 0; k < TouchLib_Count(model, "TABLE_LIST.rows"); k++)
	{
		aref row = TouchLib_Item(model, "TABLE_LIST.rows", k);
		object good = {key = row.id, label = TouchLib_Trim(TouchLegLib_Cell(row, 0)),
		               count = TouchLib_Trim(TouchLegLib_Cell(row, 1)), weight = TouchLib_Trim(TouchLegLib_Cell(row, 2)),
		               pack = "", packWeight = "", can = CheckAttribute(row, "offers.activate")};
		if (packs)
		{
			good.pack = TouchLib_Trim(TouchLegLib_Cell(row, 3));
			good.packWeight = TouchLib_Trim(TouchLegLib_Cell(row, 4));
		}
		aref at = TouchLib_Add(goods, "g");
		CopyAttributes(at, &good);
		aref image;
		makearef(image, at.image);
		TouchLegLib_Picture(row, 0, image);
		if (!CheckAttribute(at, "image.kind")) DeleteAttribute(at, "image");
	}
}

void TouchLegShip_Drop(aref model, aref out)
{
	if (!CheckAttribute(model, "QTY_OK_BUTTON") && !CheckAttribute(model, "QTY_CANCEL_BUTTON")) return;
	out.drop.label = TouchLib_Trim(UiOneLine(TouchLegLib_Label(model, "QTY_CAPTION")));
	out.drop.total = UiGameInt("iShipQty");
	out.drop.dropping = 0;
	out.drop.can = false;
	if (CheckAttribute(model, "QTY_EDIT"))
	{
		out.drop.can = UiOffers("QTY_EDIT", "edit");
		// An empty field (the player cleared it) drops nothing.
		if (UiHasAmount(model.QTY_EDIT.value)) out.drop.dropping = UiAmount(model.QTY_EDIT.value, "QTY_EDIT");
	}
	out.drop.ok.can = false;
	out.drop.ok.reason = "";
	if (CheckAttribute(model, "QTY_OK_BUTTON"))
	{
		out.drop.ok.can = UiOffers("QTY_OK_BUTTON", "press");
		out.drop.ok.reason = model.QTY_OK_BUTTON.reason;
	}
	aref drop;
	makearef(drop, out.drop);
	TouchLegLib_ButtonAs(model, "QTY_BOMB_BUTTON", drop, "mine");
}

void TouchLegShip_Question(aref model, aref out)
{
	string accept = "";
	if (CheckAttribute(model, "REMOVE_ACCEPT_OFFICER") || CheckAttribute(model, "REMOVE_CANCEL_OFFICER"))
	{
		out.question.kind = "question";
		out.question.title = TouchLib_Trim(UiOneLine(TouchLegLib_Label(model, "REMOVE_WINDOW_CAPTION")));
		out.question.text = TouchLib_Trim(UiOneLine(TouchLegLib_Label(model, "REMOVE_WINDOW_TEXT")));
		accept = "REMOVE_ACCEPT_OFFICER";
	}
	if (CheckAttribute(model, "PARTITION_OK") || CheckAttribute(model, "PARTITION_CANCEL"))
	{
		out.question.kind = "shares";
		out.question.title = TouchLib_Trim(UiOneLine(TouchLegLib_Label(model, "PARTITION_WINDOW_CAPTION")));
		out.question.text = "";
		aref lines;
		makearef(lines, out.question.lines);
		TouchLegLib_Lines(model, "PARTITION_WINDOW_TEXT", lines, "l");
		accept = "PARTITION_OK";
	}
	object asked;
	if (accept == "" && TouchLegLib_Question(model, &asked))
	{
		// Caribbean Legend's own confirmation (the crew's morale and training): its text, its yes
		object said;
		TouchLegLib_Asked(model, &said);
		out.question.kind = "question";
		out.question.title = "";
		out.question.text = TouchLib_Trim(UiPlainText(said.question));
		if (asked.no == "") { out.question.kind = "message"; return; } // its notice
		accept = asked.yes;
	}
	// a refusal with nothing to choose (Caribbean Legend's REMOVE_OK_OFFICER alone): its text and the way out
	if (accept == "" && CheckAttribute(model, "REMOVE_OK_OFFICER"))
	{
		out.question.kind = "message";
		out.question.title = "";
		out.question.text = TouchLib_Trim(UiOneLine(TouchLegLib_Label(model, "REMOVE_WINDOW_TEXT")));
		return;
	}
	if (accept == "") return;
	aref button;
	makearef(button, out.question.accept);
	TouchLegLib_Button(model, accept, button);
	button.label = TouchLib_Trim(button.label);
}

void TouchLegShip_Cannons(aref ui, aref model, ref chr, aref out)
{
	if (!CheckAttribute(model, "CANNONS_OK") && !CheckAttribute(model, "CANNONS_CANCEL")) return;
	aref cannons;
	makearef(cannons, out.cannons);
	cannons.title = TouchLib_Trim(UiOneLine(TouchLegLib_Label(model, "CANNONS_CAPTION")));
	cannons.fitted = TouchLib_Trim(UiOneLine(TouchLegLib_Label(model, "CANNONS_TEXT")));
	cannons.stock.label = "";
	cannons.stock.count = "";
	if (CheckAttribute(model, "CANNONS_TABLE.headers.c1"))
	{
		cannons.stock.label = UiOneLine(model.CANNONS_TABLE.headers.c0);
		cannons.stock.count = UiOneLine(model.CANNONS_TABLE.headers.c1);
	}
	TouchLegLib_ButtonAs(model, "CANNONS_OK", cannons, "ok");
	aref calibres;
	makearef(calibres, cannons.calibres);
	for (int k = 0; k < TouchLib_Count(model, "CANNONS_TABLE.rows"); k++)
		TouchLegShip_Calibre(model, TouchLib_Item(model, "CANNONS_TABLE.rows", k), TouchLib_Add(calibres, "c"));
	if (CheckAttribute(ui, "data.places"))
	{
		TouchLegShip_Chosen(ui, cannons);
		TouchLegShip_Places(ui, model, chr, cannons);
		return;
	}
	aref sides;
	makearef(sides, cannons.sides);
	for (int s = 0; s < 4; s++)
	{
		string letter = TouchLegShip_Letters[s];
		string qty = "CANNONS_QTY_" + letter;
		// A side the window writes no count of has no guns.
		if (!CheckAttribute(model, qty)) continue;
		bool can = false;
		if (CheckAttribute(model, "CANNONS_LEFT_" + letter)) can = UiOffers("CANNONS_LEFT_" + letter, "press");
		if (CheckAttribute(model, "CANNONS_RIGHT_" + letter))
			can = can || UiOffers("CANNONS_RIGHT_" + letter, "press");
		object side = {key = TouchLegShip_Sides[s], now = UiAmount(TouchLegLib_Label(model, qty), qty),
		               most = GetBortCannonsQtyMax(chr, TouchLegShip_Borts[s]), can = can,
		               text = TouchLib_Trim(UiOneLine(TouchLegLib_Label(model, "CANNONS_TEXT_" + letter)))};
		aref at = TouchLib_Add(sides, "s");
		CopyAttributes(at, &side);
	}
	TouchLegLib_ButtonAs(model, "CANNONS_SET_ALL", cannons, "fit");
	TouchLegLib_ButtonAs(model, "CANNONS_REMOVE_ALL", cannons, "remove");
}

// The guns such a window sets are the good of its global data.chosen, whichever row its table says: before a row is
// chosen it holds the guns the ship has, which the hold may not have.
void TouchLegShip_Chosen(aref ui, aref cannons)
{
	int good = UiGameInt(ui.data.chosen);
	cannons.chosen = false;
	for (int k = 0; k < TouchLib_Count(cannons, "calibres"); k++)
	{
		aref calibre = TouchLib_Item(cannons, "calibres", k);
		calibre.selected = sti(calibre.key) == good;
		if (sti(calibre.selected)) cannons.chosen = true;
	}
}

// A window that fits a whole place of the ship at once (the binding's data.places.<key>.{set: the place's button, text:
// the game's line of its guns, borts: the sides it holds}): the chosen guns are set by its button, taken off by the
// window's own function data.off.call, whose button shows under a mouse only.
void TouchLegShip_Places(aref ui, aref model, ref chr, aref cannons)
{
	aref places, from;
	makearef(places, ui.data.places);
	makearef(from, cannons.places);
	for (int k = 0; k < GetAttributesNum(places); k++)
	{
		aref place = GetAttributeN(places, k);
		string set = place.set;
		if (!CheckAttribute(model, set)) UiError("ship: the guns' window has no " + set);
		aref borts;
		makearef(borts, place.borts);
		int now = 0;
		int most = 0;
		for (int b = 0; b < GetAttributesNum(borts); b++)
		{
			string bort = GetAttributeValue(GetAttributeN(borts, b));
			now += GetBortCannonsQty(chr, bort);
			most += GetBortCannonsQtyMax(chr, bort);
		}
		if (most <= 0) continue; // the ship has no ports there
		// The line of a broadside starts with the side's name.
		string text = TouchLib_Trim(UiOneLine(TouchLegLib_Label(model, place.text)));
		string named = XI_ConvertString(GetAttributeValue(GetAttributeN(borts, 0)));
		if (TouchLib_StartsWith(text, named)) text = TouchLib_Trim(TouchLib_Cut(text, strlen(named), strlen(text)));
		bool offered = UiOffers(set, "press");
		bool can = offered && sti(cannons.chosen);
		// A place full of the chosen guns: the game's button would take them off, which «off» says in words.
		if (can && now == most)
		{
			// a side without guns of its own kind has the ship's
			string kind = chr.Ship.Cannons.Type;
			string first = GetAttributeValue(GetAttributeN(borts, 0)) + ".Type";
			if (CheckAttribute(chr, "Ship.Cannons." + first)) kind = chr.Ship.Cannons.(first);
			can = kind != Goods[UiGameInt(ui.data.chosen)].CannonIdx;
		}
		object fitted = {key = GetAttributeName(place), label = TouchLib_Trim(UiOneLine(TouchLegLib_Label(model, set))), text = text,
		                 now = now, most = most, can = can};
		aref at = TouchLib_Add(from, "p");
		CopyAttributes(at, &fitted);
		at.off.label = XI_ConvertString(ui.data.off.word);
		at.off.can = offered && now > 0;
	}
}

// A row of the guns in the hold (FillCannonsTable): the gun, how many, and its range, damage and reload under the
// game's headings.
void TouchLegShip_Calibre(aref model, aref row, aref at)
{
	string sub = "";
	for (int column = 2; column <= 4; column++)
	{
		// Caribbean Legend's table writes the gun and its count only.
		if (!CheckAttribute(row, "cells.c" + column)) continue;
		string value = TouchLib_Trim(TouchLegLib_Cell(row, column));
		if (value == "") continue;
		string head = "c" + column;
		string heading = "";
		if (CheckAttribute(model, "CANNONS_TABLE.headers." + head)) heading = UiOneLine(model.CANNONS_TABLE.headers.(head));
		if (sub != "") sub += TouchLib_Bullet();
		if (heading != "") sub += heading + " ";
		sub += TouchLib_Quantity(TouchLib_Multiplier(value));
	}
	// The game's row tr<n> of the table holds the good of its guns (ship.c FillCannonsTable).
	string tr = "tr" + (sti(row.index) + 1);
	if (!CheckAttribute(&GameInterface, "CANNONS_TABLE." + tr + ".index"))
		UiError("ship: the guns' row " + tr + " has no good");
	object calibre = {key = GameInterface.CANNONS_TABLE.(tr).index, label = TouchLib_Trim(TouchLegLib_Cell(row, 0)),
	                  sub = sub, count = TouchLib_Trim(TouchLegLib_Cell(row, 1)), selected = row.value == "1",
	                  can = CheckAttribute(row, "offers.select")};
	CopyAttributes(at, &calibre);
	aref image;
	makearef(image, at.image);
	TouchLegLib_Picture(row, 0, image);
	if (!CheckAttribute(at, "image.kind")) DeleteAttribute(at, "image");
}

void TouchAdpShip_Ship(aref ui, int ship)
{
	TouchLegLib_Choose(TouchLegLib_Model(ui), "SHIPS_SCROLL", ship);
}

// What the window's hint of SHIP_BIG_PICTURE writes (ShowInfoWindow).
void TouchAdpShip_About(aref ui, aref out)
{
	ref chr = TouchLegShip_Captain();
	ref real = GetRealShip(sti(chr.Ship.Type));
	out.title = XI_ConvertString(real.BaseName);
	out.text = TouchLegLib_StockText(GetConvertStr(real.BaseName, "ShipsDescribe.txt"));
}

void TouchAdpShip_Rename(aref ui, string title)
{
	UiEditText("EDIT_BOX", title);
}

void TouchAdpShip_Exchange(aref ui)
{
	aref model = TouchLegLib_Model(ui);
	int k = TouchLegShip_Current(model);
	if (k < 0) UiError("ship: the ship shown offers no exchange");
	TouchLegLib_Act(model, "SHIPS_SCROLL", k, "activate");
}

// The press of the captain's portrait opens the choice.
void TouchAdpShip_Recaptain(aref ui)
{
	UiSend("MAIN_CHARACTER_PICTURE", "press", "");
}

void TouchAdpShip_Candidate(aref ui, int candidate)
{
	TouchLegLib_Choose(TouchLegLib_Model(ui), "PASSENGERSLIST", candidate);
}

void TouchAdpShip_Appoint(aref ui)
{
	UiSend("ACCEPT_CHANGE_CAPTAIN", "press", "");
}

void TouchAdpShip_Guns(aref ui)
{
	TouchAdpShipFigures_Guns(ui, TouchLegLib_Model(ui));
}

void TouchAdpShip_Morale(aref ui)
{
	UiSend("CREW_MORALE_BUTTON", "press", "");
}

void TouchAdpShip_Training(aref ui)
{
	UiSend("CREW_EXP_BUTTON", "press", "");
}

void TouchAdpShip_Shares(aref ui)
{
	UiSend("CREW_PARTITION", "press", "");
}

void TouchAdpShip_Accept(aref ui)
{
	if (CheckAttribute(ui, "model.PARTITION_OK")) { UiSend("PARTITION_OK", "press", ""); return; }
	aref model = TouchLegLib_Model(ui);
	object asked;
	if (!CheckAttribute(model, "REMOVE_ACCEPT_OFFICER") && TouchLegLib_Question(model, &asked))
	{
		UiSend(asked.yes, "press", "");
		return;
	}
	if (!CheckAttribute(ui, "model.REMOVE_ACCEPT_OFFICER")) UiError("ship: an accept with no question open");
	UiSend("REMOVE_ACCEPT_OFFICER", "press", "");
}

// The open window's own way out: its cancel, else its ✕.
void TouchAdpShip_Close(aref ui)
{
	aref model = TouchLegLib_Model(ui);
	for (int k = 0; k < 10; k++)
	{
		string node = TouchLegShip_Closers[k];
		if (CheckAttribute(model, node))
		{
			if (UiOffers(node, "press")) { UiSend(node, "press", ""); return; }
		}
	}
	object asked;
	if (TouchLegLib_Question(model, &asked)) { UiSend(TouchLegLib_Reply(model, asked.no == ""), "press", ""); return; }
	UiError("ship: no window to close");
}

// data.hold: the button of the window's page that shows the hold, where the hold has a page of its own.
void TouchAdpShip_Hold(aref ui)
{
	if (!CheckAttribute(ui, "data.hold")) UiError("ship: the window has no page of the hold to turn to");
	UiSend(ui.data.hold, "press", "");
}

void TouchAdpShip_Good(aref ui, int good)
{
	TouchLegLib_Act(TouchLegLib_Model(ui), "TABLE_LIST", good, "activate");
}

void TouchAdpShip_Drop(aref ui, int amount)
{
	UiSend("QTY_EDIT", "edit", "" + amount);
}

void TouchAdpShip_Overboard(aref ui)
{
	UiSend("QTY_OK_BUTTON", "press", "");
}

void TouchAdpShip_Mine(aref ui)
{
	UiSend("QTY_BOMB_BUTTON", "press", "");
}

void TouchAdpShip_Calibre(aref ui, int calibre)
{
	TouchLegLib_Choose(TouchLegLib_Model(ui), "CANNONS_TABLE", calibre);
}

// The arrows of a side move its guns by one per press (ship.c ChangeCannonNum); SetCannonsToBort stops them where the
// ports or the hold's guns end, and the build shows where it stopped.
void TouchAdpShip_Side(aref ui, int side, int guns)
{
	aref model = TouchLegLib_Model(ui);
	string letter = TouchLegShip_Letters[side];
	string qty = "CANNONS_QTY_" + letter;
	int now = UiAmount(TouchLegLib_Label(model, qty), qty);
	string arrow = "CANNONS_RIGHT_" + letter;
	if (guns < now) arrow = "CANNONS_LEFT_" + letter;
	for (int i = 0; i < abs(guns - now); i++) UiSend(arrow, "press", "");
}

void TouchAdpShip_PlaceSet(aref ui, string place)
{
	UiSend(ui.data.places.(place).set, "press", "");
}

void TouchAdpShip_PlaceOff(aref ui, string place)
{
	string off = ui.data.off.call;
	aref borts;
	makearef(borts, ui.data.places.(place).borts);
	call off(GetAttributeValue(GetAttributeN(borts, 0)));
}

void TouchAdpShip_Fit(aref ui)
{
	UiSend("CANNONS_SET_ALL", "press", "");
}

void TouchAdpShip_RemoveGuns(aref ui)
{
	UiSend("CANNONS_REMOVE_ALL", "press", "");
}

void TouchAdpShip_GunsOk(aref ui)
{
	UiSend("CANNONS_OK", "press", "");
}

void TouchAdpShip_Section(aref ui, string section)
{
	TouchLegLib_Section(TouchLegLib_Model(ui), section);
}

void TouchAdpShip_Leave(aref ui)
{
	UiBack(TouchLegLib_Exit(TouchLegLib_Model(ui), "EXIT_BTN"));
}

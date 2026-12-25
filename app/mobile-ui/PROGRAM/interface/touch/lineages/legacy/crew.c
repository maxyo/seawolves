// SPDX-License-Identifier: GPL-3.0-only
// Crew hire from the interface hirecrew: the ships' scroll SHIPS_SCROLL, the two crews CREW_QTY / CREW_QTY2 with
// their tables, the amount window QTY_* (its edit takes the amount: ChangeQTY_EDIT clamps it and puts it on both
// crews at once, its OK confirms). Implements contracts/crew.c.
// data: aboard, ashore, price (the candidates of the nodes of both crews and of a man's price, the first the window
// has: TEHO writes them beside the tables, Caribbean Legend in its amount window).

// The tavern's men are the colony's crew (hirecrew.c refTown: the colony of the location's fast reload).
ref TouchLegCrew_Town()
{
	int colony = -1;
	if (CheckAttribute(loadedLocation, "fastreload")) colony = FindColony(loadedLocation.fastreload);
	if (colony < 0) UiError("crew: the hire is open in a location of no colony");
	return GetColonyByIndex(colony);
}

// The ship's crew whose window is open, by its scroll row: what every amount is bound to.
string TouchLegCrew_Owner(aref model)
{
	int k = TouchLegLib_Selected(model, "SHIPS_SCROLL");
	if (k < 0) UiError("crew: no ship of the scroll is the current one");
	aref row = TouchLib_Item(model, "SHIPS_SCROLL.rows", k);
	return row.id;
}

int TouchLegCrew_Kept(string side)
{
	if (!CheckAttribute(&NullCharacter, "TavernBak." + side + ".Quantity")) return 0;
	return sti(NullCharacter.TavernBak.(side).Quantity);
}

// The number of the first of `nodes` the window has (the binding's nodes always give one), a failure naming it.
int TouchLegCrew_Figure(aref model, string nodes)
{
	string node = TouchLegLib_Exit(model, nodes);
	if (node == "") UiError("crew: the window has none of " + nodes);
	return UiAmount(model.(node).label, node);
}

// The ship's other lines, by what each is of: its upkeep and how long its supplies last.
string TouchLegCrew_Notes[4] = {"MONEY_SHIP", "FOOD_SHIP", "RUM_SHIP", "MEDICAMENT_SHIP"};
string TouchLegCrew_Of[4] = {"money", "food", "rum", "medicine"};

void TouchAdpCrew_State(aref ui, aref out)
{
	aref model = TouchLegLib_Model(ui);
	DeleteAttribute(out, "");
	out.title = TouchLegLib_Label(model, "TITLE");
	if (out.title == "") out.title = UiOneLine(TouchLegLib_Label(model, "STORECAPTION1"));
	aref ships;
	makearef(ships, out.ships);
	TouchLegLib_Choices(model, "SHIPS_SCROLL", ships);
	out.aboard = TouchLegCrew_Figure(model, ui.data.aboard);
	out.ashore = TouchLegCrew_Figure(model, ui.data.ashore);
	// SetBackupQty keeps both crews as they were before the amount set (the window's origin); a crew without a
	// Quantity is none, as the game's int() reads it (Caribbean Legend's tavern with no men left).
	if (!CheckAttribute(&NullCharacter, "TavernBak.Hero") || !CheckAttribute(&NullCharacter, "TavernBak.Tavern"))
		UiError("crew: the game kept no crews before the amount (NullCharacter.TavernBak)");
	out.base = TouchLegCrew_Kept("Hero");
	out.baseAshore = TouchLegCrew_Kept("Tavern");
	out.price = TouchLegCrew_Figure(model, ui.data.price);
	string result = TouchLegLib_Label(model, "QTY_Result");
	out.cost = 0;
	if (UiHasAmount(result)) out.cost = UiAmount(result, "QTY_Result");
	out.edit = UiOffers("QTY_EDIT", "edit");
	out.confirm = false;
	out.reason = "";
	string ok = TouchLegLib_Ok(model);
	if (ok != "")
	{
		out.confirm = UiOffers(ok, "press");
		out.reason = model.(ok).reason;
	}
	object purse;
	out.purse = "";
	if (TouchLegLib_Purse(model, &purse)) out.purse = purse.value;
	aref notes;
	makearef(notes, out.notes);
	for (int i, string node: TouchLegCrew_Notes)
	{
		string note = UiOneLine(TouchLegLib_Label(model, node));
		if (note == "") continue;
		aref at = TouchLib_Add(notes, "n");
		at.of = TouchLegCrew_Of[i];
		at.text = note;
	}
	ref captain = TouchLegLib_ScrollCaptain("SHIPS_SCROLL");
	aref crew;
	makearef(crew, out.ship);
	TouchLegLib_CrewLimits(captain, crew);
	TouchLegLib_Crew(model, "TABLE_CREW", "CREW_MORALE_TEXT", captain, crew);
	makearef(crew, out.tavern);
	TouchLegLib_Crew(model, "TABLE_CREW2", "CREW_MORALE_TEXT2", TouchLegCrew_Town(), crew);
}

void TouchAdpCrew_Offer(aref ui, int amount)
{
	aref model = TouchLegLib_Model(ui);
	TouchLegLib_Offer(model, amount, TouchLegCrew_Owner(model));
}

void TouchAdpCrew_Commit(aref ui, int amount)
{
	aref model = TouchLegLib_Model(ui);
	TouchLegLib_Confirm(model, amount, TouchLegCrew_Owner(model));
}

void TouchAdpCrew_Ship(aref ui, int ship)
{
	TouchLegLib_Choose(TouchLegLib_Model(ui), "SHIPS_SCROLL", ship);
}

void TouchAdpCrew_Leave(aref ui)
{
	UiBack(TouchLegLib_Exit(TouchLegLib_Model(ui), "EXIT_BTN"));
}

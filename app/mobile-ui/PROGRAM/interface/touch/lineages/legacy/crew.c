// SPDX-License-Identifier: GPL-3.0-only
// Crew hire from the interface hirecrew: the ships' scroll SHIPS_SCROLL, the two crews CREW_QTY / CREW_QTY2 with
// their tables, the amount window QTY_* (its edit takes the amount: ChangeQTY_EDIT clamps it and puts it on both
// crews at once, its OK confirms). Implements contracts/crew.c.
// data: aboard, ashore (the candidates of the nodes of both crews, the first the window
// has: TEHO writes them beside the tables, Caribbean Legend in its amount window); effects.{table (the
// window's table, where it has one, of what draws men or keeps them away: a cell's effectID, icon1 the arrow of its strength), title (the
// string key of its heading, <title>_descr its text), word (the prefix of an effect's string key)}.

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
	// the window writes the price into a sentence that may have a figure of its own ("Hire price per 1 sailor 224 pesos")
	out.price = UiGameInt("iPriceSailor");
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
	TouchLegLib_Notes(model, out);
	ref captain = TouchLegLib_ScrollCaptain("SHIPS_SCROLL");
	aref crew;
	makearef(crew, out.ship);
	TouchLegLib_CrewLimits(captain, crew);
	TouchLegLib_Crew(model, "TABLE_CREW", "CREW_MORALE_TEXT", captain, crew);
	out.more = "";
	if (sti(out.ashore) > 0)
	{
		out.more = UiText("trade.limit");
		if (out.purse != "" && UiAmount(out.purse, "our money") - sti(out.cost) < sti(out.price)) out.more = UiText("trade.no_money");
		if (sti(out.aboard) >= sti(crew.holds)) out.more = UiText("crew.full");
	}
	makearef(crew, out.tavern);
	TouchLegLib_Crew(model, "TABLE_CREW2", "CREW_MORALE_TEXT2", TouchLegCrew_Town(), crew);
	if (CheckAttribute(model, ui.data.effects.table)) TouchLegCrew_Effects(ui, out);
}

// The effects as the window's script keeps them by cell; a cell without an effectID is an empty one.
void TouchLegCrew_Effects(aref ui, aref out)
{
	aref data, rows, items;
	makearef(data, ui.data.effects);
	string table = data.table;
	makearef(rows, GameInterface.(table));
	makearef(items, out.effects.items);
	for (int r = 0; r < GetAttributesNum(rows); r++)
	{
		aref cells = GetAttributeN(rows, r);
		for (int c = 0; c < GetAttributesNum(cells); c++)
		{
			aref cell = GetAttributeN(cells, c);
			if (!CheckAttribute(cell, "effectID")) continue;
			string arrow = cell.icon1.image;
			string word = data.word + cell.effectID;
			aref at = TouchLib_Add(items, "i");
			at.label = XI_ConvertString(word);
			at.text = XI_ConvertString(word + "_descr");
			at.level = 0;
			for (int n = 1; n <= 3; n++)
			{
				if (arrow == "arrowup" + n) at.level = n;
				if (arrow == "arrowdown" + n) at.level = -n;
			}
			if (sti(at.level) == 0) UiError("crew: the strength of " + word + " is an unknown picture " + arrow);
		}
	}
	if (GetAttributesNum(items) == 0) { DeleteAttribute(out, "effects"); return; }
	out.effects.title = XI_ConvertString(data.title);
	out.effects.text = XI_ConvertString(data.title + "_descr");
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

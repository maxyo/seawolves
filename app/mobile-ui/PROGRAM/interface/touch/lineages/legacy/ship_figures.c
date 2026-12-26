// SPDX-License-Identifier: GPL-3.0-only
// The ship's own lines of the common set's window, which it binds (implements contracts/ship_figures.c): its card, the figures of TABLE_OTHER
// (rows by their game ids, "now / most" written), the crew's limits and quality, the morale button.

void TouchAdpShipFigures_Read(aref ui, aref model, ref chr, aref out)
{
	TouchLegShipFigures_Ship(ui, model, chr, out);
	aref quality;
	makearef(quality, out.quality);
	TouchLegLib_Crew(model, "TABLE_CREW", "CREW_MORALE_TEXT", chr, quality);
	TouchLegLib_ButtonAs(model, "CREW_MORALE_BUTTON", out, "morale");
}

void TouchLegShipFigures_Ship(aref ui, aref model, ref chr, aref out)
{
	ref hero = GetMainCharacter();
	ref real = GetRealShip(sti(chr.Ship.Type));
	object ship = {name = "", type = XI_ConvertString(real.BaseName),
	               rank = TouchLib_Trim(TouchLegLib_Label(model, "SHIP_RANK")),
	               captain = TouchLib_Trim(TouchLegLib_Label(model, "HERO_NAME")), companion = chr.id != hero.id,
	               about = true, rename = false, exchange = false};
	if (CheckAttribute(model, "EDIT_BOX"))
	{
		ship.name = TouchLib_Trim(model.EDIT_BOX.value);
		// CheckForRename gives the field focus only for a ship of the hero's own company.
		ship.rename = GetShipRemovable(chr) && UiOffers("EDIT_BOX", "edit");
	}
	aref at;
	makearef(at, out.ship);
	CopyAttributes(at, &ship);
	aref image;
	makearef(image, out.ship.image);
	if (!TouchLegLib_NodeImage(model, "SHIP_BIG_PICTURE", image)) DeleteAttribute(out, "ship.image");
	aref figures;
	makearef(figures, out.figures);
	object keys = {Hull = "hull", Sails = "sails", Speed = "speed", Maneuver = "turn", AgainstWind = "upwind",
	               Capacity = "capacity"};
	for (int k = 0; k < TouchLib_Count(model, "TABLE_OTHER.rows"); k++)
	{
		aref row = TouchLib_Item(model, "TABLE_OTHER.rows", k);
		string id = row.id;
		string text = TouchLegLib_Cell(row, 2);
		if (CheckAttribute(&keys, id))
		{
			aref figure = TouchLib_Add(figures, "f");
			figure.key = keys.(id);
			figure.label = TouchLib_Trim(TouchLegLib_Cell(row, 1));
			TouchLegShipFigures_Pair(text, id, figure);
			figure.text = TouchLib_Trim(text);
		}
		if (id == "Crew")
		{
			// "count : least / full"
			out.crew.count = UiAmount(text, "the crew");
			int colon = findSubStr(text, ":", 0);
			if (colon < 0) UiError("ship: the crew row '" + text + "' has no limits");
			aref limits;
			makearef(limits, out.crew.limits);
			TouchLegShipFigures_Pair(TouchLib_Cut(text, colon + 1, strlen(text)), id, limits);
			out.crew.least = limits.now;
			out.crew.full = limits.most;
			DeleteAttribute(out, "crew.limits");
		}
		if (id == "CannonType")
		{
			out.guns.label = TouchLib_Trim(TouchLegLib_Cell(row, 1));
			out.guns.text = TouchLib_Trim(text);
			out.guns.can = CheckAttribute(row, "offers.activate");
		}
		if (id == "sCannons")
		{
			int slash = findSubStr(text, "/", 0);
			out.guns.most = "";
			if (slash >= 0) out.guns.most = TouchLib_Trim(TouchLib_Cut(text, slash + 1, strlen(text)));
			else slash = strlen(text);
			out.guns.caliber = TouchLib_Trim(TouchLib_Cut(text, 0, slash));
		}
	}
	// interface_utils.c SetShipOTHERTable writes the Crew row for every ship it fills
	if (!CheckAttribute(out, "crew.count")) UiError("ship: the game's TABLE_OTHER has no Crew row");
}

// "now / most" (most -1 without the slash) of the game's text, whole numbers.
void TouchLegShipFigures_Pair(string text, string what, aref out)
{
	out.now = UiAmount(text, what);
	out.most = -1;
	int slash = findSubStr(text, "/", 0);
	if (slash >= 0) out.most = UiAmount(TouchLib_Cut(text, slash + 1, strlen(text)), what);
}

// The guns' row of the window's lines opens their window (its activate).
void TouchAdpShipFigures_Guns(aref ui, aref model)
{
	int k = TouchLegLib_RowOf(model, "TABLE_OTHER", "CannonType");
	if (k < 0) UiError("ship: no guns row to open");
	TouchLegLib_Act(model, "TABLE_OTHER", k, "activate");
}

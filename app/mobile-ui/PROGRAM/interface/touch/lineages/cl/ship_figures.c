// SPDX-License-Identifier: GPL-3.0-only
// The ship's own lines of Caribbean Legend's window, which it binds (implements contracts/ship_figures.c): its window writes the ship's figures
// as words and numbers of their own (TABLE_OTHER: the game's picture, caption and value) beside the gauges it fills
// for the hull, the crew and the sails and the hold's load, the crew's experience and morale as words in TABLE_CREW with the figures it wrote them from in its
// userdata, and the upkeep and the ship's power as captions. Its guns' count row opens its guns' window
// (CANNONS_BUTTON); its crew's morale and training are buttons whose costs the game asks in its own popup; the ship's
// traits are pictures the window's own tooltip function describes; the supplies a table of pictures and counts.

void TouchAdpShipFigures_Read(aref ui, aref model, ref chr, aref out)
{
	ref hero = GetMainCharacter();
	object ship = {name = TouchLib_Trim(model.EDIT_BOX.value), type = TouchLib_Trim(TouchLegLib_Label(model, "SHIP_BASE_NAME")),
	               rank = TouchLib_Trim(TouchLegLib_Label(model, "SHIP_RANK")), captain = GetFullName(chr),
	               companion = chr.id != hero.id, about = false, rename = false, exchange = false};
	ship.rename = GetShipRemovable(chr) && UiOffers("EDIT_BOX", "edit");
	aref at;
	makearef(at, out.ship);
	CopyAttributes(at, &ship);
	aref image;
	makearef(image, out.ship.image);
	if (!TouchLegLib_NodeImage(model, "SHIP_BIG_PICTURE", image)) DeleteAttribute(out, "ship.image");
	// The window's gauges (XI_FillBar: GameInterface.StatusLine.<bar>.{Min, Max, Value}) are the hull's, the crew's and the
	// sails' state; the lines of TABLE_OTHER they stand for are not repeated.
	bool gauges = CheckAttribute(&GameInterface, "StatusLine.BAR_HP.Max");
	aref written, figures;
	makearef(written, out.written);
	makearef(figures, out.figures);
	for (int k = 0; k < TouchLib_Count(model, "TABLE_OTHER.rows"); k++)
	{
		aref row = TouchLib_Item(model, "TABLE_OTHER.rows", k);
		string label = TouchLib_Trim(TouchLegLib_Cell(row, 1));
		string value = TouchLib_Trim(UiOneLine(TouchLegLib_Cell(row, 2)));
		if (row.id == "Crew") out.crew.count = UiAmount(value, "the crew");
		if (gauges && row.id == "Hull")
		{
			aref hull = TouchLib_Add(figures, "f");
			hull.key = "hull";
			hull.label = label;
			hull.now = sti(GameInterface.StatusLine.BAR_HP.Value);
			hull.most = sti(GameInterface.StatusLine.BAR_HP.Max);
			continue;
		}
		if (gauges && row.id == "Crew") continue;
		// "load / most": the hold's gauge.
		int slash = findSubStr(value, "/", 0);
		if (row.id == "Capacity" && slash > 0)
		{
			aref hold = TouchLib_Add(figures, "f");
			hold.key = "capacity";
			hold.label = label;
			hold.now = UiAmount(TouchLib_Cut(value, 0, slash), "the load");
			hold.most = UiAmount(TouchLib_Cut(value, slash + 1, strlen(value)), "the deadweight");
			continue;
		}
		if (row.id == "CannonType" && CheckAttribute(model, "CANNONS_BUTTON"))
		{
			out.guns.label = label;
			out.guns.text = value;
			out.guns.can = UiOffers("CANNONS_BUTTON", "press");
			continue;
		}
		aref line = TouchLib_Add(written, "r");
		line.label = label;
		line.value = value;
		line.icon = "";
		line.image = "";
		makearef(image, line.image);
		TouchLegLib_Picture(row, 0, image);
	}
	if (!CheckAttribute(out, "crew.count")) UiError("ship: the game's TABLE_OTHER has no crew row");
	out.crew.least = -1;
	out.crew.full = -1;
	if (gauges)
	{
		out.crew.count = sti(GameInterface.StatusLine.BAR_CREW.Value);
		out.crew.full = sti(GameInterface.StatusLine.BAR_CREW.Max);
		aref sails = TouchLib_Add(figures, "f");
		sails.key = "sails";
		sails.label = "";
		sails.now = sti(GameInterface.StatusLine.BAR_SP.Value);
		sails.most = sti(GameInterface.StatusLine.BAR_SP.Max);
	}
	// The upkeep and the ship's power: a caption, then its figures.
	string caption;
	for (int c = 0; c < 2; c++)
	{
		caption = "TEXT_MONEY_SHIP";
		if (c == 1) caption = "TEXT_SHIP_POWER";
		string text = TouchLib_Trim(UiOneLine(TouchLegLib_Label(model, caption)));
		if (text != "")
		{
			aref fact = TouchLib_Add(written, "r");
			int digit = TouchLib_FindDigit(text, 0, true);
			fact.label = text;
			fact.value = "";
			if (digit > 0)
			{
				fact.label = TouchLib_Trim(TouchLib_Cut(text, 0, digit));
				fact.value = TouchLib_Trim(TouchLib_Cut(text, digit, strlen(text)));
			}
			fact.icon = "";
			if (c == 0) fact.icon = "money";
			fact.image = "";
		}
	}
	aref quality;
	makearef(quality, out.quality);
	TouchLegLib_Crew(model, "TABLE_CREW", "", chr, quality);
	TouchLegLib_ButtonAs(model, "CREW_MORALE_BUTTON", out, "morale");
	TouchLegLib_ButtonAs(model, "CREW_EXP_BUTTON", out, "training");
	TouchClShipFigures_Traits(model, chr, out);
	TouchClShipFigures_Supplies(model, out);
}

// The ship's speciality and trait (SHIP_PERK1, SHIP_PERK2), described by the window's tooltip function.
void TouchClShipFigures_Traits(aref model, ref chr, aref out)
{
	aref traits;
	makearef(traits, out.traits);
	for (int n = 1; n <= 2; n++)
	{
		string node = "SHIP_PERK" + n;
		object image;
		if (!TouchLegLib_NodeImage(model, node, &image)) continue;
		string header = "";
		string text = "";
		string more = "";
		string last = "";
		string picture = "";
		string group = "";
		string groupPicture = "";
		call ("SetShipPerksTooltip")(chr, node, &header, &text, &more, &last, &picture, &group, &groupPicture);
		aref at = TouchLib_Add(traits, "t");
		aref shown;
		makearef(shown, at.image);
		CopyAttributes(shown, &image);
		at.title = TouchLib_Trim(UiPlainText(header));
		string plain = TouchLib_Trim(UiPlainText(text));
		int line = findSubStr(plain, TouchLib_Newline(), 0);
		at.name = plain;
		if (line > 0) at.name = TouchLib_Cut(plain, 0, line);
		at.text = TouchLegLib_StockText(UiPlainText(text + TouchLib_Newline() + last));
	}
}

// The supplies TABLE_SUPPLIES writes: each cell a good's picture and its stock as the window writes it, named as the
// window's own tooltip names it (the good of the cell's userdata.goodIdx).
void TouchClShipFigures_Supplies(aref model, aref out)
{
	aref supplies;
	makearef(supplies, out.supplies);
	for (int r = 0; r < TouchLib_Count(model, "TABLE_SUPPLIES.rows"); r++)
	{
		aref row = TouchLib_Item(model, "TABLE_SUPPLIES.rows", r);
		aref cells;
		makearef(cells, row.cells);
		for (int c = 0; c < GetAttributesNum(cells); c++)
		{
			aref cell = GetAttributeN(cells, c);
			object image;
			if (!TouchLegLib_Image(cell, &image)) continue;
			aref at = TouchLib_Add(supplies, "s");
			aref shown;
			makearef(shown, at.image);
			CopyAttributes(shown, &image);
			at.value = TouchLib_Trim(cell.text);
			string cellPath = "TABLE_SUPPLIES.tr" + (r + 1) + ".td" + (c + 1) + ".userdata.goodIdx";
			if (!CheckAttribute(&GameInterface, cellPath)) UiError("supplies: the window wrote no good for " + cellPath);
			at.name = GetGoodName(&Goods[sti(GameInterface.(cellPath))]);
		}
	}
}

void TouchAdpShipFigures_Guns(aref ui, aref model)
{
	UiSend("CANNONS_BUTTON", "press", "");
}

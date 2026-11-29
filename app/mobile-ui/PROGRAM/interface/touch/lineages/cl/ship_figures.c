// SPDX-License-Identifier: GPL-3.0-only
// The ship's own lines of Caribbean Legend's window, which it binds (implements contracts/ship_figures.c): its window writes the ship's figures
// as words and numbers of their own (TABLE_OTHER: the game's picture, caption and value) beside the gauges it fills
// for the hull, the crew and the sails, the crew's experience and morale as words in TABLE_CREW with the figures it wrote them from in its
// userdata, and the upkeep and the ship's power as captions.

void TouchAdpShipFigures_Read(aref ui, aref model, ref chr, aref out)
{
	ref hero = GetMainCharacter();
	object ship = {name = TouchLib_Trim(model.EDIT_BOX.value), type = TouchLib_Trim(TouchLegLib_Label(model, "SHIP_BASE_NAME")),
	               rank = TouchLib_Trim(TouchLegLib_Label(model, "SHIP_RANK")), captain = GetFullName(chr),
	               companion = chr.id != hero.id, rename = false, exchange = false};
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
	// The experience row first, the morale row second (XI_UpdateCrewTable).
	if (TouchLib_Count(model, "TABLE_CREW.rows") != 2) UiError("ship: the game's TABLE_CREW is not its experience and morale");
	aref quality;
	makearef(quality, out.quality);
	aref exp = TouchLib_Item(model, "TABLE_CREW.rows", 0);
	aref groups;
	makearef(groups, quality.groups);
	aref group = TouchLib_Add(groups, "g");
	group.label = TouchLib_Trim(TouchLegLib_Cell(exp, 0));
	group.value = sti(GameInterface.TABLE_CREW.userdata.exp);
	group.word = TouchLib_Trim(TouchLegLib_Cell(exp, 1));
	aref morale = TouchLib_Item(model, "TABLE_CREW.rows", 1);
	quality.morale = sti(GameInterface.TABLE_CREW.userdata.morale);
	quality.moraleWord = TouchLib_Trim(TouchLegLib_Cell(morale, 1));
}

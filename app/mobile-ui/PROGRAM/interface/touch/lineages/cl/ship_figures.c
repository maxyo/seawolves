// SPDX-License-Identifier: GPL-3.0-only
// The ship's own lines of Caribbean Legend's window, which it binds (implements contracts/ship_figures.c): its window writes the ship's figures
// as words and numbers of their own (TABLE_OTHER: the game's picture, caption and value; the crew's count without
// limits), the crew's experience and morale as words in TABLE_CREW with the figures it wrote them from in its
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
	aref written;
	makearef(written, out.written);
	for (int k = 0; k < TouchLib_Count(model, "TABLE_OTHER.rows"); k++)
	{
		aref row = TouchLib_Item(model, "TABLE_OTHER.rows", k);
		aref line = TouchLib_Add(written, "r");
		line.label = TouchLib_Trim(TouchLegLib_Cell(row, 1));
		line.value = TouchLib_Trim(UiOneLine(TouchLegLib_Cell(row, 2)));
		line.image = "";
		makearef(image, line.image);
		TouchLegLib_Picture(row, 0, image);
		if (row.id == "Crew") out.crew.count = UiAmount(line.value, "the crew");
	}
	if (!CheckAttribute(out, "crew.count")) UiError("ship: the game's TABLE_OTHER has no crew row");
	out.crew.least = -1;
	out.crew.full = -1;
	string caption;
	for (int c = 0; c < 2; c++)
	{
		caption = "TEXT_MONEY_SHIP";
		if (c == 1) caption = "TEXT_SHIP_POWER";
		string text = TouchLib_Trim(UiOneLine(TouchLegLib_Label(model, caption)));
		if (text != "")
		{
			aref fact = TouchLib_Add(written, "r");
			fact.label = text;
			fact.value = "";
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

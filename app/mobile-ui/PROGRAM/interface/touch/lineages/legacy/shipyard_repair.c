// SPDX-License-Identifier: GPL-3.0-only
// The repair window's parts by its arrows (REPAIR_LEFT_*, REPAIR_RIGHT_*) and the percents RepairStatShow writes
// between them (REPAIR_QTY_*). Implements contracts/shipyard_repair.c.

void TouchAdpShipyardRepair_Parts(aref ui, aref model, aref parts)
{
	TouchLegShipyardRepair_Part(model, "hull", "REPAIR_QTY_H", "Hull", parts);
	TouchLegShipyardRepair_Part(model, "sails", "REPAIR_QTY_S", "Sails", parts);
}

// A part ("55%": what it is and what the order adds), named by its figure.
void TouchLegShipyardRepair_Part(aref model, string key, string node, string figure, aref parts)
{
	if (!CheckAttribute(model, node)) UiError("shipyard: the repair window has no " + node);
	object part = {key = key, label = "", whole = false, amount = UiAmount(model.(node).label, node), percent = -1,
	               state = "", price = "", sound = false};
	int k = TouchLegLib_RowOf(model, "TABLE_OTHER", figure);
	if (k >= 0) part.label = TouchLegLib_Cell(TouchLib_Item(model, "TABLE_OTHER.rows", k), 1);
	aref at = TouchLib_Add(parts, "p");
	CopyAttributes(at, &part);
}

// The arrows of a part move its order by one a press (shipyard.c ProcessCommandExecute: a click is ±1) and
// ClickRepairArror stops them where the purse or the part ends; the build shows where it stopped.
void TouchAdpShipyardRepair_Order(aref model, aref part, int amount)
{
	string node = "H";
	if (part.key == "sails") node = "S";
	int shown = sti(part.amount);
	string arrow = "REPAIR_RIGHT_" + node;
	if (amount < shown) arrow = "REPAIR_LEFT_" + node;
	for (int i = 0; i < abs(amount - shown); i++) UiSend(arrow, "press", "");
}

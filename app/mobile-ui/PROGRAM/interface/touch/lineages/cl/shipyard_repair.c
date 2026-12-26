// SPDX-License-Identifier: GPL-3.0-only
// Caribbean Legend's repair window: a check per part (CHECKBOX_*), which it repairs whole or not at all. What a part is
// now the window reads from the ship's captain (refCharacter); what it takes for each ordered part it says in the hint
// over its sum, from ShipyardGetRepairQuote (an older build has the sum alone). Implements contracts/shipyard_repair.c.

void TouchAdpShipyardRepair_Parts(aref ui, aref model, aref parts)
{
	ref chr = GetCharacter(UiGameInt("refCharacter.index"));
	object quote;
	if (CheckFunction("ShipyardGetRepairQuote")) call ("ShipyardGetRepairQuote")(&quote);
	// the window orders what the whole percents leave to 100 (ClickRepairArror)
	int hull = makeint(GetHullPercent(chr));
	int sails = makeint(GetSailPercent(chr));
	TouchClShipyardRepair_Part(model, "hull", "CHECKBOX_HULL", hull, "", hull >= 100, &quote, parts);
	TouchClShipyardRepair_Part(model, "sails", "CHECKBOX_SAILS", sails, "", sails >= 100, &quote, parts);
	string worn = DLG_Convert("Cannon_health_" + CAN_HumanCannonsHealthLevel(CAN_GetMostDamagedBortHealth(chr)),
	                          "ShipsDescribe.txt");
	bool sound = false;
	string storeOf = "ShipyardGetStore";
	if (CheckFunction(storeOf))
	{
		ref store = call storeOf();
		sound = GetAllCannonsRepairCost(chr, store) == 0;
	}
	TouchClShipyardRepair_Part(model, "cannons", "CHECKBOX_CANNONS", -1, worn, sound, &quote, parts);
}

void TouchClShipyardRepair_Part(aref model, string key, string check, int percent, string state, bool sound,
                                 ref quote, aref parts)
{
	if (!CheckAttribute(model, check)) UiError("shipyard: the repair window has no " + check);
	object part = {key = key, label = TouchLib_Trim(model.(check).label), whole = true, amount = 0,
	               percent = percent, state = state, price = "", sound = sound};
	if (model.(check).value == "1")
	{
		part.amount = 100;
		if (CheckAttribute(quote, key)) part.price = quote.(key);
	}
	aref at = TouchLib_Add(parts, "p");
	CopyAttributes(at, &part);
}

void TouchAdpShipyardRepair_Order(aref model, aref part, int amount)
{
	object checks = {hull = "CHECKBOX_HULL", sails = "CHECKBOX_SAILS", cannons = "CHECKBOX_CANNONS"};
	// toggled when the order asked differs from the check
	if ((amount > 0) != (sti(part.amount) > 0)) UiSend(checks.(part.key), "toggle", "");
}

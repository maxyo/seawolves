// SPDX-License-Identifier: GPL-3.0-only
// Caribbean Legend's abilities window for the common character adapter (implements contracts/character_window.c;
// the window's binding is this part's): its hero view writes no card, so the card is the person's figures the game
// keeps; its perks are pictures PERK_<id> of the group shown, a press opens the game's perk window (PERKWINDOW, its
// PERKACCEPT offered when the game lets the perk be taken); the help is the game's description of a skill.

// Learning a perk, until the game has answered: perk (its picture pressed, then the window's accept);
// refused.{perk, key}: the state in which the game refused it (TouchClCharacterWindow_Key).
object TouchClCharacterWindow;

void TouchAdpCharacterWindow_Card(aref ui, ref chr, aref out)
{
	aref model = TouchLegLib_Model(ui);
	object card = {name = GetFullName(chr), rank = XI_ConvertString("Rank"), rankValue = chr.rank, healthWord = "",
	               healthCaption = "", healthBad = false, reputation = "", salary = 0, portrait = ""};
	aref at;
	makearef(at, out.card);
	CopyAttributes(at, &card);
	if (CheckAttribute(model, "REPUTATION_STR")) at.reputation = TouchLib_Trim(TouchLegLib_Label(model, "REPUTATION_STR"));
	aref portrait;
	makearef(portrait, at.portrait);
	TouchLegLib_NodeImage(model, "CHARACTER_BIG_PICTURE", portrait);
	at.health.now = makeint(LAi_GetCharacterHP(chr));
	at.health.max = makeint(LAi_GetCharacterMaxHP(chr));
	if (!CheckAttribute(chr, "chr_ai.energy")) UiError("character: " + chr.id + " has no energy");
	at.energy.now = makeint(stf(chr.chr_ai.energy));
	at.energy.max = makeint(LAi_GetCharacterMaxEnergy(chr));
	at.standing.caption = "";
	if (CheckAttribute(model, "LOYALITY_STR")) at.standing.caption = TouchLib_Trim(TouchLegLib_Label(model, "LOYALITY_STR"));
	at.standing.value = "";
	at.standing.authority = false;
	if (sti(chr.index) == GetMainCharacterIndex())
	{
		if (CheckAttribute(chr, "reputation.authority"))
		{
			at.standing.value = chr.reputation.authority;
			at.standing.authority = true;
		}
		return;
	}
	at.standing.value = TouchLegLib_Loyalty(chr);
	at.salary = GetMoneyForOfficerFull(chr);
}

// The perks of the group shown, as the game draws them: a picture PERK_<id> each, its state the game's own word.
void TouchAdpCharacterWindow_Perks(aref ui, ref chr, aref out)
{
	aref model = TouchLegLib_Model(ui);
	out.perks.complete = false;
	aref nodes;
	makearef(nodes, out.perks.nodes);
	out.perks.edges = "";
	bool hero = sti(chr.index) == GetMainCharacterIndex();
	for (int k = 0; k < GetAttributesNum(model); k++)
	{
		string name = GetAttributeName(GetAttributeN(model, k));
		if (!TouchLib_StartsWith(name, "PERK_")) continue;
		string perk = TouchLib_Cut(name, 5, strlen(name));
		if (!CheckAttribute(&ChrPerksList, "list." + perk)) UiError("character: the game has no perk " + perk);
		aref entity;
		makearef(entity, ChrPerksList.list.(perk));
		string reason = "";
		CanTakePerk(chr, entity, &reason);
		aref node = TouchLib_Add(nodes, "n");
		node.id = perk;
		node.label = GetConvertStrB(perk, "AbilityDescribe.txt");
		node.text = TouchLegLib_StockText(GetPerkDescribe(entity, chr));
		node.ship = CheckAttribute(entity, "BaseType") && entity.BaseType == "ship";
		node.learned = reason == "alreadyHave";
		node.officer = hero && !sti(node.learned) && GetOfficersPerkUsing(chr, perk);
		node.table = true;
		aref image;
		makearef(image, node.image);
		TouchLegLib_NodeImage(model, name, image);
	}
}

// The game's description of the skill (its tooltip's first part; the rest it computes in the window's own scripts).
void TouchAdpCharacterWindow_Help(aref ui, string table, string id, ref chr, aref out)
{
	out.text = TouchLegLib_StockText(GetRPGText(id));
	out.base = "";
}

bool TouchAdpCharacterWindow_Open(aref model)
{
	return CheckAttribute(model, "PERKWINDOW_CAPTION");
}

// The window closes only by the game's own back or a press elsewhere: there is no node to close it with.
bool TouchAdpCharacterWindow_Close(aref model)
{
	return false;
}

void TouchAdpCharacterWindow_Drop()
{
	DeleteAttribute(&TouchClCharacterWindow, "perk");
}

void TouchAdpCharacterWindow_Learn(aref ui, string perk)
{
	TouchClCharacterWindow.perk = perk;
	UiSend("PERK_" + perk, "press", "");
}

// What the game's answer to a perk depends on: whose, the free points of its group and the perks learned.
string TouchClCharacterWindow_Key(aref out, string perk)
{
	string group = "self";
	if (sti(out.groupShip)) group = "ship";
	int learned = 0;
	for (int n = 0; n < TouchLib_Count(out, "perks.nodes"); n++)
	{
		aref node = TouchLib_Item(out, "perks.nodes", n);
		if (sti(node.learned)) learned++;
	}
	return out.character + "/" + group + "/" + perk + "/" + out.free.(group) + "/" + learned;
}

bool TouchAdpCharacterWindow_Follow(aref ui, aref out)
{
	if (UiFirst()) DeleteAttribute(&TouchClCharacterWindow, "");
	bool sent = false;
	string answer = UiAnswer();
	if (answer == "" || answer == "refused") TouchAdpCharacterWindow_Drop();
	if (CheckAttribute(&TouchClCharacterWindow, "perk") && answer != "waiting" && out.window == "perk")
	{
		string perk = TouchClCharacterWindow.perk;
		TouchAdpCharacterWindow_Drop();
		if (CheckAttribute(ui, "model.PERKACCEPT") && UiOffers("PERKACCEPT", "press"))
		{
			UiSend("PERKACCEPT", "press", "");
			sent = true;
		}
		else
		{
			TouchClCharacterWindow.refused.perk = perk;
			TouchClCharacterWindow.refused.key = TouchClCharacterWindow_Key(out, perk);
		}
	}
	out.learning = CheckAttribute(&TouchClCharacterWindow, "perk");
	out.refused = "";
	if (CheckAttribute(&TouchClCharacterWindow, "refused.key"))
		if (TouchClCharacterWindow.refused.key == TouchClCharacterWindow_Key(out, TouchClCharacterWindow.refused.perk))
			out.refused = TouchClCharacterWindow.refused.perk;
	return sent;
}

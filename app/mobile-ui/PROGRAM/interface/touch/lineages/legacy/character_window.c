// SPDX-License-Identifier: GPL-3.0-only
// The parts of the hero windows lscchar_all and character the game draws its own way (implements
// contracts/character_window.c; the binding of both windows is this part's): the card of TABLE_OTHER, the perk table
// TABLE_PERKS of the group shown with the game's perk window over it, and the help recorded while the game computes
// a value.

// Learning a perk, until the game has answered: perk (its row selected, its window opened, then accepted), stage
// "open" once the row was opened; refused.{perk, key}: the state in which the game refused it (LearnKey).
object TouchLegCharacterWindow;

// "90 / 120" of a TABLE_OTHER row as {now, max}.
void TouchLegCharacterWindow_Bar(string text, string what, aref out)
{
	int slash = findSubStr(text, "/", 0);
	if (slash < 0) UiError("character: the game's " + what + " row has no maximum: '" + text + "'");
	out.now = UiAmount(TouchLib_Cut(text, 0, slash), what);
	out.max = UiAmount(TouchLib_Cut(text, slash + 1, strlen(text)), what);
}

// The loyalty word as the game's officer windows write it (interface_utils.c SetOTHERMiniTable).
string TouchAdpCharacterWindow_Loyalty(ref chr)
{
	return XI_ConvertString(GetLoyalityName(makeint(GetCharacterLoyality(chr) * 100 / MAX_LOYALITY)));
}

void TouchAdpCharacterWindow_Card(aref ui, ref chr, aref out)
{
	aref model = TouchLegLib_Model(ui);
	aref card;
	makearef(card, out.card);
	card.name = TouchLib_Trim(TouchLegLib_Label(model, "HERO_NAME"));
	card.rank = "";
	card.rankValue = "";
	card.healthWord = "";
	card.healthCaption = "";
	card.healthBad = false;
	aref bar;
	aref facts;
	makearef(facts, card.facts);
	for (int k = 0; k < TouchLib_Count(model, "TABLE_OTHER.rows"); k++)
	{
		aref row = TouchLib_Item(model, "TABLE_OTHER.rows", k);
		string caption = TouchLib_Trim(TouchLegLib_Cell(row, 1));
		string value = TouchLib_Trim(TouchLegLib_Cell(row, 2));
		if (row.id == "Rank") { card.rank = caption; card.rankValue = value; }
		if (row.id == "Life") { makearef(bar, card.health); TouchLegCharacterWindow_Bar(value, "Life", bar); continue; }
		if (row.id == "Energy") { makearef(bar, card.energy); TouchLegCharacterWindow_Bar(value, "Energy", bar); continue; }
		if (row.id == "Health")
		{
			// The game colours a bad health word (character_all.c SetVariable): not white, little green.
			card.healthWord = value;
			card.healthCaption = caption;
			card.healthBad = false;
			if (CheckAttribute(row, "cells.c2.color"))
			{
				string color = row.cells.c2.color;
				card.healthBad = color != "ffffff" && findSubStr("01234567", TouchLib_Cut(color, 2, 3), 0) >= 0;
			}
			continue;
		}
		// character.c writes the experience of what its cursor stands on in a line of its own, without a caption, below
		// the empty NextExp line: the hero's card tells the experience of the hero's rank there.
		if (caption == "") continue;
		if (row.id == "NextExp") value = GetCharacterRankRateCur(chr) + " / " + GetCharacterRankRate(chr);
		if (value == "") continue;
		aref fact = TouchLib_Add(facts, "f");
		fact.caption = caption;
		fact.value = value;
	}
	// character_all.c FillSkillTables always writes both rows
	if (!CheckAttribute(card, "health.now")) UiError("character: the game's TABLE_OTHER has no Life row");
	if (!CheckAttribute(card, "energy.now")) UiError("character: the game's TABLE_OTHER has no Energy row");
	card.reputation = TouchLib_Trim(TouchLegLib_Label(model, "REPUTATION_STR"));
	card.portrait = "";
	aref portrait;
	makearef(portrait, card.portrait);
	TouchLegLib_NodeImage(model, "CHARACTER_BIG_PICTURE", portrait);
	// The game's LOYALITY bar: the hero's authority (character_all.c SetVariable), an officer's loyalty word.
	card.standing.caption = TouchLib_Trim(TouchLegLib_Label(model, "LOYALITY_STR"));
	card.standing.value = "";
	card.standing.authority = false;
	card.salary = 0;
	if (sti(chr.index) == GetMainCharacterIndex())
	{
		if (CheckAttribute(chr, "reputation.authority"))
		{
			card.standing.value = sti(chr.reputation.authority); // (whole, as the game shows it)
			card.standing.authority = true;
		}
		return;
	}
	card.standing.value = TouchAdpCharacterWindow_Loyalty(chr);
	card.salary = GetMoneyForOfficerFull(chr);
}

// The picture of a perk: our token where the binding names one, else the table row's, else the game's atlas.
void TouchLegCharacterWindow_PerkImage(aref ui, aref model, string perk, string key, bool learned, aref out)
{
	if (CheckAttribute(ui, "data.perkIcons." + perk))
	{
		out.kind = "token";
		out.icon = ui.data.perkIcons.(perk);
		out.enamel = "iron";
		if (learned) out.enamel = "red";
		return;
	}
	if (key != "")
	{
		aref row;
		makearef(row, model.TABLE_PERKS.rows.(key));
		if (TouchLegLib_Image(row.cells.c0, out)) return;
	}
	out.kind = "atlas";
	out.group = "PERK_DISABLE";
	if (learned) out.group = "PERK_ENABLE";
	out.image = perk;
}

// The perks of the shown group's table and, as the game links them (ChrPerksList.list.<perk>.condition: every one
// of them needed), each perk they need, also of the other group, breadth first in the table's order.
void TouchAdpCharacterWindow_Perks(aref ui, ref chr, aref out)
{
	aref model = TouchLegLib_Model(ui);
	aref nodes, edges;
	makearef(nodes, out.perks.nodes);
	makearef(edges, out.perks.edges);
	object seen; // perk id -> listed (attribute names compare without case, as the game's ids do)
	for (int k = 0; k < TouchLib_Count(model, "TABLE_PERKS.rows"); k++)
	{
		aref row = TouchLib_Item(model, "TABLE_PERKS.rows", k);
		string id = row.id;
		if (CheckAttribute(&seen, id)) continue;
		seen.(id) = true;
		aref node = TouchLib_Add(nodes, "n");
		node.id = id;
		node.key = GetAttributeName(row);
	}
	bool hero = sti(chr.index) == GetMainCharacterIndex();
	for (int n = 0; n < GetAttributesNum(nodes); n++)
	{
		node = GetAttributeN(nodes, n);
		string perk = node.id;
		if (!CheckAttribute(&ChrPerksList, "list." + perk)) UiError("character: the game has no perk " + perk);
		node.table = node.key != "";
		// The table's own caption names its perks; the game's text the others.
		node.label = GetConvertStr(perk, "AbilityDescribe.txt");
		if (node.key != "")
		{
			string key = node.key;
			aref listed;
			makearef(listed, model.TABLE_PERKS.rows.(key));
			node.label = TouchLib_Trim(TouchLegLib_Cell(listed, 1));
		}
		node.text = TouchLegLib_StockText(GetConvertStr("perk" + perk, "AbilityDescribe.txt"));
		node.ship = CheckAttribute(&ChrPerksList, "list." + perk + ".BaseType") && ChrPerksList.list.(perk).BaseType == "ship";
		node.learned = CheckCharacterPerk(chr, perk);
		node.officer = hero && !sti(node.learned) && GetOfficersPerkUsing(chr, perk);
		// The game answers in its perk window only (ChoosePerk).
		node.can = true;
		node.why = "";
		node.price = "";
		aref image;
		makearef(image, node.image);
		TouchLegCharacterWindow_PerkImage(ui, model, perk, node.key, sti(node.learned), image);
		if (!CheckAttribute(&ChrPerksList, "list." + perk + ".condition")) continue;
		aref conditions;
		makearef(conditions, ChrPerksList.list.(perk).condition);
		for (int c = 0; c < GetAttributesNum(conditions); c++)
		{
			string need = GetAttributeName(GetAttributeN(conditions, c));
			aref edge = TouchLib_Add(edges, "e");
			edge.from = need;
			edge.to = perk;
			edge.met = CheckCharacterPerk(chr, need);
			if (CheckAttribute(&seen, need)) continue;
			seen.(need) = true;
			aref more = TouchLib_Add(nodes, "n");
			more.id = need;
			more.key = "";
		}
	}
	for (n = 0; n < GetAttributesNum(nodes); n++)
	{
		node = GetAttributeN(nodes, n);
		DeleteAttribute(node, "key");
	}
}

// What the game's answer to a perk depends on: whose, the group, the free points and the perks learned.
string TouchLegCharacterWindow_LearnKey(aref out, string perk)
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

// What the value of a skill row is made of: the game's own steps, recorded while it computes the value (while
// chr.SkillTrace exists GetCharacterSPECIALSimple / GetCharacterSkillSimple record their running value after each
// step), then the two steps outside those functions: an officer's higher skill taking the hero's place and a ship of
// a class the navigation does not reach.
void TouchAdpCharacterWindow_Help(aref ui, string table, string id, ref chr, aref out)
{
	out.text = TouchLegLib_StockText(GetRPGText(id));
	out.base = "";
	aref steps;
	makearef(steps, out.steps);
	bool special = table == "special";
	DelBakSkillAttr(chr);
	DeleteAttribute(chr, "SkillTrace");
	chr.SkillTrace = id;
	int own;
	if (special) own = GetCharacterSPECIALSimple(chr, id);
	else own = GetCharacterSkillSimple(chr, id);
	// The recorded steps are read before any other skill function runs (each would record into them).
	object recorded;
	aref traced;
	makearef(traced, chr.SkillTrace);
	CopyAttributes(&recorded, traced);
	DeleteAttribute(chr, "SkillTrace");
	int n = GetAttributesNum(&recorded);
	if (n == 0) return; // no such characteristic or skill: the game's functions return a constant
	aref step = GetAttributeN(&recorded, 0);
	if (GetAttributeValue(step) != "base") UiError("character: the first step of " + id + " is " + GetAttributeValue(step));
	out.base = step.value;
	int prev = sti(step.value);
	string last = "";
	aref line;
	int idLngFile = LanguageOpenFile("ItemsDescribe.txt");
	for (int i = 1; i < n; i++)
	{
		step = GetAttributeN(&recorded, i);
		int value = sti(step.value);
		if (value == prev) continue;
		string source = GetAttributeValue(step);
		// one source spread over several of the game's lines (an item raising four skills) is one line
		if (source == last)
		{
			line.value = sti(line.value) + value - prev;
			prev = value;
			continue;
		}
		line = TouchLegCharacterWindow_StepLine(steps, value - prev);
		TouchLegCharacterWindow_Source(line, chr, source, idLngFile);
		last = source;
		prev = value;
	}
	LanguageCloseFile(idLngFile);
	int result = own;
	if (!special)
	{
		result = GetSummonSkillFromNameSimple(chr, id);
		if (result != own)
		{
			line = TouchLegCharacterWindow_StepLine(steps, result - own);
			line.kind = "officer";
			int officer = TouchLegCharacterWindow_Officer(ui, id);
			if (officer >= 0) line.label = GetFullName(GetCharacter(officer));
		}
		own = result;
		result = ApplayNavyPenaltyToSkill(chr, id, own);
	}
	else result = ApplayNavyPenalty(chr, id, own);
	if (result != own)
	{
		line = TouchLegCharacterWindow_StepLine(steps, result - own);
		line.kind = "navy";
		line.a1 = GetCharacterShipClass(chr);
		line.a2 = GetSummonSkillFromNameSimple(chr, "Sailing");
		line.a3 = GetShipClassNavySkill(GetCharacterShipClass(chr));
	}
}

aref TouchLegCharacterWindow_StepLine(aref steps, int value)
{
	object fresh = {kind = "", label = "", value = value, a1 = "", a2 = "", a3 = ""};
	aref line = TouchLib_Add(steps, "s");
	CopyAttributes(line, &fresh);
	return line;
}

// A recorded step's kind (the screen words it) and, for an item (worn, carried, the suit, the blade), the game's name
// of the item in the player's language.
void TouchLegCharacterWindow_Source(aref line, ref chr, string source, int idLngFile)
{
	string item = "";
	if (TouchLib_StartsWith(source, "item:")) item = TouchLib_Cut(source, 5, strlen(source));
	if (source == "suit") item = GetCharacterEquipSuitID(chr);
	if (source == "blade") item = GetCharacterEquipByGroup(chr, "blade");
	if (item != "")
	{
		line.kind = "item";
		int idx = FindItem(item);
		if (idx < 0) UiError("character: no item " + item + " (step " + source + ")");
		line.label = LanguageConvertString(idLngFile, Items[idx].name);
		return;
	}
	line.kind = source; // health, mangarosa, curse, drunk, herotype, overload, limit
	if (source == "health") line.a1 = GetHealthNum(chr);
}

// The officer whose skill GetSummonSkillFromNameSimple took: the holder of the post the game lends that skill from
// (GetSkillOfficerPost); -1 in a game that cannot say, whose step then names no one.
int TouchLegCharacterWindow_Officer(aref ui, string id)
{
	if (!sti(ui.data.optional.skill_post)) return -1;
	string post = TouchAdpSkillPost_Of(id);
	ref mc = GetMainCharacter();
	if (post == "" || !CheckAttribute(mc, "Fellows.Passengers." + post))
		UiError("character: the game lends " + id + " from no post it has");
	return sti(mc.Fellows.Passengers.(post));
}


bool TouchAdpCharacterWindow_Open(aref model)
{
	return CheckAttribute(model, "PERK_ACCEPT") || CheckAttribute(model, "PERK_CANCEL");
}

bool TouchAdpCharacterWindow_Close(aref model)
{
	if (CheckAttribute(model, "PERK_CANCEL") && UiOffers("PERK_CANCEL", "press")) { UiSend("PERK_CANCEL", "press", ""); return true; }
	if (CheckAttribute(model, "PERK_EXIT_BTN") && UiOffers("PERK_EXIT_BTN", "press")) { UiSend("PERK_EXIT_BTN", "press", ""); return true; }
	return false;
}

void TouchAdpCharacterWindow_Drop()
{
	DeleteAttribute(&TouchLegCharacterWindow, "perk");
	DeleteAttribute(&TouchLegCharacterWindow, "stage");
}

void TouchAdpCharacterWindow_Learn(aref ui, string perk)
{
	aref model = TouchLegLib_Model(ui);
	int k = TouchLegLib_RowOf(model, "TABLE_PERKS", perk);
	if (k < 0) UiError("character: the perk " + perk + " is not in the game's list");
	aref row = TouchLib_Item(model, "TABLE_PERKS.rows", k);
	TouchLegCharacterWindow.perk = perk;
	TouchLegCharacterWindow.stage = "";
	if (row.value == "1")
	{
		TouchLegCharacterWindow.stage = "open";
		TouchLegLib_Act(model, "TABLE_PERKS", k, "activate");
		return;
	}
	TouchLegLib_Choose(model, "TABLE_PERKS", k);
}

bool TouchAdpCharacterWindow_Follow(aref ui, aref out)
{
	bool sent = TouchLegCharacterWindow_Step(ui, out);
	out.learning = CheckAttribute(&TouchLegCharacterWindow, "perk");
	out.refused = "";
	if (CheckAttribute(&TouchLegCharacterWindow, "refused.key"))
		if (TouchLegCharacterWindow.refused.key == TouchLegCharacterWindow_LearnKey(out, TouchLegCharacterWindow.refused.perk))
			out.refused = TouchLegCharacterWindow.refused.perk;
	return sent;
}

// The game's perk window is a step of learning and never drawn by itself: one left open is closed.
bool TouchLegCharacterWindow_Step(aref ui, aref out)
{
	aref model = TouchLegLib_Model(ui);
	if (UiFirst()) DeleteAttribute(&TouchLegCharacterWindow, "");
	string answer = UiAnswer();
	if (answer == "" || answer == "refused") TouchAdpCharacterWindow_Drop();
	string window = out.window;
	if (!CheckAttribute(&TouchLegCharacterWindow, "perk")) return window == "perk" && TouchAdpCharacterWindow_Close(model);
	if (answer == "waiting") return false;
	string what = TouchLegCharacterWindow.perk;
	int k = TouchLegLib_RowOf(model, "TABLE_PERKS", what);
	bool chosen = false;
	if (k >= 0) { aref row = TouchLib_Item(model, "TABLE_PERKS.rows", k); chosen = row.value == "1"; }
	if (window == "perk")
	{
		TouchAdpCharacterWindow_Drop();
		if (chosen && UiOffers("PERK_ACCEPT", "press")) { UiSend("PERK_ACCEPT", "press", ""); return true; }
		// The game's answer: not now. The button stays off in this state.
		if (chosen)
		{
			TouchLegCharacterWindow.refused.perk = what;
			TouchLegCharacterWindow.refused.key = TouchLegCharacterWindow_LearnKey(out, what);
		}
		return TouchAdpCharacterWindow_Close(model);
	}
	if (window != "") return false;
	if (k < 0) UiError("character: the perk " + what + " is not in the game's list");
	if (!chosen || TouchLegCharacterWindow.stage == "open") return false;
	TouchLegCharacterWindow.stage = "open";
	TouchLegLib_Act(model, "TABLE_PERKS", k, "activate");
	return true;
}

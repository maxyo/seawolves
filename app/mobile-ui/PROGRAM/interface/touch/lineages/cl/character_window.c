// SPDX-License-Identifier: GPL-3.0-only
// Caribbean Legend's abilities window for the common character adapter (implements contracts/character_window.c;
// the window's binding is this part's): its hero view writes no card, so the card is the person's figures the game
// keeps; its perks are pictures PERK_<id> of the group shown, a press opens the game's perk window (PERKWINDOW, its
// PERKACCEPT offered when the game lets the perk be taken); the help is the game's tooltip of a skill row. A perk's
// state and a skill's tooltip come from functions of the window's own scripts (loaded with it): called by name.

// Learning a perk, until the game has answered: perk (its picture pressed, then the window's accept);
// refused.{perk, key}: the state in which the game refused it (TouchClCharacterWindow_Key).
object TouchClCharacterWindow;

// The loyalty word as the game's officer windows write it (character_common.c: a word for each of its levels).
string TouchAdpCharacterWindow_Loyalty(ref chr)
{
	return GetConvertStrB("LoyalityLevel" + GetCharacterLoyalityLevel(chr), "RPGDescribe.txt");
}

void TouchAdpCharacterWindow_Card(aref ui, ref chr, aref out)
{
	TouchClCharacterWindow_Traits(chr, out);
	aref model = TouchLegLib_Model(ui);
	object card = {name = GetFullName(chr), rank = XI_ConvertString("Rank"), rankValue = chr.rank, healthWord = "",
	               healthCaption = "", healthBad = false, reputation = "", salary = 0, portrait = ""};
	aref at;
	makearef(at, out.card);
	CopyAttributes(at, &card);
	if (CheckAttribute(model, "REPUTATION_STR")) at.reputation = TouchLib_Trim(TouchLegLib_Label(model, "REPUTATION_STR"));
	aref portrait;
	makearef(portrait, at.portrait);
	if (!TouchLegLib_NodeImage(model, "CHARACTER_BIG_PICTURE", portrait))
	{
		// Beside its list of faces the window shows no big picture: the person's face, as that list draws it.
		TouchLegLib_Face(chr, at);
		TouchLib_Copy(at, "portrait", at, "image");
		DeleteAttribute(at, "image");
	}
	at.health.now = makeint(LAi_GetCharacterHP(chr));
	at.health.max = makeint(LAi_GetCharacterMaxHP(chr));
	if (!CheckAttribute(chr, "chr_ai.energy")) UiError("character: " + chr.id + " has no energy");
	at.energy.now = makeint(stf(chr.chr_ai.energy));
	at.energy.max = makeint(LAi_GetCharacterMaxEnergy(chr));
	at.standing.caption = "";
	if (CheckAttribute(model, "LOYALITY_STR")) at.standing.caption = TouchLib_Trim(TouchLegLib_Label(model, "LOYALITY_STR"));
	at.standing.value = "";
	at.standing.authority = false;
	bool named = at.standing.caption != ""; // the skills' window names no figure of its own
	if (sti(chr.index) == GetMainCharacterIndex())
	{
		if (CheckAttribute(chr, "reputation.authority"))
		{
			if (!named) at.standing.caption = XI_ConvertString("Authority");
			at.standing.value = sti(chr.reputation.authority); // (whole, as the game shows it)
			at.standing.authority = true;
		}
		return;
	}
	if (!named) at.standing.caption = XI_ConvertString("Loyality");
	at.standing.value = TouchAdpCharacterWindow_Loyalty(chr);
	at.salary = GetMoneyForOfficerFull(chr);
}

// A person's nature: their backstory (for others the archetype), trait and hobby, each as the game's tooltip of its
// picture tells it (SetPersonalityTooltip): the kind over a text whose first line is the name.
void TouchClCharacterWindow_Traits(ref chr, aref out)
{
	aref traits;
	makearef(traits, out.traits);
	string pictures[3];
	pictures[0] = GetChrBackstoryName(chr, "HeroType"); // (the pictures as XI_SetPersonalityIcons picks them)
	if (pictures[0] == "") pictures[0] = GetCharacterArchetype(chr, "main");
	pictures[1] = GetTrait(chr);
	pictures[2] = GetHobby(chr);
	if (pictures[2] == "") pictures[2] = GetCharacterArchetype(chr, "secondary");
	string newline = TouchLib_Newline();
	for (int n = 0; n < 3; n++)
	{
		if (pictures[n] == "") continue;
		string kind = "";
		string text = "";
		string bad = "";
		string good = "";
		call ("SetPersonalityTooltip")(chr, "PERSONALITY_ICON/" + (n + 1), &kind, &text, &bad, &good);
		text = UiPlainText(text);
		int end = findSubStr(text, newline, 0);
		if (end < 0) UiError("character: the game's text of " + pictures[n] + " has no name");
		string name = TouchLib_Trim(TouchLib_Cut(text, 0, end));
		if (name == "") continue; // the game has no word for this archetype
		aref trait = TouchLib_Add(traits, "t");
		trait.id = pictures[n];
		trait.kind = TouchLib_Trim(kind);
		trait.name = name;
		trait.text = TouchLegLib_StockText(TouchLib_Cut(text, end + strlen(newline), strlen(text)));
		trait.image.kind = "atlas";
		trait.image.group = "FEATS";
		trait.image.image = pictures[n];
	}
}

// The perks of the group shown, as the game draws them: those of the person's backstory, which it draws beside the
// tree (BACKSTORY_<n>, the perk kept in its press), and a picture PERK_<id> each of the tree; a perk's state is the
// game's own word.
void TouchAdpCharacterWindow_Perks(aref ui, ref chr, aref out)
{
	aref model = TouchLegLib_Model(ui);
	string name;
	for (int n = 1; n <= 2; n++)
	{
		name = "BACKSTORY_" + n;
		if (CheckAttribute(model, name))
			TouchClCharacterWindow_Perk(model, name, GameInterface.(name).userdata.clickInput.perkName, chr, out);
	}
	for (int k = 0; k < GetAttributesNum(model); k++)
	{
		name = GetAttributeName(GetAttributeN(model, k));
		if (TouchLib_StartsWith(name, "PERK_"))
			TouchClCharacterWindow_Perk(model, name, TouchLib_Cut(name, 5, strlen(name)), chr, out);
	}
	TouchClCharacterWindow_Links(out);
}

// The perk the game's picture `name` stands for.
void TouchClCharacterWindow_Perk(aref model, string name, string perk, ref chr, aref out)
{
	if (!CheckAttribute(&ChrPerksList, "list." + perk)) UiError("character: the game has no perk " + perk);
	aref entity, nodes, image;
	makearef(entity, ChrPerksList.list.(perk));
	makearef(nodes, out.perks.nodes);
	string stateOf = "GetCharPerkInterfaceState";
	string state = call stateOf(chr, entity);
	aref node = TouchLib_Add(nodes, "n");
	node.id = perk;
	node.label = GetConvertStrB(perk, "AbilityDescribe.txt");
	node.text = TouchLegLib_StockText(UiPlainText(GetPerkDescribe(entity, chr)));
	node.ship = CheckAttribute(entity, "BaseType") && entity.BaseType == "ship";
	node.learned = state == "active";
	node.officer = state == "officer";
	node.table = true;
	TouchClCharacterWindow_Answer(chr, entity, node);
	makearef(image, node.image);
	TouchLegLib_NodeImage(model, name, image);
}

// The game's answer to learning a perk, as its perk window gives it (abilities.c ChoosePerk): the button is there for a
// perk this person may have and lit when they may take it now; the window names the points it costs, the rank it needs
// or why this person never has it.
void TouchClCharacterWindow_Answer(ref chr, aref entity, aref node)
{
	string words = "AbilityDescribe.txt";
	string reason = "";
	string never = "";
	bool can = CanTakePerk(chr, entity, &reason);
	string offered = "CouldTakePerk";
	bool may = call offered(chr, entity, &never);
	node.can = can && may;
	node.why = "";
	node.price = "";
	if (reason == "alreadyHave") return;
	if (reason == "notEnoughRank") node.why = DLG_Convert("rankRequired", words, entity);
	else { if (never != "") node.why = DLG_Convert("disabled_" + never, words); }
	if (may && reason != "disabled") node.price = GetPerkPrice(entity);
}

// The links between the perks drawn, as the game keeps them (ChrPerksList.list.<perk>.condition: every one needed);
// complete when each perk a drawn one needs is drawn too.
void TouchClCharacterWindow_Links(aref out)
{
	aref nodes, edges;
	makearef(nodes, out.perks.nodes);
	makearef(edges, out.perks.edges);
	object drawn; // perk id (the game's ids compare without case) -> k of its node
	for (int n = 0; n < GetAttributesNum(nodes); n++)
	{
		aref node = GetAttributeN(nodes, n);
		drawn.(node.id) = n;
	}
	bool complete = true;
	for (n = 0; n < GetAttributesNum(nodes); n++)
	{
		node = GetAttributeN(nodes, n);
		string perk = node.id;
		if (!CheckAttribute(&ChrPerksList, "list." + perk + ".condition")) continue;
		aref conditions;
		makearef(conditions, ChrPerksList.list.(perk).condition);
		for (int c = 0; c < GetAttributesNum(conditions); c++)
		{
			string need = GetAttributeName(GetAttributeN(conditions, c));
			if (!CheckAttribute(&drawn, need)) { complete = false; continue; }
			aref needed = GetAttributeN(nodes, sti(drawn.(need)));
			aref edge = TouchLib_Add(edges, "e");
			edge.from = needed.id;
			edge.to = perk;
			edge.met = needed.learned;
		}
	}
	out.perks.complete = complete;
}

// The game's tooltip of the skill's row: its description, base, progress and the sources raising and lowering it.
void TouchAdpCharacterWindow_Help(aref ui, string table, string id, ref chr, aref out)
{
	aref model = TouchLegLib_Model(ui);
	string header = "";
	string text = "";
	string bad = "";
	string good = "";
	string tables[3] = {"TABLE_SPECIAL", "TABLE_SKILL_1", "TABLE_SKILL_2"};
	for (int t = 0; t < 3; t++)
	{
		if (!CheckAttribute(model, tables[t] + ".rows")) continue;
		for (int k = 0; k < TouchLib_Count(model, tables[t] + ".rows"); k++)
		{
			aref row = TouchLib_Item(model, tables[t] + ".rows", k);
			if (row.id != id) continue;
			call ("SetSkillsTooltip")(tables[t], &header, &text, &bad, &good, "tr" + (sti(row.index) + 1));
			out.text = TouchLegLib_StockText(UiPlainText(text + good + bad));
			out.base = "";
			return;
		}
	}
	UiError("character: no skill table shows " + id);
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

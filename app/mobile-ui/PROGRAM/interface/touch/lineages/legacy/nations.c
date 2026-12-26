// SPDX-License-Identifier: GPL-3.0-only
// The nations from the interface nationrelation. Implements contracts/nations.c. The relations, the hero's standing
// and its word are the game's functions' (as its window reads them); the flags the game lets the ship fly are its
// window's: SetNewNation moves the candidate FlagPic over them one press of › at a time.
// data: help.<part>.{title, text} (the game's string and text keys of the window's help); raise (the candidates of
// the window's flag button, the first it has); standing (the suffixes after a nation's short name of its standing node);
// facts.f<k>.{title (a string key), gauge (a gauge the window fills), table (a table whose cells are its items), pictures
// (the suffix after a nation's short name of a picture of it), text (a text node), count.{checks (the prefix of the marks
// <checks><n> the window ticks), node, line (the text node whose line <line> names them)}}, each part optional;
// people.p<k>.{title (a string key), text (the node of the game's word), gauge}.

// The pick under way: asked (the nation's picture asked for), start (the candidate before), presses; walk: the cycle
// gone round at the opening (from start), reached.<picture>: what it met; refused.<picture>: a flag the game's cycle
// did not reach in this opening; said: why the game refused the last tap, until State tells it;
// knocked.{flag, why}: the flag it would not raise, which nothing done in this window changes.
object TouchLegNations;

string TouchLegNations_Candidate(aref model)
{
	if (!CheckAttribute(model, "FlagPic.images.i0")) return "";
	return model.FlagPic.images.i0.image;
}

// The game names the flags it allows only by its ›: the opening goes once round them, back to the flag it began with. A
// change under way holds the cycle still.
void TouchLegNations_Walk(aref ui, string current)
{
	if (TouchLegNations_Changing() || !CheckAttribute(ui, "model.RIGHTCHANGE_NATION.offers.press")) return;
	TouchLegNations.walk = 1;
	TouchLegNations.start = current;
	UiSend("RIGHTCHANGE_NATION", "press", "");
	UiHold();
	UiAwait();
}

void TouchLegNations_Walked(string current)
{
	string answer = UiAnswer();
	if (answer == "waiting") return;
	if (answer == "refused") { DeleteAttribute(&TouchLegNations, "walk"); return; } // the window is closing
	int presses = sti(TouchLegNations.walk);
	TouchLegNations.reached.(current) = true;
	if (current != TouchLegNations.start && presses < MAX_NATIONS)
	{
		TouchLegNations.walk = presses + 1;
		UiSend("RIGHTCHANGE_NATION", "press", "");
		UiAwait();
		return;
	}
	DeleteAttribute(&TouchLegNations, "walk");
	if (current != TouchLegNations.start) UiError("nations: the game's flags do not come round to " + TouchLegNations.start);
	for (int n = 0; n < MAX_NATIONS; n++)
	{
		string name = GetNationNameByType(n);
		if (!CheckAttribute(&TouchLegNations, "reached." + name)) TouchLegNations.refused.(name) = true;
	}
}

bool TouchLegNations_Changing()
{
	ref hero = GetMainCharacter();
	return CheckAttribute(hero, "DisableChangeFlagMode");
}

// The game's answer to the pick's last press: the asked flag reached, the cycle back where it started (the game
// does not offer it) or another press. SetNewNation skips the flags it does not allow, so a full cycle is at most
// one press a nation.
void TouchLegNations_Step(aref ui, string current)
{
	if (UiFirst())
	{
		DeleteAttribute(&TouchLegNations, "");
		TouchLegNations_Walk(ui, current);
		return;
	}
	if (CheckAttribute(&TouchLegNations, "walk")) { TouchLegNations_Walked(current); return; }
	if (!CheckAttribute(&TouchLegNations, "asked")) return;
	string answer = UiAnswer();
	if (answer == "waiting") return;
	string asked = TouchLegNations.asked;
	if (current == asked) { DeleteAttribute(&TouchLegNations, "asked"); return; }
	if (answer == "refused" || current == TouchLegNations.start || sti(TouchLegNations.presses) >= MAX_NATIONS)
	{
		TouchLegNations.refused.(asked) = true;
		TouchLegNations.said = "denied";
		DeleteAttribute(&TouchLegNations, "asked");
		return;
	}
	TouchLegNations.presses = sti(TouchLegNations.presses) + 1;
	UiSend("RIGHTCHANGE_NATION", "press", "");
	UiAwait();
}

// A picture of the game's atlas group.
void TouchLegNations_Image(aref at, string group, string image)
{
	at.image.kind = "atlas";
	at.image.group = group;
	at.image.image = image;
}

void TouchLegNations_Relations(aref nation, int n)
{
	aref relations;
	makearef(relations, nation.relations);
	for (int j = 0; j < MAX_NATIONS; j++)
	{
		aref at = TouchLib_Add(relations, "r");
		at.self = j == n;
		at.kind = "";
		at.label = "";
		if (j != n)
		{
			int relation = GetNationRelation(n, j);
			if (relation == RELATION_FRIEND) at.kind = "ally";
			if (relation == RELATION_NEUTRAL) at.kind = "neutral";
			if (relation == RELATION_ENEMY) at.kind = "war";
			at.label = XI_ConvertString(GetRelationName(relation));
			TouchLegNations_Image(at, "relations", GetRelationName(relation));
		}
	}
}

// The hero's standing with the nations the window shows one for (its <short name><data.standing>): the number the
// game keeps (contracts/nations_standing.c) and the tone of the game's word for it.
void TouchLegNations_Standing(aref ui, aref model, aref out)
{
	object suffixes;
	TouchLib_Words(ui.data.standing, &suffixes);
	aref standing;
	makearef(standing, out.standing);
	for (int n = 0; n < MAX_NATIONS; n++)
	{
		string names = "";
		for (int s = 0; s < GetAttributesNum(&suffixes); s++)
		{
			aref suffix = GetAttributeN(&suffixes, s);
			names = names + " " + NationShortName(n) + suffix.text;
		}
		string node = TouchLegLib_Exit(model, names);
		if (node != "")
		{
			int score = TouchAdpNationsStanding_Score(n);
			aref at = TouchLib_Add(standing, "s");
			at.nation = n;
			at.word = model.(node).label;
			at.score = score;
			at.tone = "";
			if (GetNationReputationName(n, score) != GetNationReputationName(n, 0))
			{
				if (score < 0) at.tone = "hostile";
				else at.tone = "good";
			}
		}
	}
}

void TouchAdpNations_State(aref ui, aref out)
{
	aref model = TouchLegLib_Model(ui);
	string current = TouchLegNations_Candidate(model);
	TouchLegNations_Step(ui, current);
	TouchLegNations_Raised(ui, current);
	bool walks = CheckAttribute(&TouchLegNations, "walk");
	if (walks) current = TouchLegNations.start;
	out.title = UiOneLine(TouchLegLib_Title(model));
	TouchLegLib_Sections(model, out);
	bool offered = CheckAttribute(model, "RIGHTCHANGE_NATION.offers.press");
	bool changing = TouchLegNations_Changing();
	aref nations;
	makearef(nations, out.nations);
	for (int n = 0; n < MAX_NATIONS; n++)
	{
		string name = GetNationNameByType(n);
		aref nation = TouchLib_Add(nations, "n");
		nation.key = name;
		nation.label = XI_ConvertString(name);
		nation.icon = TouchLegLib_Flag(name);
		TouchLegNations_Image(nation, "NATIONS", name);
		TouchLegNations_Relations(nation, n);
		nation.flown = name == current;
		bool allowed = offered && !CheckAttribute(&TouchLegNations, "refused." + name);
		nation.flag = allowed && !changing && !walks;
		nation.reason = "";
		if (changing) nation.reason = UiText("nations.refusal_wait");
		else if (!allowed) nation.reason = UiText("nations.refusal_denied");
	}
	TouchLegNations_Standing(ui, model, out);
	TouchLegNations_People(ui, model, out);
	string raise = TouchLegLib_Exit(model, ui.data.raise);
	if (raise != "")
	{
		out.apply.label = model.(raise).label;
		out.apply.can = UiOffers(raise, "press") && !walks;
		out.apply.reason = model.(raise).reason;
		// the ship flies the hero's nation: raising it again would only take the time the game lets no other be raised
		ref hero = GetMainCharacter();
		if (current == GetNationNameByType(sti(hero.nation)))
		{
			out.apply.can = false;
			out.apply.reason = UiText("nations.flag_flown");
		}
		else if (CheckAttribute(&TouchLegNations, "knocked.flag") && TouchLegNations.knocked.flag == current)
		{
			out.apply.can = false;
			out.apply.reason = UiText("nations.refusal_" + TouchLegNations.knocked.why);
		}
		else if (!sti(out.apply.can) && !walks && out.apply.reason == "") out.apply.reason = UiText("nations.refusal_now");
	}
	out.said = "";
	if (CheckAttribute(&TouchLegNations, "said")) out.said = UiText("nations.refusal_" + TouchLegNations.said);
	DeleteAttribute(&TouchLegNations, "said");
	TouchLegNations_Facts(ui, model, out);
	out.help.standing = CheckAttribute(ui, "data.help.standing");
	out.help.flag = CheckAttribute(ui, "data.help.flag");
}

// The hero's standing with others than the nations (data.people), where the window writes one.
void TouchLegNations_People(aref ui, aref model, aref out)
{
	if (!CheckAttribute(ui, "data.people")) return;
	aref people, list;
	makearef(people, ui.data.people);
	makearef(list, out.people);
	for (int k = 0; k < GetAttributesNum(people); k++)
	{
		aref person = GetAttributeN(people, k);
		string word = TouchLib_Trim(TouchLegLib_Text(model, person.text));
		if (word == "") continue;
		aref at = TouchLib_Add(list, "p");
		at.label = XI_ConvertString(person.title);
		at.word = word;
		TouchLegNations_Gauge(person.gauge, at);
	}
}

// The marks the window ticks one by one, counted; a window that hides them shows none.
void TouchLegNations_Count(aref model, aref fact, aref out)
{
	aref data;
	makearef(data, fact.count);
	int most = 0, now = 0;
	string node = data.checks + "1";
	while (CheckAttribute(model, node + ".rows.r0"))
	{
		most++;
		if (model.(node).rows.r0.value == "1") now++;
		node = data.checks + (most + 1);
	}
	if (most == 0) return;
	string names = data.node;
	aref rows;
	makearef(rows, model.(names).rows);
	string line = "r" + data.line;
	out.count.label = TouchLib_Trim(rows.(line).label);
	out.count.now = now;
	out.count.most = most;
}

// The window's further figures (data.facts): a fact the window shows nothing of is left out.
void TouchLegNations_Facts(aref ui, aref model, aref out)
{
	if (!CheckAttribute(ui, "data.facts")) return;
	aref facts, list;
	makearef(facts, ui.data.facts);
	makearef(list, out.facts);
	for (int k = 0; k < GetAttributesNum(facts); k++)
	{
		aref fact = GetAttributeN(facts, k);
		object at = {title = XI_ConvertString(fact.title), text = ""};
		aref items;
		makearef(items, at.items);
		if (CheckAttribute(fact, "gauge")) TouchLegNations_Gauge(fact.gauge, &at);
		if (CheckAttribute(fact, "text")) at.text = TouchLegLib_Text(model, fact.text);
		if (CheckAttribute(fact, "count")) TouchLegNations_Count(model, fact, &at);
		if (CheckAttribute(fact, "table")) TouchLegNations_Cells(model, fact.table, items);
		if (CheckAttribute(fact, "pictures")) TouchLegNations_Pictures(model, fact.pictures, items);
		if (!CheckAttribute(&at, "bar") && at.text == "" && GetAttributesNum(items) == 0) continue;
		aref shown = TouchLib_Add(list, "f");
		CopyAttributes(shown, &at);
	}
}

// How full a gauge the window fills is (XI_FillBar: GameInterface.StatusLine.<bar>.{Min, Max, Value}); none unfilled.
void TouchLegNations_Gauge(string bar, aref out)
{
	if (!CheckAttribute(&GameInterface, "StatusLine." + bar + ".Max")) return;
	aref gauge;
	makearef(gauge, GameInterface.StatusLine.(bar));
	float least = 0.0;
	if (CheckAttribute(gauge, "Min")) least = stf(gauge.Min);
	float span = stf(gauge.Max) - least;
	if (span <= 0.0) UiError("nations: the game's gauge " + bar + " has no span");
	int full = makeint((stf(gauge.Value) - least) * 100.0 / span);
	if (full < 0) full = 0;
	if (full > 100) full = 100;
	out.bar = full;
}

// The cells of a table that show something, each an item (its text, its picture).
void TouchLegNations_Cells(aref model, string table, aref items)
{
	for (int r = 0; r < TouchLib_Count(model, table + ".rows"); r++)
	{
		aref row = TouchLib_Item(model, table + ".rows", r);
		aref cells;
		makearef(cells, row.cells);
		for (int c = 0; c < GetAttributesNum(cells); c++)
		{
			aref cell = GetAttributeN(cells, c);
			object image;
			bool pictured = TouchLegLib_Image(cell, &image);
			if (!pictured && cell.text == "") continue;
			aref at = TouchLib_Add(items, "i");
			at.label = cell.text;
			if (pictured) TouchLegNations_Picture(at, &image);
		}
	}
}

// A picture per nation (<short name><suffix>), labelled with the nation.
void TouchLegNations_Pictures(aref model, string suffix, aref items)
{
	for (int n = 0; n < MAX_NATIONS; n++)
	{
		object image;
		if (!TouchLegLib_NodeImage(model, NationShortName(n) + suffix, &image)) continue;
		aref at = TouchLib_Add(items, "i");
		at.label = XI_ConvertString(GetNationNameByType(n));
		TouchLegNations_Picture(at, &image);
	}
}

void TouchLegNations_Picture(aref at, aref image)
{
	aref picture;
	makearef(picture, at.image);
	CopyAttributes(picture, image);
}

// The game's candidate moves one press of › at a time; State presses on until it is the asked flag.
void TouchAdpNations_Pick(aref ui, int nation)
{
	aref model = TouchLegLib_Model(ui);
	string current = TouchLegNations_Candidate(model);
	string asked = GetNationNameByType(nation);
	if (asked == current) return;
	if (CheckAttribute(&TouchLegNations, "refused." + asked))
	{
		TouchLegNations.said = "denied";
		UiRebuild();
		return;
	}
	TouchLegNations.asked = asked;
	TouchLegNations.start = current;
	TouchLegNations.presses = 1;
	UiSend("RIGHTCHANGE_NATION", "press", "");
}

// The press of the game's flag button; its knock says no more than that it refused (TouchLegNations_Raised).
void TouchAdpNations_Raise(aref ui)
{
	ref hero = GetMainCharacter();
	TouchLegNations.raise = CheckAttribute(hero, "DisableChangeFlagMode");
	UiSend(TouchLegLib_Exit(TouchLegLib_Model(ui), ui.data.raise), "press", "");
}

// After the game answered a press of its flag button: a change it made sets DisableChangeFlagMode; a press it knocked
// back did not, and the reason is asked of the game (FlagChangeRefusal, which repeats the check FlagsProcess has just
// made, writes included) once, where the game has it. A press while a change was under way is that reason.
void TouchLegNations_Raised(aref ui, string current)
{
	if (!CheckAttribute(&TouchLegNations, "raise")) return;
	if (UiAnswer() == "waiting") return;
	ref hero = GetMainCharacter();
	bool under = sti(TouchLegNations.raise);
	DeleteAttribute(&TouchLegNations, "raise");
	if (!under && CheckAttribute(hero, "DisableChangeFlagMode")) return;
	if (under) { TouchLegNations.said = "wait"; return; }
	string refusal = "now";
	if (sti(ui.data.optional.flag_change)) refusal = TouchAdpFlagChange_Refusal();
	if (refusal == "") return;
	TouchLegNations.said = refusal;
	TouchLegNations.knocked.flag = current;
	TouchLegNations.knocked.why = refusal;
}

void TouchAdpNations_Help(aref ui, string part, aref out)
{
	if (!CheckAttribute(ui, "data.help." + part)) UiError("nations: no help of " + part);
	out.title = XI_ConvertString(ui.data.help.(part).title);
	out.text = TouchLegLib_StockText(GetRPGText(ui.data.help.(part).text));
}

void TouchAdpNations_Section(aref ui, string section)
{
	TouchLegLib_Section(TouchLegLib_Model(ui), section);
}

void TouchAdpNations_Leave(aref ui)
{
	if (CheckAttribute(ui, "model.EXIT_BTN")) { if (UiOffers("EXIT_BTN", "press")) { UiSend("EXIT_BTN", "press", ""); return; } }
	UiBack("");
}

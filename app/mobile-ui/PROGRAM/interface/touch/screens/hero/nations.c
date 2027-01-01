// SPDX-License-Identifier: GPL-3.0-only
// Nations, a hero section: the relations between the nations with their legend, the hero's standing with each, the
// flag the ship will raise and the game's help of both.

#event_handler("UiBuild", "TouchNations_Build");
#event_handler("UiTap", "TouchNations_Tap");

object TouchNations;      // the adapter's state of the last build (.game)
object TouchNations_View;
object TouchNations_Header; // the section tapped while the game opens it (TouchLib_Section)

// The legend's relations, each with its icon rel-<kind> and its string key nations.<kind>.
string TouchNations_Kinds[3] = {"ally", "neutral", "war"};

// A nation's picture: our flag icon, else the game's image.
void TouchNations_Picture(aref at, aref nation)
{
	at.icon = nation.icon;
	at.image = "";
	if (nation.icon != "") return;
	TouchLib_Copy(at, "image", nation, "image");
}

void TouchNations_Matrix(aref game, aref view)
{
	aref columns, rows;
	makearef(columns, view.columns);
	makearef(rows, view.rows);
	int count = TouchLib_Count(game, "nations");
	for (int k = 0; k < count; k++)
	{
		aref nation = TouchLib_Item(game, "nations", k);
		aref column = TouchLib_Add(columns, "c");
		column.label = nation.label;
		TouchNations_Picture(column, nation);
		aref row = TouchLib_Add(rows, "r");
		row.label = nation.label;
		TouchNations_Picture(row, nation);
		aref cells;
		makearef(cells, row.cells);
		for (int j = 0; j < count; j++)
		{
			aref relation = TouchLib_Item(nation, "relations", j);
			aref cell = TouchLib_Add(cells, "c");
			if (sti(relation.self)) { cell.self = true; continue; }
			cell.label = nation.label + " — " + relation.label;
			cell.icon = "";
			cell.image = "";
			if (relation.kind != "")
			{
				cell.icon = "rel-" + relation.kind;
				continue;
			}
			TouchLib_Copy(cell, "image", relation, "image");
		}
	}
	aref legend;
	makearef(legend, view.legend);
	for (int i, string kind: TouchNations_Kinds)
	{
		aref key = TouchLib_Add(legend, "l");
		key.icon = "rel-" + kind;
		key.label = UiText("nations." + kind);
	}
}

void TouchNations_Standing(aref game, aref view)
{
	view.reputationTitle = UiText("hero.reputation");
	aref list;
	makearef(list, view.reputation);
	for (int k = 0; k < TouchLib_Count(game, "standing"); k++)
	{
		aref standing = TouchLib_Item(game, "standing", k);
		aref nation = TouchLib_Item(game, "nations", sti(standing.nation));
		aref at = TouchLib_Add(list, "p");
		at.label = nation.label;
		at.value = standing.word;
		at.tone = "";
		TouchNations_Picture(at, nation);
		if (CheckAttribute(standing, "score"))
		{
			int score = sti(standing.score);
			if (score < -100) score = -100;
			if (score > 100) score = 100;
			at.bar = (score + 100) / 2;
			if (standing.tone == "hostile") at.tone = "danger";
			if (standing.tone == "good") at.tone = "ok";
		}
	}
	for (int i = 0; i < TouchLib_Count(game, "people"); i++)
	{
		aref person = TouchLib_Item(game, "people", i);
		object row = {label = person.label, value = person.word, tone = "", icon = "", image = ""};
		if (CheckAttribute(person, "bar")) row.bar = person.bar;
		aref put = TouchLib_Add(list, "p");
		CopyAttributes(put, &row);
	}
}

void TouchNations_Flags(aref game, aref view)
{
	view.flagTitle = UiText("nations.flag");
	aref flags;
	makearef(flags, view.flags);
	for (int k = 0; k < TouchLib_Count(game, "nations"); k++)
	{
		aref nation = TouchLib_Item(game, "nations", k);
		if (nation.icon != "")
		{
			object flag = {id = nation.key, icon = nation.icon, label = nation.label, selected = sti(nation.flown),
			               disabled = !sti(nation.flag), reason = nation.reason};
			aref at = TouchLib_Add(flags, "f");
			CopyAttributes(at, &flag);
		}
		if (sti(nation.flown)) view.flag.label = nation.label;
	}
	if (!CheckAttribute(game, "apply")) return;
	object apply = {id = "flag-apply", label = game.apply.label, variant = "primary", disabled = !sti(game.apply.can),
	                reason = game.apply.reason, busy = UiPending("flag-apply")};
	aref at;
	makearef(at, view.apply);
	CopyAttributes(at, &apply);
}

// The window's further figures, each a cell under the table: its gauge, the flags of the nations it holds for, its line.
void TouchNations_Facts(aref game, aref view)
{
	aref list;
	makearef(list, view.facts);
	for (int k = 0; k < TouchLib_Count(game, "facts"); k++)
	{
		aref fact = TouchLib_Item(game, "facts", k);
		aref at = TouchLib_Add(list, "f");
		at.title = fact.title;
		at.value = fact.brief;
		at.warning = "";
		at.read = "";
		if (fact.text != "") at.read = "fact-" + k;
		if (CheckAttribute(fact, "bar")) at.bar = fact.bar;
		aref flags;
		makearef(flags, at.flags);
		for (int n = 0; n < TouchLib_Count(fact, "nations"); n++)
		{
			aref held = TouchLib_Item(fact, "nations", n);
			aref nation = TouchLib_Item(game, "nations", sti(held.nation));
			aref flag = TouchLib_Add(flags, "n");
			flag.label = nation.label;
			TouchNations_Picture(flag, nation);
		}
		bool none = CheckAttribute(fact, "nations") && TouchLib_Count(fact, "nations") == 0;
		if (CheckAttribute(fact, "held")) none = !sti(fact.held);
		if (none) at.value = UiText("nations.none");
		if (CheckAttribute(fact, "count") && sti(fact.count.now) > 0) at.warning = TouchNations_Counted(fact);
	}
}

string TouchNations_Counted(aref fact)
{
	return fact.count.label + ": " + fact.count.now + " / " + fact.count.most;
}

void TouchNations_ReadFact(aref fact)
{
	string text = fact.text;
	if (CheckAttribute(fact, "count")) text = TouchNations_Counted(fact) + TouchLib_Newline() + text;
	UiRead(fact.title, text);
}

void TouchNations_Show(aref game)
{
	DeleteAttribute(&TouchNations_View, "");
	aref view;
	makearef(view, TouchNations_View);
	view.title = game.title;
	aref sections;
	makearef(sections, game.sections);
	TouchLib_SectionHead(view, &TouchNations_Header, "nations", sections);
	TouchNations_Matrix(game, view);
	TouchNations_Standing(game, view);
	view.helpReputation = sti(game.help.standing);
	view.helpFlag = sti(game.help.flag);
	TouchNations_Flags(game, view);
	TouchNations_Facts(game, view);
}

void TouchNations_Build()
{
	aref ui = GetEventData();
	if (ui.screen != "nations") return;
	DeleteAttribute(&TouchNations, "");
	aref game;
	makearef(game, TouchNations.game);
	TouchAdpNations_State(ui, game);
	if (game.said != "") UiToast(game.said);
	TouchNations_Show(game);
	UiOn("header-back", "");
	UiOn("flags", "pick");
	UiOn("flag-apply", "");
	UiOn("help-reputation", "");
	UiOn("help-flag", "");
	for (int k = 0; k < TouchLib_Count(game, "facts"); k++) UiOn("fact-" + k, "");
	UiShow(&TouchNations_View);
}

void TouchNations_Tap()
{
	aref ui = GetEventData();
	if (ui.screen != "nations") return;
	string id = GetEventData(), verb = GetEventData(), value = GetEventData();
	if (id == "header")
	{
		if (!TouchLib_SectionTap(&TouchNations_Header, &TouchNations_View, "nations", value)) return;
		TouchAdpNations_Section(ui, value);
		UiHold();
		return;
	}
	if (id == "header-back") { TouchAdpNations_Leave(ui); return; }
	if (id == "help-reputation" || id == "help-flag")
	{
		string part = "standing";
		if (id == "help-flag") part = "flag";
		object help;
		TouchAdpNations_Help(ui, part, &help);
		UiRead(help.title, help.text);
		return;
	}
	aref game;
	makearef(game, TouchNations.game);
	for (int f = 0; f < TouchLib_Count(game, "facts"); f++)
	{
		if (id != "fact-" + f) continue;
		TouchNations_ReadFact(TouchLib_Item(game, "facts", f));
		return;
	}
	if (id == "flag-apply")
	{
		if (!CheckAttribute(game, "apply")) return;
		if (!sti(game.apply.can)) return;
		TouchAdpNations_Raise(ui);
		UiHold();
		return;
	}
	int k = TouchLib_Find(game, "nations", "key", value);
	if (k < 0) return; // the flag tapped is no longer offered
	TouchAdpNations_Pick(ui, k);
	UiHold();
}

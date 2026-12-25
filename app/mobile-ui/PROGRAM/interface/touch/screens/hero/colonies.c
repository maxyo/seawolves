// SPDX-License-Identifier: GPL-3.0-only
// The colonies book, a hero section: the colonies the hero knows on the left (flag and name), the one shown on the
// right with its pages: its facts and what the game writes of it, the enterprise with its steppers, the ships left in its
// port, the bank accounts. What the hero has in a colony stands under its name in the list, in the pages' words.

#event_handler("UiBuild", "TouchColonies_Build");
#event_handler("UiTap", "TouchColonies_Tap");

object TouchColonies;        // the adapter's state of the last build (.game)
object TouchColonies_View;
object TouchColonies_Header; // the section tapped while the game opens it (TouchLib_Section)

void TouchColonies_Facts(aref facts, aref items)
{
	for (int k = 0; k < GetAttributesNum(facts); k++)
	{
		aref fact = GetAttributeN(facts, k);
		aref item = TouchLib_Add(items, "i");
		item.k = fact.label;
		item.v = fact.value;
	}
}

aref TouchColonies_Tab(aref items, int k, string label, bool selected, bool can)
{
	aref item = TouchLib_Add(items, "t");
	item.id = "" + k;
	item.label = label;
	item.selected = selected;
	item.disabled = !can;
	return item;
}

// What the hero has in a colony, in the words of the pages that show it.
string TouchColonies_Has(aref colony)
{
	string has = "";
	if (sti(colony.business)) has = UiText("colonies.has.business");
	if (sti(colony.bank)) has = TouchColonies_Join(has, UiText("colonies.has.bank"));
	if (sti(colony.ships)) has = TouchColonies_Join(has, UiText("colonies.has.ships"));
	return has;
}

string TouchColonies_Join(string words, string more)
{
	if (words == "") return more;
	return words + ", " + more;
}

void TouchColonies_List(aref game, aref view)
{
	view.colonyColumns.c0.w = "1";
	aref rows;
	makearef(rows, view.colonies);
	for (int k = 0; k < TouchLib_Count(game, "colonies"); k++)
	{
		aref colony = TouchLib_Item(game, "colonies", k);
		aref row = TouchLib_Add(rows, "r");
		row.id = colony.key;
		row.cells.c0.text = colony.label;
		row.cells.c0.lines = 1;
		row.cells.c0.sub = TouchColonies_Has(colony);
		if (colony.flag != "")
		{
			row.cells.c0.icon = colony.flag;
			row.cells.c0.iconTone = "color";
			row.cells.c0.iconSize = 30;
		}
		row.selected = sti(colony.shown);
		if (sti(colony.shown)) view.colony.nation = colony.flag;
	}
}

void TouchColonies_Page(aref game, aref view)
{
	aref page;
	makearef(page, game.page);
	aref at;
	makearef(at, view.page);
	at.notice = page.notice;
	at.text = page.text;
	at.title = page.title;
	at.sub = page.sub;
	at.counter = page.counter;
	aref items, facts;
	makearef(items, at.facts);
	makearef(facts, page.facts);
	TouchColonies_Facts(facts, items);
	makearef(items, at.partFacts);
	makearef(facts, page.partFacts);
	TouchColonies_Facts(facts, items);
	int k, n, c, r;
	makearef(items, at.parts);
	for (k = 0; k < TouchLib_Count(page, "parts.options"); k++)
	{
		aref part = TouchLib_Item(page, "parts.options", k);
		TouchColonies_Tab(items, k, part.label, k == sti(page.parts.selected), sti(part.can));
	}
	if (TouchLib_Count(page, "parts.options") > 1) UiOn("parts", "select");
	makearef(items, at.steps);
	for (k = 0; k < TouchLib_Count(page, "steps"); k++)
	{
		aref step = TouchLib_Item(page, "steps", k);
		aref row = TouchLib_Add(items, "s");
		row.id = "step-" + step.key;
		row.label = step.label;
		row.text = step.value;
		row.left = step.left;
		row.right = step.right;
		UiOn(row.id + "-left", "");
		UiOn(row.id + "-right", "");
	}
	makearef(items, at.lists);
	at.none = "";
	for (n = 0; n < TouchLib_Count(page, "lists"); n++)
	{
		aref list = TouchLib_Item(page, "lists", n);
		if (TouchLib_Count(list, "rows") == 0) { at.none = list.kind; continue; }
		aref table = TouchLib_Add(items, "t");
		table.title = "";
		if (list.kind != "ships") table.title = UiText("colonies." + list.kind);
		aref columnsAt, rowsAt;
		makearef(columnsAt, table.columns);
		makearef(rowsAt, table.rows);
		int columns = TouchLib_Count(list, "columns");
		for (c = 0; c < columns; c++)
		{
			aref column = TouchLib_Item(list, "columns", c);
			columnsAt.("c" + c).label = column.label;
			columnsAt.("c" + c).w = "7";
			if (list.kind != "ships") continue;
			// a ship's kind and name take the room her rank leaves
			if (c == 0) columnsAt.("c" + c).w = "9";
			if (c == 1) columnsAt.("c" + c).w = "4";
		}
		for (r = 0; r < TouchLib_Count(list, "rows"); r++)
		{
			aref line = TouchLib_Item(list, "rows", r);
			aref cells = TouchLib_Add(rowsAt, "r");
			cells.id = line.key;
			for (c = 0; c < columns; c++)
			{
				string cell = "c" + c;
				if (c > 0 || list.kind != "ships") { cells.cells.(cell) = line.cells.(cell); continue; }
				cells.cells.(cell).text = line.cells.(cell);
				cells.cells.(cell).lines = 2;
			}
		}
	}
	if (GetAttributesNum(items) > 0) at.none = "";
}

void TouchColonies_Build()
{
	aref ui = GetEventData();
	if (ui.screen != "colonies") return;
	DeleteAttribute(&TouchColonies, "");
	aref game;
	makearef(game, TouchColonies.game);
	TouchAdpColonies_State(ui, game);
	DeleteAttribute(&TouchColonies_View, "");
	aref view;
	makearef(view, TouchColonies_View);
	view.title = game.title;
	aref sections;
	makearef(sections, game.sections);
	TouchLib_SectionHead(view, &TouchColonies_Header, "tradebook", sections);
	UiOn("header-back", "");
	view.empty = game.empty;
	if (game.empty != "")
	{
		UiShow(&TouchColonies_View);
		return;
	}
	view.counter = game.counter;
	TouchColonies_List(game, view);
	UiOn("colonies", "row");
	if (game.colony.label != "")
	{
		view.colony.title = game.colony.label;
		view.colony.sub = game.colony.sub;
		aref facts, items;
		makearef(items, view.pages);
		view.colony.page = "";
		for (int k = 0; k < TouchLib_Count(game, "pages.options"); k++)
		{
			aref page = TouchLib_Item(game, "pages.options", k);
			bool shown = k == sti(game.pages.selected);
			if (shown) view.colony.page = page.kind;
			TouchColonies_Tab(items, k, UiText("colonies." + page.kind), shown, sti(game.pages.can));
		}
		if (TouchLib_Count(game, "pages.options") > 1) UiOn("colony-tabs", "select");
		makearef(facts, game.colony.facts);
		makearef(items, view.colony.facts);
		if (view.colony.page == "about") TouchColonies_Facts(facts, items);
		TouchColonies_Page(game, view);
	}
	UiShow(&TouchColonies_View);
}

void TouchColonies_Tap()
{
	aref ui = GetEventData();
	if (ui.screen != "colonies") return;
	string id = GetEventData(), verb = GetEventData(), value = GetEventData();
	if (id == "header")
	{
		if (!TouchLib_SectionTap(&TouchColonies_Header, &TouchColonies_View, "tradebook", value)) return;
		TouchAdpColonies_Section(ui, value);
		UiHold();
		return;
	}
	if (id == "header-back") { TouchAdpColonies_Leave(ui); return; }
	aref game;
	makearef(game, TouchColonies.game);
	if (id == "colony-tabs")
	{
		TouchAdpColonies_Page(ui, TouchLib_TapIndex(value, TouchLib_Count(game, "pages.options"), "page"));
		UiHold();
		return;
	}
	if (id == "parts")
	{
		TouchAdpColonies_Part(ui, TouchLib_TapIndex(value, TouchLib_Count(game, "page.parts.options"), "part"));
		UiHold();
		return;
	}
	for (int k = 0; k < TouchLib_Count(game, "page.steps"); k++)
	{
		aref step = TouchLib_Item(game, "page.steps", k);
		string stem = "step-" + step.key;
		if (id == stem + "-left" || id == stem + "-right")
		{
			TouchAdpColonies_Step(ui, step.key, id == stem + "-right");
			UiHold();
			return;
		}
	}
	int colony = TouchLib_Find(game, "colonies", "key", value);
	if (colony < 0) return; // the colony tapped is no longer listed
	TouchAdpColonies_Choose(ui, colony);
	UiHold();
}

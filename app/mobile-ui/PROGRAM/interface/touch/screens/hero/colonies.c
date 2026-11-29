// SPDX-License-Identifier: GPL-3.0-only
// The colonies book, a hero section: the colonies the hero knows on the left (flag and name), the one shown on the
// right with its facts and its pages (what the game writes of it, the enterprise with its steppers, the ships left in
// its port, the bank accounts).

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

// Tabs {selected, can, options.o<k>.{label}} as c-tabs items, ids "<k>".
void TouchColonies_Tabs(aref tabs, aref items)
{
	for (int k = 0; k < TouchLib_Count(tabs, "options"); k++)
	{
		aref option = TouchLib_Item(tabs, "options", k);
		aref item = TouchLib_Add(items, "t");
		item.id = "" + k;
		item.label = option.label;
		item.selected = k == sti(tabs.selected);
		item.disabled = !sti(tabs.can);
	}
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
		if (colony.flag != "")
		{
			row.cells.c0.icon = colony.flag;
			row.cells.c0.iconTone = "color";
			row.cells.c0.iconSize = 30;
		}
		row.selected = sti(colony.shown);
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
	aref items, lines;
	makearef(items, at.lines);
	makearef(lines, page.lines);
	CopyAttributes(items, lines);
	makearef(items, at.facts);
	aref facts;
	makearef(facts, page.facts);
	TouchColonies_Facts(facts, items);
	aref parts;
	makearef(parts, page.parts);
	makearef(items, at.parts);
	TouchColonies_Tabs(parts, items);
	if (TouchLib_Count(page, "parts.options") > 1) UiOn("parts", "select");
	int k, n, c, r;
	makearef(items, at.steps);
	for (k = 0; k < TouchLib_Count(page, "steps"); k++)
	{
		aref step = TouchLib_Item(page, "steps", k);
		aref row = TouchLib_Add(items, "s");
		row.kind = "stepper";
		row.id = "step-" + step.key;
		row.label = step.label;
		row.text = step.value;
		row.left = step.left;
		row.right = step.right;
		UiOn(row.id + "-left", "");
		UiOn(row.id + "-right", "");
	}
	makearef(items, at.lists);
	for (n = 0; n < TouchLib_Count(page, "lists"); n++)
	{
		aref list = TouchLib_Item(page, "lists", n);
		aref table = TouchLib_Add(items, "t");
		aref columnsAt, rowsAt;
		makearef(columnsAt, table.columns);
		makearef(rowsAt, table.rows);
		int columns = TouchLib_Count(list, "columns");
		for (c = 0; c < columns; c++)
		{
			aref column = TouchLib_Item(list, "columns", c);
			columnsAt.("c" + c).label = column.label;
			columnsAt.("c" + c).w = "1";
		}
		for (r = 0; r < TouchLib_Count(list, "rows"); r++)
		{
			aref line = TouchLib_Item(list, "rows", r);
			aref cells = TouchLib_Add(rowsAt, "r");
			cells.id = line.key;
			for (c = 0; c < columns; c++) cells.cells.("c" + c) = line.cells.("c" + c);
		}
	}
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
		makearef(facts, game.colony.facts);
		makearef(items, view.colony.facts);
		TouchColonies_Facts(facts, items);
		aref pages;
		makearef(pages, game.pages);
		makearef(items, view.pages);
		TouchColonies_Tabs(pages, items);
		if (TouchLib_Count(game, "pages.options") > 1) UiOn("pages", "select");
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
	if (id == "pages")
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

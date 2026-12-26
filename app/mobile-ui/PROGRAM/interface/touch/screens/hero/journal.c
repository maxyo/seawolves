// SPDX-License-Identifier: GPL-3.0-only
// The journal, a hero section: a rail of its parts (tasks, completed ones, documents, property, statistics). A part of
// entries lists them with the last touched first, one always open on parchment: what is to be done next where the game
// says it, the newest record, then the story from its start. The property's pages: places with what lies in the one
// chosen, or tables; the statistics are one sheet of tables.

#event_handler("UiBuild", "TouchJournal_Build");
#event_handler("UiTap", "TouchJournal_Tap");

object TouchJournal;        // the adapter's state of the last build (.game)
object TouchJournal_View;
object TouchJournal_Header; // the section tapped while the game opens it (TouchLib_Section)

string TouchJournal_Parts[5] = {"quests", "done", "docs", "assets", "stats"};
string TouchJournal_Icons[5] = {"quest", "archive", "scroll", "chest", "title"};

void TouchJournal_Rail(aref game, aref view)
{
	aref rail;
	makearef(rail, view.sections);
	for (int i, string part: TouchJournal_Parts)
	{
		aref at = TouchLib_Add(rail, "s");
		at.id = part;
		at.icon = TouchJournal_Icons[i];
		at.label = UiText("journal." + part);
		at.selected = part == game.part;
		at.fresh = "";
		int k = TouchLib_Find(game, "pages", "part", part);
		if (k >= 0)
		{
			aref page = TouchLib_Item(game, "pages", k);
			if (sti(page.fresh) > 0) at.fresh = page.fresh;
		}
		UiOn("section-" + part, "");
	}
}

void TouchJournal_Subtabs(aref game, aref view)
{
	if (game.part != "assets") return;
	aref tabs;
	makearef(tabs, view.subtabs);
	for (int k = 0; k < TouchLib_Count(game, "pages"); k++)
	{
		aref page = TouchLib_Item(game, "pages", k);
		if (page.part == game.part)
		{
			aref at = TouchLib_Add(tabs, "t");
			at.id = page.id;
			at.label = page.label;
			at.selected = page.selected;
		}
	}
	UiOn("journal-tabs", "select");
}

void TouchJournal_Record(aref game, int k, aref out)
{
	aref record = TouchLib_Item(game, "text.records", k);
	out.date = record.date;
	out.text = record.text;
}

void TouchJournal_Text(aref game, aref view)
{
	view.entry.key = game.text.key;
	view.entry.title = game.text.title;
	view.entry.goal = game.text.goal;
	view.entry.track = "";
	if (CheckAttribute(game, "text.track"))
	{
		TouchLib_Copy(view, "entry.track", game, "text.track");
		UiOn("journal-track", "");
	}
	int count = TouchLib_Count(game, "text.records");
	view.entry.last = "";
	if (count > 0)
	{
		aref last;
		makearef(last, view.entry.last);
		TouchJournal_Record(game, 0, last);
	}
	aref story;
	makearef(story, view.entry.story);
	for (int k = count - 1; k > 0; k--) TouchJournal_Record(game, k, TouchLib_Add(story, "e"));
}

void TouchJournal_Entries(aref ui, aref game, aref view)
{
	view.empty = UiText("journal.no_" + game.part);
	object sorted;
	aref entries, list;
	makearef(entries, game.entries);
	makearef(list, view.list);
	TouchLib_Order(entries, "order", true, &sorted);
	for (int k = 0; k < GetAttributesNum(&sorted); k++)
	{
		aref entry = GetAttributeN(&sorted, k);
		aref row = TouchLib_Add(list, "r");
		row.id = entry.key;
		row.selected = entry.open;
		row.cells.c0.text = entry.label;
		row.cells.c0.lines = 3;
		row.cells.c0.sub = entry.day;
		if (sti(entry.fresh)) row.cells.c0.tag = UiText("journal.new");
		if (sti(entry.tracked)) row.cells.c0.icon = "eye";
	}
	if (k > 0) UiOn("entries", "row");
	if (CheckAttribute(game, "text")) { TouchJournal_Text(game, view); return; }
	if (k == 0 || sti(game.moving)) return;
	// Nothing open: the first entry of the list opens by itself.
	entry = GetAttributeN(&sorted, 0);
	TouchAdpJournal_Find(ui, entry.key);
	row = GetAttributeN(list, 0);
	row.selected = true;
	view.entry.key = entry.key;
	view.entry.title = entry.label;
	view.entry.goal = "";
	view.entry.track = "";
	view.entry.last = "";
	view.entry.story = "";
}

void TouchJournal_Table(aref table, aref tables, int from, int to)
{
	aref at = TouchLib_Add(tables, "t");
	at.id = table.id + "-" + from;
	aref heads, rows, row, cells, column, cell, out;
	makearef(heads, at.columns);
	makearef(rows, at.rows);
	int count = TouchLib_Count(table, "columns");
	int c;
	at.narrow = count < 5;
	at.count = count;
	bool pictures = false;
	bool words = false;
	for (c = 0; c < count; c++)
	{
		column = TouchLib_Item(table, "columns", c);
		out = TouchLib_Add(heads, "c");
		out.label = column.label;
		out.w = column.share;
		out.align = "right";
		if (c == 0 || sti(column.lines) > 1) out.align = "left";
		if (CheckAttribute(column, "image")) { pictures = true; out.align = "center"; }
		if (column.label != "") words = true;
	}
	// Columns headed by pictures: the head is the first row, words and pictures alike.
	at.head = words && !pictures;
	at.pictures = pictures;
	if (pictures)
	{
		row = TouchLib_Add(rows, "h");
		row.id = "head";
		makearef(cells, row.cells);
		for (c = 0; c < count; c++)
		{
			column = TouchLib_Item(table, "columns", c);
			out = TouchLib_Add(cells, "c");
			out.text = column.label;
			TouchLib_Copy(out, "image", column, "image");
			if (CheckAttribute(column, "image")) out.iconOnly = true;
		}
	}
	for (int k = from; k < to; k++)
	{
		row = TouchLib_Add(rows, "r");
		row.id = k;
		makearef(cells, row.cells);
		aref source = TouchLib_Item(table, "rows", k);
		for (c = 0; c < count; c++)
		{
			cell = TouchLib_Item(source, "cells", c);
			out = TouchLib_Add(cells, "c");
			out.text = cell.text;
			if (c == 0 || cell.sub != "") out.lines = 2;
			if (cell.sub != "") out.sub = cell.sub;
			if (cell.sign != "") out.sub = UiText("trade." + cell.sign);
			TouchLib_Copy(out, "image", cell, "image");
		}
	}
}

void TouchJournal_Tables(aref game, aref view)
{
	aref tables;
	makearef(tables, view.tables);
	for (int k = 0; k < TouchLib_Count(game, "tables"); k++)
	{
		aref table = TouchLib_Item(game, "tables", k);
		int rows = TouchLib_Count(table, "rows");
		// A long list of words with one number stands in two halves side by side.
		int half = rows;
		if (TouchLib_Count(table, "columns") == 2 && rows > 6) half = (rows + 1) / 2;
		TouchJournal_Table(table, tables, 0, half);
		if (half < rows) TouchJournal_Table(table, tables, half, rows);
	}
	TouchLib_Copy(view, "facts", game, "facts");
	view.empty = UiText("journal.nothing");
}

void TouchJournal_Places(aref game, aref view)
{
	view.empty = UiText("journal.nothing");
	view.places = "";
	if (!CheckAttribute(game, "places.shown")) return;
	aref list;
	makearef(list, view.places.rows);
	int count = TouchLib_Count(game, "places.rows");
	for (int k = 0; k < count; k++)
	{
		aref place = TouchLib_Item(game, "places.rows", k);
		if (count > 1)
		{
			aref row = TouchLib_Add(list, "r");
			row.id = place.key;
			row.selected = place.selected;
			row.cells.c0.text = place.label;
			row.cells.c0.lines = 2;
			row.cells.c0.sub = place.sub;
			TouchLib_Copy(row, "cells.c0.image", place, "image");
		}
		if (sti(place.selected)) view.places.key = place.key;
	}
	TouchLib_Copy(view, "places.shown", game, "places.shown");
	aref tables;
	makearef(tables, view.tables);
	if (CheckAttribute(game, "places.goods"))
	{
		aref goods;
		makearef(goods, game.places.goods);
		TouchJournal_Table(goods, tables, 0, TouchLib_Count(goods, "rows"));
	}
	if (count > 1) UiOn("places", "row");
}

void TouchJournal_Build()
{
	aref ui = GetEventData();
	if (ui.screen != "journal") return;
	DeleteAttribute(&TouchJournal, "");
	aref game;
	makearef(game, TouchJournal.game);
	TouchAdpJournal_State(ui, game);
	// A quest's record tapped on the HUD opened the journal: its entry opens.
	object subject;
	if (UiTake("journal", &subject))
	{
		TouchAdpJournal_Find(ui, subject.quest);
		game.moving = true;
	}
	DeleteAttribute(&TouchJournal_View, "");
	aref view;
	makearef(view, TouchJournal_View);
	view.title = game.title;
	view.section = game.part;
	if (CheckAttribute(game, "now"))
	{
		view.stats.now.value = game.now.day;
		if (game.now.time != "")
		{
			view.stats.now.label = game.now.day;
			view.stats.now.value = game.now.time;
		}
	}
	aref sections;
	makearef(sections, game.sections);
	TouchLib_SectionHead(view, &TouchJournal_Header, "journal", sections);
	TouchLib_Next(view, game);
	TouchJournal_Rail(game, view);
	TouchJournal_Subtabs(game, view);
	if (CheckAttribute(game, "entries")) TouchJournal_Entries(ui, game, view);
	else
	{
		if (CheckAttribute(game, "places")) TouchJournal_Places(game, view);
		else TouchJournal_Tables(game, view);
	}
	UiOn("header-back", "");
	// An open text: the back key leaves the journal as ← does (the game's own back only closes the text).
	if (CheckAttribute(game, "text")) UiBackTo("header-back");
	UiShow(&TouchJournal_View);
}

void TouchJournal_Tap()
{
	aref ui = GetEventData();
	if (ui.screen != "journal") return;
	string id = GetEventData(), verb = GetEventData(), value = GetEventData();
	aref game;
	makearef(game, TouchJournal.game);
	int k;
	aref at;
	if (id == "header")
	{
		if (!TouchLib_SectionTap(&TouchJournal_Header, &TouchJournal_View, "journal", value)) return;
		TouchAdpJournal_Section(ui, value);
		UiHold();
		return;
	}
	if (id == "next") { TouchAdpJournal_Next(ui); return; }
	if (id == "header-back") { TouchAdpJournal_Leave(ui); UiHold(); return; }
	if (TouchLib_StartsWith(id, "section-"))
	{
		string part = TouchLib_Cut(id, 8, strlen(id));
		if (part == game.part) return;
		k = TouchLib_Find(game, "pages", "part", part);
		if (k < 0) UiError("journal: the game has no page of " + part);
		at = TouchLib_Item(game, "pages", k);
		TouchAdpJournal_Page(ui, at.id);
		UiHold();
		return;
	}
	if (id == "journal-tabs") { TouchAdpJournal_Page(ui, value); UiHold(); return; }
	if (id == "journal-track") { TouchAdpJournal_Track(ui); UiHold(); return; }
	if (id == "entries")
	{
		k = TouchLib_Find(game, "entries", "key", value);
		if (k < 0) return; // the entry tapped is no longer listed
		at = TouchLib_Item(game, "entries", k);
		if (sti(at.open)) return;
		TouchAdpJournal_Open(ui, value);
		UiHold();
		return;
	}
	if (id == "places")
	{
		k = TouchLib_Find(game, "places.rows", "key", value);
		if (k < 0) return; // the place tapped is no longer listed
		at = TouchLib_Item(game, "places.rows", k);
		if (sti(at.selected)) return;
		TouchAdpJournal_Place(ui, value);
		UiHold();
		return;
	}
	UiError("journal: no tap of " + id);
}

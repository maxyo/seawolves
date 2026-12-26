// SPDX-License-Identifier: GPL-3.0-only
// The journal from the interface questbook. Implements contracts/journal.c. The common window shows either the titles
// of its page (QUEST_TITLE) or one entry's text (QUEST_TEXT): another entry is opened from the titles, after the
// window's back (its ProcessCancelExit turns it into "back to the titles"); the adapter keeps the titles it last saw
// of each page, so the list stays while a text is open. Caribbean Legend shows both at once and its back leaves the
// journal: there a title is opened at any time.
// data: pages.p<k>.{node (the game's tab), part, label (our string key, "" the game's TABSTR_ caption), entries (its
// titles are entries)}; books.b<k>.{places, goods (nodes), load (the places' column of "used / room"), facts.f<n> (its
// columns said of the place)}; tables.t<k>.{node, join (the table its rows go on in, "" its own)}; both with the
// layout shapes.<node>.c<n>.{text (the game's column), sub (the column under it, absent: none), share, sign (its picture
// tells the trade kind: signs.<picture>)}: a table without one shows its columns as they are.

// The walk: asked (the entry to open, as the game names it), looked.<tab> (pages that did not hold it), pending (the
// entry whose open was sent), open (the entry shown), text (a text was shown in the last build), leave (the player's back: the text closes, then the journal);
// titles.<tab>.e<k>.{id, label}; days.<quest>.{day, order}: an entry's last record.
object TouchLegJournal;

string TouchLegJournal_Active(aref ui, aref model)
{
	aref pages;
	makearef(pages, ui.data.pages);
	for (int k = 0; k < GetAttributesNum(pages); k++)
	{
		aref page = GetAttributeN(pages, k);
		string node = page.node;
		if (TouchLegLib_TabShown(model, node)) return node;
	}
	return "";
}

// A date line of the game's entry texts ("1 October 1654 11:14"): a digit first, a four-digit year, a time.
bool TouchLegJournal_DateLine(string line)
{
	if (strlen(line) == 0 || strlen(line) > 48 || !TouchLib_Digit(line, 0)) return false;
	if (findSubStr(line, ":", 0) < 0) return false;
	int run = 0;
	for (int i = 0; i < strlen(line); i++)
	{
		run = run + 1;
		if (!TouchLib_Digit(line, i)) run = 0;
		if (run >= 4) return true;
	}
	return false;
}

// The game's text of an entry as records {date, text}, one per date line.
void TouchLegJournal_Records(string text, aref out)
{
	string newline = TouchLib_Newline();
	aref record;
	int from = 0;
	while (from <= strlen(text))
	{
		int end = findSubStr(text, newline, from);
		if (end < 0) end = strlen(text);
		string line = TouchLib_Trim(TouchLib_Cut(text, from, end));
		from = end + 1;
		if (line != "")
		{
			bool date = TouchLegJournal_DateLine(line);
			if (date || GetAttributesNum(out) == 0)
			{
				record = TouchLib_Add(out, "r");
				record.date = "";
				record.text = "";
				if (date) record.date = line;
				else record.text = line;
			}
			else
			{
				record = GetAttributeN(out, GetAttributesNum(out) - 1);
				if (record.text != "") record.text = record.text + newline;
				record.text = record.text + line;
			}
		}
	}
}

// Sends a step of the walk and waits for its answer; the first build of an opening is still drawn.
void TouchLegJournal_Waits()
{
	UiHold();
	if (!UiFirst()) UiAwait();
}

// The window shows a text in place of its titles: they come back with its back.
bool TouchLegJournal_Reading(aref model)
{
	return CheckAttribute(model, "QUEST_TEXT") && TouchLib_Count(model, "QUEST_TITLE.rows") == 0;
}

// The next step towards the asked entry: the text closed, the title opened, or the next page of entries looked at.
// True while the walk goes on.
bool TouchLegJournal_Step(aref ui, aref model, string active)
{
	bool text = TouchLegJournal_Reading(model);
	if (sti(TouchLegJournal.leave))
	{
		if (text) return true;
		TouchLegJournal.leave = false;
		UiBack("");
		return true;
	}
	string answer = UiAnswer();
	if (TouchLegJournal.pending != "")
	{
		if (answer == "refused" || answer == "late") UiError("journal: the game did not open the entry " + TouchLegJournal.pending);
		if (answer == "applied") UiAwait();
		return true;
	}
	string asked = TouchLegJournal.asked;
	if (asked == "") return false;
	if (answer == "waiting") return true;
	if (answer == "refused" || answer == "late") UiError("journal: the game did not answer a step towards " + asked);
	if (text)
	{
		UiBack("");
		TouchLegJournal_Waits();
		return true;
	}
	int k = TouchLegLib_RowOf(model, "QUEST_TITLE", asked);
	if (k >= 0)
	{
		TouchLegJournal.pending = TouchLegLib_Act(model, "QUEST_TITLE", k, "open");
		TouchLegJournal.asked = "";
		TouchLegJournal_Waits();
		return true;
	}
	// A quest's record names its quest, not the page: the record that closes a quest moves it to the completed ones,
	// a document's is on the documents. Look there.
	if (active != "") TouchLegJournal.looked.(active) = true;
	aref pages;
	makearef(pages, ui.data.pages);
	for (k = 0; k < GetAttributesNum(pages); k++)
	{
		aref page = GetAttributeN(pages, k);
		string node = page.node;
		if (sti(page.entries) && !CheckAttribute(&TouchLegJournal, "looked." + node) && CheckAttribute(model, node))
		{
			if (UiOffers(node, "press"))
			{
				UiSend(node, "press", "");
				TouchLegJournal_Waits();
				return true;
			}
		}
	}
	UiError("journal: the entry " + asked + " is on none of the pages of entries");
	return false;
}

void TouchLegJournal_Titles(aref model, string active)
{
	DeleteAttribute(&TouchLegJournal, "titles." + active);
	TouchLegJournal.titles.(active) = "";
	aref titles;
	makearef(titles, TouchLegJournal.titles.(active));
	for (int k = 0; k < TouchLib_Count(model, "QUEST_TITLE.rows"); k++)
	{
		aref row = TouchLib_Item(model, "QUEST_TITLE.rows", k);
		aref at = TouchLib_Add(titles, "e");
		at.id = row.id;
		at.label = TouchLib_Trim(row.label);
	}
}

// The whole number a text is, grouped; any other text on one line, its parts between slashes.
string TouchLegJournal_Figure(string text)
{
	text = TouchLib_Trim(text);
	string out = "";
	int from = 0;
	while (from <= strlen(text))
	{
		int end = findSubStr(text, TouchLib_Newline(), from);
		if (end < 0) end = strlen(text);
		string part = TouchLib_Trim(TouchLib_Cut(text, from, end));
		if (part != "" && strlen(part) < 10 && TouchLib_FindDigit(part, 0, false) < 0) part = TouchLib_Thousands(sti(part));
		if (out != "" && part != "") out += " / ";
		out += part;
		from = end + 1;
	}
	return out;
}

// A date of the game's records ("1 October 1654 11:14"): out.day, out.time and out.order, the later the
// greater. A record in the words of another language (the game was played in it) keeps its day and has no order.
void TouchLegJournal_Date(string date, aref out)
{
	out.day = "";
	out.time = "";
	out.order = 0;
	date = TouchLib_Trim(date);
	if (!TouchLegJournal_DateLine(date)) return;
	int run = 0;
	int end = 0;
	while (run < 4)
	{
		run = run + 1;
		if (!TouchLib_Digit(date, end)) run = 0;
		end = end + 1;
	}
	out.day = TouchLib_Cut(date, 0, end);
	out.time = TouchLib_Trim(TouchLib_Cut(date, end, strlen(date)));
	int word = TouchLib_FindDigit(date, 0, false);
	string month = TouchLib_Trim(TouchLib_Cut(date, word, end - 4));
	for (int n = 1; n <= 12; n++)
	{
		if (TouchAdpJournalFacts_Month(n) == month)
		{
			out.order = (sti(TouchLib_Cut(date, end - 4, end)) * 12 + n) * 31 + sti(TouchLib_Cut(date, 0, word));
			return;
		}
	}
}

// days.<quest>: the entry's last record, read once an opening (the journal's texts do not change under it).
void TouchLegJournal_Last(string quest)
{
	if (CheckAttribute(&TouchLegJournal, "days." + quest)) return;
	TouchLegJournal.days.(quest) = "";
	aref at;
	makearef(at, TouchLegJournal.days.(quest));
	string date = "";
	string text = "";
	string from = "";
	ref hero = GetMainCharacter();
	int count = TouchLib_Count(hero, "QuestInfo." + quest + ".Text");
	if (count > 0) GetDateAndText(GetAttributeValue(TouchLib_Item(hero, "QuestInfo." + quest + ".Text", count - 1)), &date, &text, &from);
	TouchLegJournal_Date(date, at);
}

// The part of the journal an entry of the hero's QuestInfo is in, as the window sorts them on its pages.
string TouchLegJournal_PartOf(aref info)
{
	if (CheckAttribute(info, "InfoType")) return "docs";
	if (CheckAttribute(info, "Complete")) { if (sti(info.Complete)) return "done"; }
	return "quests";
}

// The entries not yet read of a part: the game colours their titles until they are opened.
int TouchLegJournal_Fresh(string part)
{
	ref hero = GetMainCharacter();
	int fresh = 0;
	for (int k = 0; k < TouchLib_Count(hero, "QuestInfo"); k++)
	{
		aref info = TouchLib_Item(hero, "QuestInfo", k);
		if (CheckAttribute(info, "color") && TouchLegJournal_PartOf(info) == part) fresh = fresh + 1;
	}
	return fresh;
}

// A cell of a table as the shape's column `shape` says.
void TouchLegJournal_Cell(aref ui, aref row, aref shape, aref out)
{
	int column = sti(shape.text);
	string cell = "c" + column;
	out.text = TouchLegJournal_Figure(TouchLegLib_Cell(row, column));
	out.sub = "";
	out.sign = "";
	if (CheckAttribute(shape, "sign"))
	{
		int from = sti(shape.sign);
		string picture = "c" + from;
		if (CheckAttribute(row, "cells." + picture + ".images.i0.image"))
		{
			picture = row.cells.(picture).images.i0.image;
			if (CheckAttribute(ui, "data.signs." + picture)) out.sign = ui.data.signs.(picture);
		}
	}
	if (CheckAttribute(shape, "sub")) out.sub = TouchLegJournal_Figure(TouchLegLib_Cell(row, sti(shape.sub)));
	TouchLib_Copy(out, "image", row, "cells." + cell + ".images.i0");
}

string TouchLegJournal_Head(aref model, string node, int column)
{
	string cell = "c" + column;
	if (!CheckAttribute(model, node + ".headers." + cell)) return "";
	return TouchLib_Trim(model.(node).headers.(cell));
}

// The layout of a table's columns: the one the data gives, else each column of the game's.
void TouchLegJournal_Shape(aref ui, aref model, string node, aref out)
{
	aref cells;
	if (CheckAttribute(ui, "data.shapes." + node))
	{
		makearef(cells, ui.data.shapes.(node));
		CopyAttributes(out, cells);
		return;
	}
	aref first = TouchLib_Item(model, node + ".rows", 0);
	makearef(cells, first.cells);
	for (int c = 0; c < GetAttributesNum(cells); c++)
	{
		string cell = "c" + c;
		out.(cell).text = c;
		out.(cell).share = 10;
		if (c == 0) out.(cell).share = 20;
	}
}

void TouchLegJournal_Rows(aref ui, aref model, string node, aref shape, aref out)
{
	for (int k = 0; k < TouchLib_Count(model, node + ".rows"); k++)
	{
		aref row = TouchLib_Item(model, node + ".rows", k);
		aref at = TouchLib_Add(out, "r");
		at.cells = "";
		aref cells;
		makearef(cells, at.cells);
		for (int c = 0; c < GetAttributesNum(shape); c++)
		{
			aref column = GetAttributeN(shape, c);
			aref cell = TouchLib_Add(cells, "c");
			TouchLegJournal_Cell(ui, row, column, cell);
			// A bare number under a word is told by its column's head ("Rank 5").
			if (cell.sub != "" && TouchLib_FindDigit(cell.sub, 0, false) < 0)
				cell.sub = TouchLegJournal_Head(model, node, sti(column.sub)) + " " + cell.sub;
		}
	}
}

// The table of `node` with rows as an entry of `tables`; none without them.
void TouchLegJournal_Table(aref ui, aref model, string node, aref tables)
{
	if (TouchLib_Count(model, node + ".rows") == 0) return;
	aref table = TouchLib_Add(tables, "t");
	table.id = node;
	object layout;
	aref shape;
	makearef(shape, layout.shape);
	TouchLegJournal_Shape(ui, model, node, shape);
	aref columns, rows;
	makearef(columns, table.columns);
	for (int c = 0; c < GetAttributesNum(shape); c++)
	{
		aref column = GetAttributeN(shape, c);
		aref at = TouchLib_Add(columns, "c");
		at.label = TouchLegJournal_Head(model, node, sti(column.text));
		at.share = column.share;
		at.lines = 1 + CheckAttribute(column, "sub");
		string cell = "c" + column.text;
		TouchLib_Copy(at, "image", model, node + ".headerImages." + cell);
	}
	makearef(rows, table.rows);
	TouchLegJournal_Rows(ui, model, node, shape, rows);
}

// A weight of the warehouse's "used / room" ("<1" is a number too).
float TouchLegJournal_Weight(string text, string what)
{
	int from = TouchLib_FindDigit(text, 0, true);
	if (from < 0) UiError("journal: no number in " + what + ": " + text);
	return UiNumber(TouchLib_Trim(TouchLib_Cut(text, from, strlen(text))), what);
}

// A page of places: warehouses, the towns whose prices are known.
void TouchLegJournal_Book(aref ui, aref model, aref book, aref out)
{
	string node = book.places;
	if (!CheckAttribute(model, node)) return;
	out.places = "";
	int shown = TouchLegLib_Selected(model, node);
	int count = TouchLib_Count(model, node + ".rows");
	if (shown < 0) shown = 0;
	aref rows, row;
	makearef(rows, out.places.rows);
	for (int k = 0; k < count; k++)
	{
		row = TouchLib_Item(model, node + ".rows", k);
		aref at = TouchLib_Add(rows, "r");
		at.key = row.id;
		at.label = TouchLib_Trim(TouchLegLib_Cell(row, 1));
		at.sub = TouchLib_Trim(TouchLegLib_Cell(row, 2));
		at.selected = k == shown;
		TouchLib_Copy(at, "image", row, "cells.c0.images.i0");
	}
	if (count == 0) return;
	row = TouchLib_Item(model, node + ".rows", shown);
	aref place;
	makearef(place, out.places.shown);
	place.label = TouchLib_Trim(TouchLegLib_Cell(row, 1));
	place.sub = TouchLib_Trim(TouchLegLib_Cell(row, 2));
	if (CheckAttribute(book, "load"))
	{
		string load = TouchLegLib_Cell(row, sti(book.load));
		int slash = findSubStr(load, "/", 0);
		// The game writes one number for a store filled to its room.
		int percent = 100;
		place.load.text = TouchLegJournal_Figure(load);
		if (slash >= 0)
		{
			place.load.text = TouchLegJournal_Figure(TouchLib_Cut(load, 0, slash)) + " / " + TouchLegJournal_Figure(TouchLib_Cut(load, slash + 1, strlen(load)));
			float room = TouchLegJournal_Weight(TouchLib_Cut(load, slash + 1, strlen(load)), "the warehouse's room");
			percent = 0;
			if (room > 0) percent = makeint(TouchLegJournal_Weight(TouchLib_Cut(load, 0, slash), "the warehouse's load") * 100.0 / room);
		}
		place.load.label = TouchLegJournal_Head(model, node, sti(book.load));
		place.load.percent = percent;
	}
	aref facts, columns;
	makearef(facts, place.facts);
	makearef(columns, book.facts);
	for (k = 0; k < GetAttributesNum(columns); k++)
	{
		int column = sti(GetAttributeValue(GetAttributeN(columns, k)));
		aref fact = TouchLib_Add(facts, "f");
		fact.label = TouchLegJournal_Head(model, node, column);
		fact.value = TouchLegJournal_Figure(TouchLegLib_Cell(row, column));
	}
	object holds;
	aref goods;
	makearef(goods, holds.tables);
	TouchLegJournal_Table(ui, model, book.goods, goods);
	if (GetAttributesNum(goods) > 0) TouchLib_Copy(out, "places.goods", &holds, "tables.t0");
}

// The entry whose place is on the parchment: the one shown, before the first the one on its way.
string TouchLegJournal_Shown()
{
	if (TouchLegJournal.open != "") return TouchLegJournal.open;
	return TouchLegJournal.pending;
}

void TouchLegJournal_Entries(string active, bool tasks, aref out)
{
	aref entries;
	makearef(entries, out.entries);
	ref hero = GetMainCharacter();
	for (int k = 0; k < TouchLib_Count(&TouchLegJournal, "titles." + active); k++)
	{
		aref title = TouchLib_Item(&TouchLegJournal, "titles." + active, k);
		aref entry = TouchLib_Add(entries, "e");
		string quest = title.id;
		entry.key = quest;
		entry.label = title.label;
		TouchLegJournal_Last(quest);
		entry.day = TouchLegJournal.days.(quest).day;
		entry.order = sti(TouchLegJournal.days.(quest).order);
		entry.fresh = CheckAttribute(hero, "QuestInfo." + quest + ".color");
		entry.tracked = false;
		if (tasks) entry.tracked = TouchAdpJournalFacts_Tracked(quest);
		if (sti(entry.tracked)) entry.order = sti(entry.order) + 10000000; // above any day's number (a year is 372)
		entry.open = quest == TouchLegJournal_Shown();
	}
}

// The open entry; the one on its way has its title only.
void TouchLegJournal_Text(aref model, string active, bool tasks, aref out)
{
	bool shown = CheckAttribute(model, "QUEST_TEXT");
	string quest = TouchLegJournal_Shown();
	out.text = "";
	out.text.key = quest;
	out.text.title = "";
	out.text.goal = "";
	if (CheckAttribute(&TouchLegJournal, "titles." + active))
	{
		int k = TouchLib_Find(&TouchLegJournal, "titles." + active, "id", quest);
		if (k >= 0)
		{
			aref title = TouchLib_Item(&TouchLegJournal, "titles." + active, k);
			out.text.title = title.label;
		}
	}
	if (!shown) return;
	if (tasks && quest != "") out.text.goal = TouchAdpJournalFacts_Goal(quest);
	if (CheckAttribute(model, "QUEST_TRACK.offers.press"))
	{
		out.text.track.on = TouchAdpJournalFacts_Tracked(quest);
		out.text.track.label = TouchLib_Trim(TouchLegLib_Label(model, "QUEST_TRACK"));
	}
	aref records;
	makearef(records, out.text.records);
	TouchLegJournal_Records(model.QUEST_TEXT.label, records);
}

void TouchAdpJournal_State(aref ui, aref out)
{
	aref model = TouchLegLib_Model(ui);
	if (UiFirst())
	{
		DeleteAttribute(&TouchLegJournal, "");
		TouchLegJournal.asked = "";
		TouchLegJournal.pending = "";
		TouchLegJournal.open = "";
		TouchLegJournal.leave = false;
		TouchLegJournal.text = false;
	}
	string active = TouchLegJournal_Active(ui, model);
	bool text = CheckAttribute(model, "QUEST_TEXT");
	if (!TouchLegJournal_Reading(model) && active != "") TouchLegJournal_Titles(model, active);
	string answer = UiAnswer();
	// A text where there was none is the one asked for; another in its place, once the game has answered.
	if (text && TouchLegJournal.pending != "" && (!sti(TouchLegJournal.text) || answer == "applied" || answer == ""))
	{
		TouchLegJournal.open = TouchLegJournal.pending;
		TouchLegJournal.pending = "";
	}
	if (!text) TouchLegJournal.open = "";
	TouchLegJournal.text = text;
	bool walks = TouchLegJournal_Step(ui, model, active);
	out.moving = walks || answer == "waiting";
	out.title = TouchLib_Trim(TouchLegLib_Title(model));
	string today = TouchLib_Trim(TouchLegLib_Label(model, "CURRENT_DATE_CAPTION"));
	if (today != "")
	{
		aref now;
		makearef(now, out.now);
		TouchLegJournal_Date(today, now);
		if (now.day == "") now.day = today;
	}
	TouchLegLib_Sections(model, out);
	TouchLegLib_Next(ui, model, out);
	out.part = "";
	aref pages, page, at, shown;
	makearef(pages, ui.data.pages);
	makearef(shown, out.pages);
	bool entries = false;
	int k;
	string node;
	for (k = 0; k < GetAttributesNum(pages); k++)
	{
		page = GetAttributeN(pages, k);
		node = page.node;
		if (CheckAttribute(model, node))
		{
			at = TouchLib_Add(shown, "p");
			at.id = node;
			at.part = page.part;
			// The caption TABSTR_<page>, or TABSTR_<page>N where the game shows that one (Caribbean Legend).
			string caption = "TABSTR_" + TouchLib_Cut(node, 7, strlen(node));
			at.label = TouchLib_Trim(TouchLegLib_Label(model, caption));
			if (at.label == "") at.label = TouchLib_Trim(TouchLegLib_Label(model, caption + "N"));
			at.selected = node == active;
			at.fresh = 0;
			if (sti(page.entries)) at.fresh = TouchLegJournal_Fresh(page.part);
			if (node == active)
			{
				out.part = page.part;
				entries = sti(page.entries);
			}
		}
	}
	if (entries)
	{
		out.entries = "";
		if (CheckAttribute(&TouchLegJournal, "titles." + active)) TouchLegJournal_Entries(active, out.part == "quests", out);
		if (TouchLegJournal_Reading(model) || TouchLegJournal_Shown() != "") TouchLegJournal_Text(model, active, out.part == "quests", out);
	}
	aref specs, tables;
	makearef(specs, ui.data.books);
	for (k = 0; k < GetAttributesNum(specs); k++) TouchLegJournal_Book(ui, model, GetAttributeN(specs, k), out);
	makearef(specs, ui.data.tables);
	makearef(tables, out.tables);
	for (k = 0; k < GetAttributesNum(specs); k++)
	{
		aref spec = GetAttributeN(specs, k);
		node = spec.node;
		if (spec.join == "") TouchLegJournal_Table(ui, model, node, tables);
		else
		{
			int host = TouchLib_Find(out, "tables", "id", spec.join);
			if (host >= 0 && TouchLib_Count(model, node + ".rows") > 0)
			{
				object layout;
				DeleteAttribute(&layout, "");
				aref shape, rows;
				makearef(shape, layout.shape);
				TouchLegJournal_Shape(ui, model, node, shape);
				at = TouchLib_Item(out, "tables", host);
				makearef(rows, at.rows);
				TouchLegJournal_Rows(ui, model, node, shape, rows);
			}
		}
	}
	makearef(specs, ui.data.facts);
	makearef(at, out.facts);
	for (k = 0; k < GetAttributesNum(specs); k++)
	{
		string line = TouchLib_Trim(TouchLegLib_Label(model, GetAttributeValue(GetAttributeN(specs, k))));
		if (line != "")
		{
			aref fact = TouchLib_Add(at, "f");
			fact.text = line;
		}
	}
}

void TouchAdpJournal_Page(aref ui, string page)
{
	if (!UiOffers(page, "press")) return;
	UiSend(page, "press", "");
}

void TouchAdpJournal_Open(aref ui, string key)
{
	aref model = TouchLegLib_Model(ui);
	if (key == TouchLegJournal.open) return;
	TouchLegJournal.asked = key;
	DeleteAttribute(&TouchLegJournal, "looked");
	if (TouchLegJournal_Reading(model)) { UiBack(""); return; }
	TouchLegJournal.pending = TouchLegLib_Act(model, "QUEST_TITLE", TouchLegLib_RowOf(model, "QUEST_TITLE", key), "open");
	TouchLegJournal.asked = "";
}

// In a build, after State: the walk to the quest's entry starts from the page shown.
void TouchAdpJournal_Find(aref ui, string quest)
{
	aref model = TouchLegLib_Model(ui);
	TouchLegJournal.asked = quest;
	DeleteAttribute(&TouchLegJournal, "looked");
	TouchLegJournal_Step(ui, model, TouchLegJournal_Active(ui, model));
}

void TouchAdpJournal_Track(aref ui)
{
	UiSend("QUEST_TRACK", "press", "");
}

void TouchAdpJournal_Place(aref ui, string key)
{
	aref model = TouchLegLib_Model(ui);
	aref books;
	makearef(books, ui.data.books);
	for (int k = 0; k < GetAttributesNum(books); k++)
	{
		aref book = GetAttributeN(books, k);
		string node = book.places;
		if (CheckAttribute(model, node))
		{
			int row = TouchLegLib_RowOf(model, node, key);
			if (row < 0) return; // the place tapped is no longer listed
			aref at = TouchLib_Item(model, node + ".rows", row);
			if (at.value != "1") TouchLegLib_Choose(model, node, row);
			return;
		}
	}
}

void TouchAdpJournal_Section(aref ui, string section)
{
	TouchLegLib_Section(TouchLegLib_Model(ui), section);
}

// The player's back: a text shown in place of the titles closes first (the window's back), then the journal.
void TouchAdpJournal_Next(aref ui)
{
	UiSend(ui.data.next.node, "press", "");
}

void TouchAdpJournal_Leave(aref ui)
{
	if (TouchLegJournal_Reading(TouchLegLib_Model(ui))) TouchLegJournal.leave = true;
	UiBack("");
}

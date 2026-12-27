// SPDX-License-Identifier: GPL-3.0-only
// What every adapter of this lineage reads the game's interfaces by: captions, the cells of a TABLE_LIST, the rows of
// a choice, the game's amount window filled and confirmed, the purse caption, the hero sections and the game's
// descriptions.

aref TouchLegLib_Model(aref ui)
{
	aref model;
	makearef(model, ui.model);
	return model;
}

// The first of the window's exit buttons `nodes` (names between spaces) it has, "" for none: what UiBack leaves by.
string TouchLegLib_Exit(aref model, string nodes)
{
	object names;
	TouchLib_Words(nodes, &names);
	for (int k = 0; k < GetAttributesNum(&names); k++)
	{
		aref name = GetAttributeN(&names, k);
		if (CheckAttribute(model, name.text)) return name.text;
	}
	return "";
}

// A button of the window as the game offers it: out.{label (its caption), can (it offers a press), reason}; no
// caption, false and no reason without the node (or without a node named).
void TouchLegLib_Button(aref model, string node, aref out)
{
	out.label = "";
	out.can = false;
	out.reason = "";
	if (node == "" || !CheckAttribute(model, node)) return;
	out.label = model.(node).label;
	out.can = UiOffers(node, "press");
	out.reason = model.(node).reason;
}

// The window's button `node` as the game offers it (TouchLegLib_Button, its caption trimmed) as out.<key>; nothing
// without the node.
void TouchLegLib_ButtonAs(aref model, string node, aref out, string key)
{
	if (!CheckAttribute(model, node)) return;
	aref at;
	makearef(at, out.(key));
	TouchLegLib_Button(model, node, at);
	at.label = TouchLib_Trim(at.label);
}

// The way from this window to its neighbour in the same house (the yard and its cannons), where the binding names the
// game's button data.next.{node, icon (ours)}: out.next.{label, can, reason, icon}; nothing without the node.
void TouchLegLib_Next(aref ui, aref model, aref out)
{
	if (!CheckAttribute(ui, "data.next") || !CheckAttribute(model, ui.data.next.node)) return;
	TouchLegLib_ButtonAs(model, ui.data.next.node, out, "next");
	out.next.icon = ui.data.next.icon;
}

// The game's open question of a menu window, as its nodes {yes, no, text, names (its "no" has the answer's caption)}:
// CONFIRM_WINDOW_MB_YES/NO with CONFIRM_WINDOW_STRINGS, CONFIRM_EXIT_YES/NO with CONFIRM_EXIT_TEXT (whose "no"
// caption is not the answer's), CONFIRM_YES/NO with CONFIRM_TEXT, a notice CONFIRM_YES1 with CONFIRM_TEXT (one answer,
// no "no"), the popup a later game's scripts make over any window (OK_ / CANCEL_BUTTON_CONFIRMATION_POPUP with
// TEXT_ or RICH_TEXT_CONFIRMATION_POPUP) and its notice (OK_BUTTON_ERROR with TEXT_ERROR, one answer). False while none
// is open.
bool TouchLegLib_Question(aref model, aref out)
{
	if (TouchLegLib_QuestionOf(model, out, "CONFIRM_WINDOW_MB_YES", "CONFIRM_WINDOW_MB_NO", "CONFIRM_WINDOW_STRINGS", true)) return true;
	if (TouchLegLib_QuestionOf(model, out, "CONFIRM_EXIT_YES", "CONFIRM_EXIT_NO", "CONFIRM_EXIT_TEXT", false)) return true;
	if (TouchLegLib_QuestionOf(model, out, "CONFIRM_YES", "CONFIRM_NO", "CONFIRM_TEXT", true)) return true;
	if (TouchLegLib_QuestionOf(model, out, "CONFIRM_YES1", "", "CONFIRM_TEXT", true)) return true;
	if (TouchLegLib_QuestionOf(model, out, "OK_BUTTON_ERROR", "", "TEXT_ERROR", true)) return true;
	string popupText = "TEXT_CONFIRMATION_POPUP";
	if (CheckAttribute(model, "RICH_TEXT_CONFIRMATION_POPUP")) popupText = "RICH_TEXT_CONFIRMATION_POPUP";
	return TouchLegLib_QuestionOf(model, out, "OK_BUTTON_CONFIRMATION_POPUP", "CANCEL_BUTTON_CONFIRMATION_POPUP", popupText, true);
}

bool TouchLegLib_QuestionOf(aref model, aref out, string yes, string no, string text, bool names)
{
	if (!CheckAttribute(model, yes)) return false;
	out.yes = yes;
	out.no = no;
	out.text = text;
	out.names = names;
	return true;
}

// The open question as out.{question (its lines), no (the game's caption of its "no", "" none), canNo}.
void TouchLegLib_Asked(aref model, aref out)
{
	object set;
	if (!TouchLegLib_Question(model, &set)) UiError("no question of the game is open");
	out.question = TouchLegLib_Text(model, set.text);
	out.canNo = set.no != "" && CheckAttribute(model, set.no);
	out.no = "";
	if (sti(set.names)) out.no = TouchLegLib_Label(model, set.no);
}

// The node of the open question's answer.
string TouchLegLib_Reply(aref model, bool yes)
{
	object set;
	if (!TouchLegLib_Question(model, &set)) UiError("no question of the game is open");
	if (yes) return set.yes;
	return set.no;
}

// The caption of an optional node, "" without it (or without a node named).
string TouchLegLib_Label(aref model, string node)
{
	if (node == "") return "";
	if (!CheckAttribute(model, node)) return "";
	return model.(node).label;
}

// What a picture inside a game's text stands for, in our words; "" for one that only adorns it.
string TouchLegLib_MarkWord(string picture)
{
	object words = {Hull = "ship.hull", Crew = "ship.crew", Sails = "ship.sails"};
	if (CheckAttribute(&words, picture)) return UiText(words.(picture));
	return "";
}

// The text of an optional node with the word of each picture at the head of the line it marks (context.marks:
// "<line>:<picture>,…").
string TouchLegLib_MarkedText(aref model, string node)
{
	string text = TouchLegLib_Label(model, node);
	if (!CheckAttribute(model, node + ".context.marks")) return text;
	string marks = model.(node).context.marks + ",";
	object words;
	int from = 0;
	while (from < strlen(marks))
	{
		int end = findSubStr(marks, ",", from);
		int colon = findSubStr(marks, ":", from);
		if (colon < 0 || colon > end) UiError("the pictures of " + node + ": " + marks);
		string line = "l" + TouchLib_Cut(marks, from, colon);
		words.(line) = TouchLegLib_MarkWord(TouchLib_Cut(marks, colon + 1, end));
		from = end + 1;
	}
	string out = "";
	from = 0;
	for (int k = 0; from <= strlen(text); k++)
	{
		end = findSubStr(text, TouchLib_Newline(), from);
		if (end < 0) end = strlen(text);
		string said = TouchLib_Cut(text, from, end);
		string id = "l" + k;
		if (CheckAttribute(&words, id)) { if (words.(id) != "") said = words.(id) + " " + TouchLib_Trim(said); }
		if (k > 0) out += TouchLib_Newline();
		out += said;
		from = end + 1;
	}
	return out;
}

// The window's title: its TITLE, else the caption STR_TITLE of its header part (Caribbean Legend's).
string TouchLegLib_Title(aref model)
{
	string title = TouchLegLib_Label(model, "TITLE");
	if (title == "") title = TouchLegLib_Label(model, "STR_TITLE");
	return title;
}

// A tab of the window is the one shown: the engine's mark (value "1" or "0") where it gives one, else the game draws
// it with its selected picture ("TabSelected", "TabSelected<n>": Caribbean Legend's picture tabs; the mark's games use
// those pictures the other way round).
bool TouchLegLib_TabShown(aref model, string node)
{
	if (!CheckAttribute(model, node)) return false;
	if (model.(node).value != "") return model.(node).value == "1";
	if (!CheckAttribute(model, node + ".images.i0.image")) return false;
	return TouchLib_StartsWith(model.(node).images.i0.image, "TabSelected");
}

// The texts of an optional node in its order as {text} entries <prefix><n> of `out`: the rows of a multi-line text,
// else its label; an empty one is left out.
void TouchLegLib_Lines(aref model, string node, aref out, string prefix)
{
	if (node == "") return;
	if (!CheckAttribute(model, node)) return;
	aref line;
	if (!CheckAttribute(model, node + ".rows"))
	{
		if (model.(node).label == "") return;
		line = TouchLib_Add(out, prefix);
		line.text = model.(node).label;
		return;
	}
	aref rows;
	makearef(rows, model.(node).rows);
	for (int k = 0; k < GetAttributesNum(rows); k++)
	{
		aref row = GetAttributeN(rows, k);
		if (row.label != "")
		{
			line = TouchLib_Add(out, prefix);
			line.text = row.label;
		}
	}
}

// The texts of an optional node (TouchLegLib_Lines) as one text, a line each; "" for none.
string TouchLegLib_Text(aref model, string node)
{
	object lines;
	TouchLegLib_Lines(model, node, &lines, "l");
	string text = "";
	for (int k = 0; k < GetAttributesNum(&lines); k++)
	{
		aref line = GetAttributeN(&lines, k);
		if (k > 0) text += TouchLib_Newline();
		text += line.text;
	}
	return text;
}

// The paragraphs of an optional node's text, {text, head}: an empty line parts them; a head is a line of its own, by the
// numbers of the node's `heads`.
void TouchLegLib_Parts(aref model, string node, aref out)
{
	string text = TouchLegLib_Text(model, node);
	object heads;
	if (CheckAttribute(model, node + ".context.heads")) TouchLib_Numbers(model.(node).context.heads, &heads);
	string line = TouchLib_Newline();
	string part = "";
	int from = 0;
	int next = 0; // the head awaited
	for (int n = 0; from <= strlen(text); n++)
	{
		int end = findSubStr(text, line, from);
		if (end < 0) end = strlen(text);
		string words = TouchLib_Trim(TouchLib_Cut(text, from, end));
		from = end + 1;
		string at = "n" + next;
		bool head = false;
		if (CheckAttribute(&heads, at)) head = sti(heads.(at)) == n;
		if (words == "" || head)
		{
			TouchLegLib_Part(part, false, out);
			part = "";
		}
		if (head) { TouchLegLib_Part(words, true, out); next++; continue; }
		if (part != "") part = part + line;
		part = part + words;
	}
	TouchLegLib_Part(part, false, out);
}

void TouchLegLib_Part(string text, bool head, aref out)
{
	if (text == "") return;
	aref at = TouchLib_Add(out, "p");
	at.text = text;
	at.head = head;
}

// A node's first picture copied to `out` ({kind, group, image, uv}), false without one.
bool TouchLegLib_NodeImage(aref model, string node, aref out)
{
	if (node == "") return false;
	if (!CheckAttribute(model, node)) return false;
	aref at;
	makearef(at, model.(node));
	return TouchLegLib_Image(at, out);
}

// The text of a row's column; -1 is a column the window does not have.
string TouchLegLib_Cell(aref row, int column)
{
	if (column < 0) return "";
	string cell = "c" + column;
	if (!CheckAttribute(row, "cells." + cell)) UiError("row " + row.id + " has no column " + column);
	return row.cells.(cell).text;
}

int TouchLegLib_Amount(aref row, int column, string what)
{
	return UiAmount(TouchLegLib_Cell(row, column), what);
}

// A row's picture: its column's, else the row's own, else the first a cell of it has.
void TouchLegLib_Picture(aref row, int column, aref out)
{
	aref cells;
	makearef(cells, row.cells);
	string cell = "c" + column;
	aref named;
	makearef(named, cells.(cell));
	if (TouchLegLib_Image(named, out)) return;
	if (TouchLegLib_Image(row, out)) return;
	for (int i = 0; i < GetAttributesNum(cells); i++)
		if (TouchLegLib_Image(GetAttributeN(cells, i), out)) return;
}

// The first image of a node, row or cell whole, the part of a texture it shows included; false without one.
bool TouchLegLib_Image(aref at, aref out)
{
	if (!CheckAttribute(at, "images.i0")) return false;
	aref image;
	makearef(image, at.images.i0);
	CopyAttributes(out, image);
	return true;
}

// An item's figures as the window's own table `node` writes them, each under the game's picture of its kind: out.stats
// {value, image}.
void TouchLegLib_Figures(aref model, string node, aref out)
{
	aref stats;
	makearef(stats, out.stats);
	for (int k = 0; k < TouchLib_Count(model, node + ".rows"); k++)
	{
		aref row = TouchLib_Item(model, node + ".rows", k);
		aref cells;
		makearef(cells, row.cells);
		for (int n = 0; n < GetAttributesNum(cells); n++)
		{
			aref cell = GetAttributeN(cells, n);
			string value = UiDecimal(TouchLib_Trim(UiOneLine(cell.text)));
			if (value != "")
			{
				aref at = TouchLib_Add(stats, "s");
				at.value = value;
				aref image;
				makearef(image, at.image);
				if (!TouchLegLib_Image(cell, image)) UiError("a figure of " + node + " without its picture: " + value);
			}
		}
	}
}

// A ship's own traits (SHIP_PERK1, SHIP_PERK2), described by the window's tooltip function `describe` for the captain
// `chr` of the ship shown: out.traits.t<k>.{image, title (the general word for it), name, body (what it does, for a
// reading titled by the name)}.
void TouchLegLib_Traits(aref model, string describe, ref chr, aref out)
{
	aref traits;
	makearef(traits, out.traits);
	for (int n = 1; n <= 2; n++)
	{
		string node = "SHIP_PERK" + n;
		object image;
		if (!TouchLegLib_NodeImage(model, node, &image)) continue;
		string header = "";
		string text = "";
		string more = "";
		string last = "";
		string picture = "";
		string group = "";
		string groupPicture = "";
		call (describe)(chr, node, &header, &text, &more, &last, &picture, &group, &groupPicture);
		aref at = TouchLib_Add(traits, "t");
		aref shown;
		makearef(shown, at.image);
		CopyAttributes(shown, &image);
		at.title = TouchLib_Trim(UiPlainText(header));
		string plain = TouchLib_Trim(UiPlainText(text));
		int line = findSubStr(plain, TouchLib_Newline(), 0);
		at.name = plain;
		string body = "";
		if (line > 0)
		{
			at.name = TouchLib_Cut(plain, 0, line);
			body = TouchLib_Cut(plain, line, strlen(plain));
		}
		at.body = TouchLegLib_StockText(TouchLib_Trim(UiPlainText(body + TouchLib_Newline() + last)));
	}
}

// The rows of a choice node (ships, characters) as {key, label, selected, can}, "" without the node.
void TouchLegLib_Choices(aref model, string node, aref out)
{
	if (!CheckAttribute(model, node + ".rows")) return;
	aref rows;
	makearef(rows, model.(node).rows);
	for (int k = 0; k < GetAttributesNum(rows); k++)
	{
		aref row = GetAttributeN(rows, k);
		object choice = {key = row.id, label = row.label, selected = row.value == "1",
		                 can = CheckAttribute(row, "offers.select")};
		aref at = TouchLib_Add(out, "s");
		CopyAttributes(at, &choice);
	}
}

void TouchLegLib_Choose(aref model, string node, int k)
{
	TouchLegLib_Act(model, node, k, "select");
}

// `verb` sent to row k of `node`, guarded by the row's id; returns that id.
string TouchLegLib_Act(aref model, string node, int k, string verb)
{
	aref row = TouchLib_Item(model, node + ".rows", k);
	object action = {node = node, row = row.index, verb = verb, value = row.id};
	UiSendTo(&action);
	return row.id;
}

// k of the row of `node` the game marks selected, -1 none: what none means is the caller's.
int TouchLegLib_Selected(aref model, string node)
{
	for (int k = 0; k < TouchLib_Count(model, node + ".rows"); k++)
	{
		aref row = TouchLib_Item(model, node + ".rows", k);
		if (row.value == "1") return k;
	}
	return -1;
}

// k of the row of `node` whose id is `id`, -1 none.
int TouchLegLib_RowOf(aref model, string node, string id)
{
	for (int k = 0; k < TouchLib_Count(model, node + ".rows"); k++)
	{
		aref row = TouchLib_Item(model, node + ".rows", k);
		if (row.id == id) return k;
	}
	return -1;
}

// The game's amount window QTY_*: its field (QTY_EDIT, or QTY_EDITBOX in the windows that name it so).
string TouchLegLib_Edit(aref model)
{
	if (CheckAttribute(model, "QTY_EDIT")) return "QTY_EDIT";
	return "QTY_EDITBOX";
}

// The amount window's confirm button as the window names it ("" none shown): QTY_OK_BUTTON, or Caribbean Legend's
// QTY_BUYSELL_BUTTON (its store) and QTY_HIREFIRE_BUTTON (its crew hire), whose window has no cancel.
string TouchLegLib_Ok(aref model)
{
	return TouchLegLib_Exit(model, "QTY_OK_BUTTON QTY_BUYSELL_BUTTON QTY_HIREFIRE_BUTTON");
}

// The amount window is shown (the game opens it on the selected row of its list and keeps that row selected).
bool TouchLegLib_Window(aref model)
{
	if (!CheckAttribute(model, TouchLegLib_Edit(model))) return false;
	// Caribbean Legend's store shows its amount panel for the selected row, its confirm only once an amount is set.
	if (TouchLegLib_Ok(model) != "" || CheckAttribute(model, "QTY_CANCEL_BUTTON")) return true;
	return CheckAttribute(model, "QTY_INFO_SHIP_QTY");
}

// Row k of list `node` as the player's tap opens it: activated where it offers it, else selected; true when a window
// comes.
bool TouchLegLib_Open(aref model, string node, int k)
{
	aref row = TouchLib_Item(model, node + ".rows", k);
	string verb = "select";
	if (CheckAttribute(row, "offers.activate")) verb = "activate";
	TouchLegLib_Act(model, node, k, verb);
	return verb == "activate";
}

// The open window closed with its cancel, guarded by the id of the row it is open on.
void TouchLegLib_Cancel(string guard)
{
	object action = {node = "QTY_CANCEL_BUTTON", verb = "press", value = "", guard = guard};
	UiSendTo(&action);
}

// The window takes `amount` (< 0 gives), guarded by the row it was opened on. Its edit box reads every number after a
// negative one as giving until a zero: the zero goes first, in the same flush.
void TouchLegLib_Offer(aref model, int amount, string row)
{
	object value = {node = TouchLegLib_Edit(model), verb = "edit", value = "" + amount, guard = row, lead = "0"};
	UiSendTo(&value);
}

// Asks how much of `theirs` and of `ours` the window lets the player take and give of its row: the engine offers it the
// whole of either and leaves it as it was (TouchLegLib_Reached). Only for a window whose script does nothing but write
// its own texts when an amount is offered.
void TouchLegLib_Reach(aref model, int theirs, int ours, string row)
{
	object ask = {node = TouchLegLib_Edit(model), verb = "reach", value = "" + theirs + "," + ours, guard = row};
	UiSendTo(&ask);
}

// The answer for the open row, out.{take, give}; false while it was not asked.
bool TouchLegLib_Reached(aref model, string row, aref out)
{
	string edit = TouchLegLib_Edit(model);
	if (!CheckAttribute(model, edit + ".context.row")) return false;
	if (model.(edit).context.row != row) return false;
	out.take = model.(edit).context.take;
	out.give = model.(edit).context.give;
	return true;
}

// The window takes `amount` and its OK.
void TouchLegLib_Confirm(aref model, int amount, string row)
{
	TouchLegLib_Offer(model, amount, row);
	TouchLegLib_Accept(model, row);
}

// The window's OK for the amount it holds.
void TouchLegLib_Accept(aref model, string row)
{
	object press = {node = TouchLegLib_Ok(model), verb = "press", value = "", guard = row};
	UiSendTo(&press);
}

// The game's category tabs TABBTN_<n> with their captions TABSTR_<n> as {node (pressed: the caption where it takes
// it), id (the tab's button: it stays when other tabs come or go), label (`words` t<n>, else the game's), selected,
// can}; none without tabs.
void TouchLegLib_Tabs(aref model, aref words, aref out)
{
	aref tabs;
	makearef(tabs, out.tabs);
	for (int position = 1; position <= 8; position++)
	{
		string caption = "TABSTR_" + position;
		string button = "TABBTN_" + position;
		string word = "t" + position;
		if (CheckAttribute(model, button) && TouchLegLib_Label(model, caption) != "")
		{
			object tab = {id = button, node = button, label = model.(caption).label, selected = TouchLegLib_TabShown(model, button)};
			if (CheckAttribute(model, caption + ".offers.press")) tab.node = caption;
			if (CheckAttribute(words, word)) tab.label = UiText(words.(word));
			tab.can = UiOffers(tab.node, "press");
			aref at = TouchLib_Add(tabs, "t");
			CopyAttributes(at, &tab);
		}
	}
	if (GetAttributesNum(tabs) == 0) DeleteAttribute(out, "tabs");
}

// Our mark of each tab, `data`.<key>.<the tab's button>, and a second one for a tab of two kinds of things, `data`.<key>Too;
// "" for one we do not know.
void TouchLegLib_TabIcons(aref data, string key, aref out)
{
	for (int n = 0; n < TouchLib_Count(out, "tabs"); n++)
	{
		aref tab = TouchLib_Item(out, "tabs", n);
		tab.icon = "";
		tab.iconToo = "";
		if (CheckAttribute(data, key + "." + tab.id)) tab.icon = data.(key).(tab.id);
		if (CheckAttribute(data, key + "Too." + tab.id)) tab.iconToo = data.(key + "Too").(tab.id);
	}
}

// Our money from the game's "Наши деньги 1 500 песо" (OUR_GOLD, in Caribbean Legend's hire QTY_OUR_GOLD): out.value
// (its figure), out.currency (the string key of what the merchant takes, "" money); false without it.
bool TouchLegLib_Purse(aref model, aref out)
{
	string node = TouchLegLib_Exit(model, "OUR_GOLD QTY_OUR_GOLD");
	if (node == "") return false;
	// The figure alone, in our groups of three (the games separate them with spaces of their own kinds).
	out.value = TouchLib_Thousands(UiAmount(model.(node).label, node));
	out.currency = "";
	if (CheckAttribute(model, node + ".context.currency"))
		if (model.(node).context.currency == "doubloons") out.currency = "trade.doubloons";
	return true;
}

// The hero sections and the buttons that open them, by the window's names: each a list of candidates, each name
// also with the suffix "_2" (Caribbean Legend's section buttons; its abilities are the hero's section, its economics
// the trade book's, its inventory the items').
void TouchLegLib_SectionNodes(aref out)
{
	object nodes = {hero = "I_CHARACTER I_ABILITIES", ship = "I_SHIP", journal = "I_QUESTBOOK",
	                tradebook = "I_TRADEBOOK I_ECONOMICS", nations = "I_NATIONS", items = "I_ITEMS I_INVENTORY"};
	CopyAttributes(out, &nodes);
}

// The button of the window that opens `section`, "" when the window has none.
string TouchLegLib_SectionNode(aref model, string section)
{
	object nodes;
	TouchLegLib_SectionNodes(&nodes);
	if (!CheckAttribute(&nodes, section)) UiError("no hero section " + section);
	object names;
	TouchLib_Words(nodes.(section), &names);
	for (int k = 0; k < GetAttributesNum(&names); k++)
	{
		aref name = GetAttributeN(&names, k);
		string node = name.text;
		if (CheckAttribute(model, node)) return node;
		if (CheckAttribute(model, node + "_2")) return node + "_2";
	}
	return "";
}

// The hero sections the window has a button of: out.sections.<section> (the contracts' `sections`).
void TouchLegLib_Sections(aref model, aref out)
{
	object nodes;
	TouchLegLib_SectionNodes(&nodes);
	aref sections;
	makearef(sections, out.sections);
	for (int k = 0; k < GetAttributesNum(&nodes); k++)
	{
		string section = GetAttributeName(GetAttributeN(&nodes, k));
		if (TouchLegLib_SectionNode(model, section) != "") sections.(section) = true;
	}
}

void TouchLegLib_Section(aref model, string section)
{
	string node = TouchLegLib_SectionNode(model, section);
	bool can = false;
	if (node != "") can = UiOffers(node, "press");
	if (!can) UiError("the section " + section + " cannot be opened here (" + node + ")");
	UiSend(node, "press", "");
}

// The first line of a text, "" where it is empty.
string TouchLegLib_FirstLine(string text)
{
	int end = findSubStr(text, TouchLib_Newline(), 0);
	if (end < 0) return TouchLib_Trim(text);
	return TouchLib_Trim(TouchLib_Cut(text, 0, end));
}

// A description of the game's text files as a sheet shows it: a line of only "~" (their paragraph mark) empty, one
// empty line where they leave several, none before or after it.
string TouchLegLib_StockText(string text)
{
	string newline = TouchLib_Newline();
	text = UiUnpad(text);
	string out = "";
	string held = "";
	string line;
	int from = 0;
	while (from <= strlen(text))
	{
		int end = findSubStr(text, newline, from);
		if (end < 0) end = strlen(text);
		line = TouchLib_Cut(text, from, end);
		from = end + 1;
		if (UiOneLine(line) == "~" || UiOneLine(line) == "")
		{
			if (out != "") held = newline + newline;
			continue;
		}
		out += held + line;
		held = newline;
	}
	return out;
}

// A crew as the game's windows draw it (SetCrewExpTable): the rows Sailors, Cannoners, Soldiers of `table` with their
// caption and word, the crew's figure of each where the game words it (a crew without men has none: an empty bar),
// the morale with its word after the colon of `moraleText`. out.{groups.g<k>.{key (the game's row, "" none), label,
// value, word}, morale, moraleWord}.
void TouchLegLib_Crew(aref model, string table, string moraleText, ref crew, aref out)
{
	aref groups;
	makearef(groups, out.groups);
	string group;
	// Caribbean Legend's table (XI_UpdateCrewTable): an experience row and a morale row, the figures in its userdata.
	if (CheckAttribute(&GameInterface, table + ".userdata.exp"))
	{
		if (TouchLib_Count(model, table + ".rows") != 2) UiError("the game's " + table + " is not its experience and morale");
		aref exp = TouchLib_Item(model, table + ".rows", 0);
		aref one = TouchLib_Add(groups, "g");
		one.label = TouchLib_Trim(TouchLegLib_Cell(exp, 0));
		one.key = "";
		one.value = sti(GameInterface.(table).userdata.exp);
		one.word = TouchLib_Trim(TouchLegLib_Cell(exp, 1));
		aref morale = TouchLib_Item(model, table + ".rows", 1);
		out.morale = sti(GameInterface.(table).userdata.morale);
		out.moraleWord = TouchLib_Trim(TouchLegLib_Cell(morale, 1));
		return;
	}
	for (int k = 0; k < TouchLib_Count(model, table + ".rows"); k++)
	{
		aref row = TouchLib_Item(model, table + ".rows", k);
		group = row.id;
		object figure = {key = group, label = TouchLib_Trim(TouchLegLib_Cell(row, 1)), value = 0,
		                 word = TouchLib_Trim(TouchLegLib_Cell(row, 2))};
		if (figure.word != "") figure.value = sti(crew.Ship.Crew.Exp.(group));
		aref at = TouchLib_Add(groups, "g");
		CopyAttributes(at, &figure);
	}
	out.morale = sti(crew.Ship.Crew.Morale);
	out.moraleWord = TouchLib_AfterColon(UiOneLine(TouchLegLib_Label(model, moraleText)));
}

// The least and the most men of a captain's ship as the game's windows name them (outside them it paints the crew red).
void TouchLegLib_CrewLimits(ref captain, aref out)
{
	out.least = GetMinCrewQuantity(captain);
	out.most = GetOptCrewQuantity(captain);
	out.holds = GetMaxCrewQuantity(captain);
}

// A ship's lines of its window as out.notes.n<k>.{of, text}, by what each is of: its upkeep and how long its supplies
// last.
string TouchLegLib_NoteNodes[4] = {"MONEY_SHIP", "FOOD_SHIP", "RUM_SHIP", "MEDICAMENT_SHIP"};
string TouchLegLib_NoteOf[4] = {"money", "food", "rum", "medicine"};

void TouchLegLib_Notes(aref model, aref out)
{
	aref notes;
	makearef(notes, out.notes);
	for (int i, string node: TouchLegLib_NoteNodes)
	{
		string note = UiOneLine(TouchLegLib_Label(model, node));
		if (note == "") continue;
		aref at = TouchLib_Add(notes, "n");
		at.of = TouchLegLib_NoteOf[i];
		at.text = note;
	}
}

// The character whose ship the game's ships' scroll `node` shows now (FillScrollImageWithCompanionShips keeps the
// companion of each picture beside it).
ref TouchLegLib_ScrollCaptain(string node)
{
	string pic = "pic" + (sti(GameInterface.(node).current) + 1);
	if (!CheckAttribute(&GameInterface, node + "." + pic + ".companionIndex"))
		UiError("the game's scroll " + node + " has no captain for its " + pic);
	return &Characters[sti(GameInterface.(node).(pic).companionIndex)];
}

// Our flag icon of a nation the game names (its NATIONS picture, GetNationNameByType), "" for a name it has none of.
string TouchLegLib_Flag(string nation)
{
	if (nation == "England") return "nation-england";
	if (nation == "France") return "nation-france";
	if (nation == "Spain") return "nation-spain";
	if (nation == "Holland") return "nation-holland";
	if (nation == "Pirate") return "nation-pirates";
	return "";
}

// The flag icon of a picture of the game's NATIONS group, "" for another picture.
string TouchLegLib_FlagOf(aref image)
{
	if (image.kind != "atlas" || image.group != "NATIONS") return "";
	return TouchLegLib_Flag(image.image);
}

// The character a row of the game's portrait list `node` (CHARACTERS_SCROLL, PASSENGERSLIST) shows: its pic<n>
// .character, the game's identity of the person; a row without one is the game's list out of step with the window.
int TouchLegLib_ListCharacter(string node, aref row)
{
	string pic = "pic" + (sti(row.index) + 1);
	if (!CheckAttribute(&GameInterface, node + "." + pic + ".character"))
		UiError("the list " + node + " has no person of its slot " + row.index);
	return sti(GameInterface.(node).(pic).character);
}

// The people of the hero screens' character list CHARACTERS_SCROLL (FillCharactersScroll): the captain, the officers
// on their posts, companions, passengers and prisoners, each once in the list's order with the captions of the slots
// they fill (an officer may hold several posts), as out.people.p<k>.{key (the character's index), character, label,
// meta, image, row (the index of their first slot)}. Returns k of the person whose slot the list has selected, -1 none.
int TouchLegLib_People(aref model, aref out)
{
	aref people;
	makearef(people, out.people);
	int listed = -1;
	for (int n = 0; n < TouchLib_Count(model, "CHARACTERS_SCROLL.rows"); n++)
	{
		aref row = TouchLib_Item(model, "CHARACTERS_SCROLL.rows", n);
		int slot = sti(row.index);
		string pic = "pic" + (slot + 1);
		int character = TouchLegLib_ListCharacter("CHARACTERS_SCROLL", row);
		// The list writes "0" for a free post; the captain's slot is the first.
		if (slot > 0 && character == 0) continue;
		string caption = "";
		if (CheckAttribute(&GameInterface, "CHARACTERS_SCROLL." + pic + ".str1"))
			caption = GameInterface.CHARACTERS_SCROLL.(pic).str1;
		if (TouchLib_StartsWith(caption, "#")) caption = TouchLib_Cut(caption, 1, strlen(caption));
		int k = 0;
		while (k < GetAttributesNum(people))
		{
			aref known = GetAttributeN(people, k);
			if (sti(known.character) == character) break;
			k++;
		}
		aref person;
		if (k == GetAttributesNum(people))
		{
			person = TouchLib_Add(people, "p");
			TouchLegLib_Person(person, character, caption, slot);
		}
		else
		{
			person = GetAttributeN(people, k);
			if (caption != "") person.meta = person.meta + " · " + caption;
		}
		if (row.value == "1") listed = k;
	}
	return listed;
}

// One of the people: `slot` is the place in the character list that shows them.
void TouchLegLib_Person(aref person, int character, string caption, int slot)
{
	ref chr = GetCharacter(character);
	person.key = "" + character;
	person.character = character;
	person.label = GetFullName(chr);
	person.meta = caption;
	person.row = slot;
	TouchLegLib_Face(chr, person);
}

// The person's portrait as out.image ("" none).
void TouchLegLib_Face(ref chr, aref out)
{
	out.image = "";
	if (!CheckAttribute(chr, "FaceId")) return;
	out.image.kind = "portrait";
	out.image.image = chr.FaceId;
}

// Person k of TouchLegLib_People chosen in the character list: their first slot selected.
void TouchLegLib_PickPerson(aref model, aref people, int k)
{
	aref person = TouchLib_Item(people, "people", k);
	string node = "CHARACTERS_SCROLL";
	for (int n = 0; n < TouchLib_Count(model, node + ".rows"); n++)
	{
		aref row = TouchLib_Item(model, node + ".rows", n);
		if (sti(row.index) == sti(person.row))
		{
			if (!CheckAttribute(row, "offers.select")) UiError("the character list does not offer the slot " + row.index);
			TouchLegLib_Act(model, node, n, "select");
			return;
		}
	}
	UiError("the character list has no slot " + person.row);
}

// A captain's ship skills as the game's mini table shows them (interface_utils.c SetSPECIALMiniTable: row tr5 the
// skills' pictures "<Skill> skill icon", row tr6 their values, coloured where a skill is raised or lowered) as
// out.s<k>.{key (the game's skill, "Sailing"), value, tone ("ok", "danger", "")}; none without the table.
void TouchLegLib_ShipSkills(aref model, string table, aref out)
{
	if (!CheckAttribute(model, table + ".rows")) return;
	if (!CheckAttribute(model, table + ".rows.r4") || !CheckAttribute(model, table + ".rows.r5"))
		UiError("the captain's skill table " + table + " has no ship skill rows (tr5 pictures, tr6 values)");
	aref pictures;
	makearef(pictures, model.(table).rows.r4.cells);
	aref values;
	makearef(values, model.(table).rows.r5.cells);
	string suffix = " skill icon";
	for (int k = 0; k < GetAttributesNum(pictures); k++)
	{
		aref cell = GetAttributeN(pictures, k);
		string column = GetAttributeName(cell);
		// Caribbean Legend's tables have a column more than the game has ship skills
		if (!CheckAttribute(cell, "images.i0.image")) { if (CheckAttribute(values, column)) { if (values.(column).text == "") continue; } }
		if (!CheckAttribute(cell, "images.i0.image") || !CheckAttribute(values, column))
			UiError("the captain's skill table " + table + " names no skill in its column " + column);
		string skill = cell.images.i0.image;
		int at = findSubStr(skill, suffix, 0);
		if (at > 0) skill = TouchLib_Cut(skill, 0, at);
		object figure = {key = skill, label = XI_ConvertString(skill), icon = TouchAdpSkillIcon_Of(skill),
		                 value = values.(column).text, tone = ""};
		if (CheckAttribute(values, column + ".color"))
		{
			if (values.(column).color == "c4ffc4") figure.tone = "ok";
			if (values.(column).color == "ffc4c4") figure.tone = "danger";
		}
		aref to = TouchLib_Add(out, "s");
		CopyAttributes(to, &figure);
	}
}

// The {label, value} rows f<k> of a table of the game whose column `label` is the label and the next the value; a row
// without a label is left out.
void TouchLegLib_Facts(aref model, string table, int label, aref out)
{
	for (int k = 0; k < TouchLib_Count(model, table + ".rows"); k++)
	{
		aref row = TouchLib_Item(model, table + ".rows", k);
		string text = TouchLegLib_Cell(row, label);
		if (text == "") continue;
		aref at = TouchLib_Add(out, "f");
		at.label = text;
		at.value = TouchLegLib_Cell(row, label + 1);
	}
}

// The game's captain choice (OFFICERS_WINDOW of the shipyard and the ship exchange) as TouchLib_Captains takes it:
// the passengers of PASSENGERSLIST, the chosen one's name, his facts and ship skills as SetOfficersSkills shows them
// (cleared while nobody is chosen), the game's «Назначить» (absent without ACCEPT_ADD_OFFICER).
void TouchLegLib_Officers(aref model, aref out)
{
	object nodes = {title = "OFFICERS_WINDOW_CAPTION", facts = "TABLE_SMALLOTHER", skills = "TABLE_SMALLSKILL", accept = "ACCEPT_ADD_OFFICER"};
	TouchLegLib_OfficersOf(model, &nodes, out);
}

// The same choice in a window whose nodes have other names: nodes.{title, facts, skills, accept}.
void TouchLegLib_OfficersOf(aref model, aref nodes, aref out)
{
	out.title = TouchLib_Trim(UiOneLine(TouchLegLib_Label(model, nodes.title)));
	out.name = TouchLib_Trim(UiOneLine(TouchLegLib_Label(model, "OFFICER_NAME")));
	aref candidates;
	makearef(candidates, out.candidates);
	for (int k = 0; k < TouchLib_Count(model, "PASSENGERSLIST.rows"); k++)
	{
		aref row = TouchLib_Item(model, "PASSENGERSLIST.rows", k);
		object person = {key = "" + TouchLegLib_ListCharacter("PASSENGERSLIST", row), label = row.label,
		                 selected = row.value == "1", can = CheckAttribute(row, "offers.select"), reason = row.reason};
		aref at = TouchLib_Add(candidates, "c");
		CopyAttributes(at, &person);
		aref image;
		makearef(image, at.image);
		if (!TouchLegLib_Image(row, image)) DeleteAttribute(at, "image");
	}
	if (out.name != "")
	{
		aref facts;
		makearef(facts, out.facts);
		TouchLegLib_Facts(model, nodes.facts, 1, facts);
		aref skills;
		makearef(skills, out.skills);
		TouchLegLib_ShipSkills(model, nodes.skills, skills);
	}
	if (!CheckAttribute(model, nodes.accept)) return;
	aref appoint;
	makearef(appoint, out.appoint);
	TouchLegLib_Button(model, nodes.accept, appoint);
}

// A slider's position as 0..100 of its range.
int TouchLegLib_SliderPercent(aref slider)
{
	int low = sti(slider.min);
	int span = sti(slider.max) - low;
	if (span < 1) span = 1;
	int percent = makeint(100.0 * (UiAmount(slider.value, "the slider's position") - low) / span + 0.5);
	if (percent < 0) return 0;
	if (percent > 100) return 100;
	return percent;
}

// The slider's position at `percent` of its range, on its steps.
string TouchLegLib_SliderPosition(aref slider, int percent)
{
	int low = sti(slider.min);
	int high = sti(slider.max);
	int step = sti(slider.step);
	if (step < 1) step = 1;
	float wanted = (high - low) * percent / 100.0;
	int position = low + makeint(wanted / step + 0.5) * step;
	if (position > high) position = high;
	if (position < low) position = low;
	return "" + position;
}

// An option of the window as the settings contract has it (contracts/settings.c): the slider or switch `node` into
// `at` {kind (slider | toggle | segment: a switch of several rows), value, on, options, selected, can, reason}; the
// game's caption as at.label when it has none yet.
void TouchLegLib_Option(aref model, string node, aref at)
{
	if (model.(node).type == "slider")
	{
		aref widget;
		makearef(widget, model.(node));
		at.kind = "slider";
		at.value = TouchLegLib_SliderPercent(widget);
		at.can = UiOffers(node, "set");
		at.reason = widget.reason;
		return;
	}
	int count = TouchLib_Count(model, node + ".rows");
	if (count == 0) UiError("settings: the switch " + node + " has no rows");
	aref first = TouchLib_Item(model, node + ".rows", 0);
	at.reason = first.reason;
	if (count == 1)
	{
		at.kind = "toggle";
		if (at.label == "") at.label = first.label;
		at.on = first.value == "1";
		at.can = CheckAttribute(first, "offers.toggle");
		return;
	}
	at.kind = "segment";
	at.selected = 0;
	at.can = false;
	for (int k = 0; k < count; k++)
	{
		aref option = TouchLib_Item(model, node + ".rows", k);
		at.options.("o" + k) = option.label;
		if (option.value == "1") at.selected = k;
		if (CheckAttribute(option, "offers.toggle")) at.can = true;
	}
}

// The switch `node` turned on or off (its one row), or its row k chosen; nothing when the game offers no toggle.
void TouchLegLib_OptionToggle(aref ui, string node, int k, bool on)
{
	if (!CheckAttribute(ui, "model." + node + ".rows.r" + k + ".offers.toggle")) return;
	object action = {node = node, verb = "toggle", value = "0", row = k};
	if (on) action.value = "1";
	UiSendTo(&action);
}

// The slider `node` let go at `percent` of its range.
void TouchLegLib_OptionSlide(aref model, string node, int percent)
{
	if (!CheckAttribute(model, node)) UiError("settings: no slider " + node);
	aref slider;
	makearef(slider, model.(node));
	UiSend(node, "set", TouchLegLib_SliderPosition(slider, percent));
}

// The identity of a row of the engine's record lists (ANDROID_SAVE_LIST, ANDROID_RECORDS): its profile and file, as two
// profiles can name a record alike.
string TouchLegLib_RecordKey(aref row)
{
	if (!CheckAttribute(row, "context.profile")) UiError("records: the engine's row " + row.label + " has no profile");
	return row.context.profile + "/" + row.label;
}

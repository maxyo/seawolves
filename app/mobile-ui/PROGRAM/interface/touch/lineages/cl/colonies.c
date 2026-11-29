// SPDX-License-Identifier: GPL-3.0-only
// Caribbean Legend's colonies book (its interface tradebook). Implements contracts/colonies.c. TABLE_COLONIES: the
// colonies, two to a row (a cell is chosen); TABLE_COLONIES_PROXY: their flags, two of its rows to a colony row; the
// colony shown: COLONY_NAME, COLONY_FOUND_AT_TEXT, COLONY_TABLE; its pages TABBTN_<n>: DESCRIPTION_TEXT; the
// enterprise BUSINESS_* (its workshops' tabs BUSINESS_WORKSHOP_TAB_<n>, the shift and the raw source stepped by their
// arrows); TABLE_SHIP_PLACE; TABLE_DEBIT and TABLE_CREDIT. A page with nothing on it says NULL_STATE_TEXT.

// The flag of the colony in column `column` (1, 2) of the colony row `index`: the proxy's nation picture of it
// (TRD_FillProxyCell: its first row, the second cell of each half of four).
string TouchClColonies_Flag(aref model, int index, int column)
{
	int proxyRow = index * 2;
	string cell = "c1";
	if (column == 2) cell = "c5";
	for (int k = 0; k < TouchLib_Count(model, "TABLE_COLONIES_PROXY.rows"); k++)
	{
		aref row = TouchLib_Item(model, "TABLE_COLONIES_PROXY.rows", k);
		if (sti(row.index) != proxyRow) continue;
		if (!CheckAttribute(row, "cells." + cell + ".images.i0")) return "";
		aref image;
		makearef(image, row.cells.(cell).images.i0);
		if (image.kind != "atlas" || image.group != "message_icons") return "";
		return TouchLegLib_Flag(image.image);
	}
	return "";
}

void TouchClColonies_List(aref model, aref out)
{
	aref colonies;
	makearef(colonies, out.colonies);
	for (int k = 0; k < TouchLib_Count(model, "TABLE_COLONIES.rows"); k++)
	{
		aref row = TouchLib_Item(model, "TABLE_COLONIES.rows", k);
		string shown = "";
		if (row.value == "1" && CheckAttribute(row, "context.column")) shown = row.context.column;
		for (int column = 1; column <= 2; column++)
		{
			string label = TouchLegLib_Cell(row, column - 1);
			if (label == "") continue;
			aref colony = TouchLib_Add(colonies, "c");
			colony.key = row.index + ":" + column;
			colony.row = k;
			colony.column = column;
			colony.label = label;
			colony.flag = TouchClColonies_Flag(model, sti(row.index), column);
			colony.shown = shown == ("" + column);
		}
	}
}

// The texts of the nodes `nodes` (names between spaces) the window shows, one line each, as {text} l<k> of `out`.
void TouchClColonies_Lines(aref model, string nodes, aref out)
{
	object names;
	TouchLib_Words(nodes, &names);
	for (int k = 0; k < GetAttributesNum(&names); k++)
	{
		aref name = GetAttributeN(&names, k);
		string text = TouchLib_Trim(TouchLegLib_Text(model, name.text));
		if (text == "") continue;
		aref line = TouchLib_Add(out, "l");
		line.text = text;
	}
}

// A stepper of the enterprise: <node>_TITLE its label, <node>_TEXT its value, <node>_LEFT / _RIGHT its arrows.
void TouchClColonies_Step(aref model, string key, string node, aref steps)
{
	if (!CheckAttribute(model, node + "_TEXT")) return;
	aref step = TouchLib_Add(steps, "s");
	step.key = key;
	step.label = TouchLib_Trim(TouchLegLib_Label(model, node + "_TITLE"));
	step.value = TouchLib_Trim(TouchLegLib_Label(model, node + "_TEXT"));
	step.left = CheckAttribute(model, node + "_LEFT") && UiOffers(node + "_LEFT", "press");
	step.right = CheckAttribute(model, node + "_RIGHT") && UiOffers(node + "_RIGHT", "press");
}

// A table of the window as a list: its headers and its rows' cells.
void TouchClColonies_Table(aref model, string table, aref lists)
{
	if (!CheckAttribute(model, table)) return;
	aref list = TouchLib_Add(lists, "l");
	aref columns, rows, headers;
	makearef(columns, list.columns);
	makearef(rows, list.rows);
	int count = 0;
	if (CheckAttribute(model, table + ".headers"))
	{
		makearef(headers, model.(table).headers);
		count = GetAttributesNum(headers);
	}
	int n, k;
	for (n = 0; n < count; n++)
	{
		aref column = TouchLib_Add(columns, "c");
		column.label = headers.("c" + n);
	}
	// A table without a header row: its columns as its first row has them, unnamed.
	if (count == 0 && TouchLib_Count(model, table + ".rows") > 0)
	{
		aref first = TouchLib_Item(model, table + ".rows", 0);
		count = TouchLib_Count(first, "cells");
		for (n = 0; n < count; n++)
		{
			column = TouchLib_Add(columns, "c");
			column.label = "";
		}
	}
	for (k = 0; k < TouchLib_Count(model, table + ".rows"); k++)
	{
		aref row = TouchLib_Item(model, table + ".rows", k);
		aref at = TouchLib_Add(rows, "r");
		at.key = row.id;
		for (n = 0; n < count; n++) at.cells.("c" + n) = TouchLegLib_Cell(row, n);
	}
}

void TouchAdpColonies_State(aref ui, aref out)
{
	aref model = TouchLegLib_Model(ui);
	out.title = TouchLib_Trim(UiOneLine(TouchLegLib_Title(model)));
	TouchLegLib_Sections(model, out);
	out.empty = TouchLib_Trim(TouchLegLib_Text(model, "INTERFACE_NULL_STATE_TEXT"));
	out.counter = TouchLib_Trim(TouchLegLib_Label(model, "COLONIES_COUNTER"));
	TouchClColonies_List(model, out);
	out.colony.label = TouchLib_Trim(TouchLegLib_Label(model, "COLONY_NAME"));
	out.colony.sub = TouchLib_Trim(TouchLegLib_Label(model, "COLONY_FOUND_AT_TEXT"));
	aref facts;
	makearef(facts, out.colony.facts);
	TouchLegLib_Facts(model, "COLONY_TABLE", 0, facts);
	aref pages;
	makearef(pages, out.pages);
	TouchClLib_Pages(model, "TABBTN_", pages);
	aref page;
	makearef(page, out.page);
	page.notice = TouchLib_Trim(TouchLegLib_Text(model, "NULL_STATE_TEXT"));
	page.text = TouchLib_Trim(TouchLegLib_Text(model, "DESCRIPTION_TEXT"));
	aref lines;
	makearef(lines, page.lines);
	TouchClColonies_Lines(model, "BUSINESS_NAME_TEXT BUSINESS_FOUND_AT_TEXT BUSINESS_COUNTER", lines);
	makearef(facts, page.facts);
	TouchLegLib_Facts(model, "BUSINESS_TABLE", 0, facts);
	TouchLegLib_Facts(model, "BUSINESS_WORKSHOP_TABLE", 0, facts);
	aref parts;
	makearef(parts, page.parts);
	TouchClLib_Pages(model, "BUSINESS_WORKSHOP_TAB_", parts);
	aref steps;
	makearef(steps, page.steps);
	TouchClColonies_Step(model, "shift", "BUSINESS_SHIFT", steps);
	TouchClColonies_Step(model, "source", "BUSINESS_SOURCE", steps);
	aref lists;
	makearef(lists, page.lists);
	TouchClColonies_Table(model, "TABLE_SHIP_PLACE", lists);
	TouchClColonies_Table(model, "TABLE_DEBIT", lists);
	TouchClColonies_Table(model, "TABLE_CREDIT", lists);
}

void TouchAdpColonies_Choose(aref ui, int colony)
{
	object state;
	TouchClColonies_List(TouchLegLib_Model(ui), &state);
	if (colony < 0 || colony >= TouchLib_Count(&state, "colonies")) UiError("colonies: no colony " + colony);
	aref at = TouchLib_Item(&state, "colonies", colony);
	aref row = TouchLib_Item(TouchLegLib_Model(ui), "TABLE_COLONIES.rows", sti(at.row));
	object action = {node = "TABLE_COLONIES", row = row.index, verb = "cell", value = at.column};
	UiSendTo(&action);
}

// The tab k of the tabs <prefix><n>, pressed.
void TouchClColonies_Press(aref ui, string prefix, int k)
{
	object pages;
	if (k < 0 || k >= TouchClLib_Pages(TouchLegLib_Model(ui), prefix, &pages)) UiError("colonies: no tab " + prefix + k);
	string node = pages.options.("o" + k).node;
	if (!UiOffers(node, "press")) UiError("colonies: the game does not offer " + node);
	UiSend(node, "press", "");
}

void TouchAdpColonies_Page(aref ui, int page)
{
	TouchClColonies_Press(ui, "TABBTN_", page);
}

void TouchAdpColonies_Part(aref ui, int part)
{
	TouchClColonies_Press(ui, "BUSINESS_WORKSHOP_TAB_", part);
}

void TouchAdpColonies_Step(aref ui, string step, bool right)
{
	string node = "";
	if (step == "shift") node = "BUSINESS_SHIFT";
	if (step == "source") node = "BUSINESS_SOURCE";
	if (node == "") UiError("colonies: no step " + step);
	if (right) node += "_RIGHT"; else node += "_LEFT";
	if (!UiOffers(node, "press")) UiError("colonies: the game does not offer " + node);
	UiSend(node, "press", "");
}

void TouchAdpColonies_Section(aref ui, string section)
{
	TouchLegLib_Section(TouchLegLib_Model(ui), section);
}

void TouchAdpColonies_Leave(aref ui)
{
	UiBack(TouchLegLib_Exit(TouchLegLib_Model(ui), "EB EXIT_BTN"));
}

// SPDX-License-Identifier: GPL-3.0-only
// The reading windows of this lineage: a caption, INFO_TEXT… lines, an info picture, B_OK (or B_OK2) and B_CANCEL
// (map, DirSailEnc, LeaveBattle, salary; a lesson, a message), the news notices with their flags (ColonyInfo,
// NationLegend) and the interlude's picture and line (boal_frame). The binding's data names the nodes: title, amount
// (the line that is the window's sum; signed: an account, with its sign), purse (the line of our money), pays (the window asks for money
// and does not write how much we have), picture with its ornament (the window's own frame texture, no picture of the
// moment), flags {n<k>: node}, relation, check (a switch beside the answers), and for a window of its own layout lines
// (its text nodes in order, in place of INFO_TEXT…), facts {node,
// label: the label's column, the value the next; columns of a table of several sides are named in order, "0 2"}, answers (its other answer buttons in order), main (the one of them that
// is the way on) and turn {back, next}
// (its ‹ › switch), roll (the node of a roll of names under their headings), accept (its accepting button, in place of B_OK / B_OK2). Implements contracts/reading.c.

// The flags' nations, and between two of them the game's relation picture (NationLegend.c GetRelationName): Enemy is
// war, Friend an alliance, Neutral peace.
void TouchLegReading_Flags(aref model, aref data, aref out)
{
	out.relation = "";
	aref flags;
	makearef(flags, out.flags);
	if (!CheckAttribute(data, "flags")) return;
	aref nodes;
	makearef(nodes, data.flags);
	object image;
	for (int k = 0; k < GetAttributesNum(nodes); k++)
	{
		DeleteAttribute(&image, "");
		if (TouchLegLib_NodeImage(model, GetAttributeValue(GetAttributeN(nodes, k)), &image))
		{
			string icon = TouchLegLib_FlagOf(&image);
			if (icon != "")
			{
				aref flag = TouchLib_Add(flags, "f");
				flag.icon = icon;
			}
		}
	}
	if (GetAttributesNum(flags) != 2) return;
	DeleteAttribute(&image, "");
	if (!TouchLegLib_NodeImage(model, data.relation, &image))
		UiError("reading: two nations and no relation picture " + data.relation);
	object relations = {Enemy = "war", Friend = "alliance", Neutral = "peace"};
	string named = image.image;
	if (named == "" || !CheckAttribute(&relations, named))
		UiError("reading: the relation picture " + data.relation + " shows '" + named + "'");
	out.relation = relations.(named);
}

// The window's answer that accepts (a window shows one of its two OK buttons at a time; the binding's accept names the
// button of a window that has its own).
string TouchLegReading_Accept(aref model, aref data)
{
	if (CheckAttribute(data, "accept")) return TouchLegLib_Exit(model, data.accept);
	return TouchLegLib_Exit(model, "B_OK B_OK2");
}

// A roll of names: the game draws each heading in a colour of its own, the names under it in the node's.
void TouchLegReading_Roll(aref model, string node, aref out)
{
	if (!CheckAttribute(model, node + ".rows")) return;
	aref rows, group;
	makearef(rows, model.(node).rows);
	for (int k = 0; k < GetAttributesNum(rows); k++)
	{
		aref row = GetAttributeN(rows, k);
		string text = TouchLib_Trim(row.label);
		if (text == "") continue;
		bool head = CheckAttribute(row, "context.coloured");
		if (head || GetAttributesNum(out) == 0)
		{
			group = TouchLib_Add(out, "g");
			group.head = "";
			group.names = "";
		}
		if (head) { group.head = text; continue; }
		string slot = "n" + TouchLib_Count(group, "names");
		group.names.(slot) = text;
	}
}

void TouchAdpReading_State(aref ui, aref out)
{
	aref model = TouchLegLib_Model(ui);
	aref data;
	makearef(data, ui.data);
	out.title = TouchLib_Trim(TouchLegLib_Label(model, data.title));
	// the sum with its sign: a window that writes only what is to be paid writes it without one
	object sum;
	out.amount = "";
	string amount = TouchLib_Trim(TouchLegLib_Label(model, data.amount));
	if (TouchLib_Figure(amount, &sum)) amount = sum.value;
	if (amount != "" && amount != "0")
	{
		out.amount = amount;
		if (!CheckAttribute(data, "signed")) out.amount = "-" + amount;
	}
	out.purse = "";
	if (CheckAttribute(data, "purse")) out.purse = TouchLib_FigureOf(TouchLegLib_Label(model, data.purse));
	if (CheckAttribute(data, "pays")) // a window that asks for money and does not write how much there is
	{
		ref hero = GetMainCharacter();
		out.purse = hero.Money;
	}
	aref lines;
	makearef(lines, out.lines);
	aref parts;
	makearef(parts, out.parts);
	int k;
	out.paragraphs = CheckAttribute(data, "lines");
	if (CheckAttribute(data, "lines"))
	{
		// The window's texts named in its order by the binding.
		object named;
		TouchLib_Words(data.lines, &named);
		for (k = 0; k < GetAttributesNum(&named); k++)
		{
			aref word = GetAttributeN(&named, k);
			TouchLegLib_Lines(model, word.text, lines, "l");
			TouchLegLib_Parts(model, word.text, parts);
		}
	}
	else
	{
		for (k = 0; k < GetAttributesNum(model); k++)
		{
			aref node = GetAttributeN(model, k);
			string name = GetAttributeName(node);
			if (!TouchLib_StartsWith(name, "INFO_TEXT") || name == data.amount) continue;
			TouchLegLib_Lines(model, name, lines, "l");
			TouchLegLib_Parts(model, name, parts);
		}
	}
	aref roll;
	makearef(roll, out.roll);
	if (CheckAttribute(data, "roll")) TouchLegReading_Roll(model, data.roll, roll);
	aref facts;
	makearef(facts, out.facts);
	if (CheckAttribute(data, "facts"))
	{
		// A table of two sides (the salary's incomes, then its expenses) names the label's column of each.
		object sides;
		TouchLib_Words(data.facts.label, &sides);
		for (k = 0; k < GetAttributesNum(&sides); k++)
			TouchLegLib_Facts(model, data.facts.node, sti(GetAttributeN(&sides, k).text), facts);
	}
	object picture;
	if (TouchLegLib_NodeImage(model, data.picture, &picture))
	{
		if (picture.image != data.ornament)
		{
			aref shown;
			makearef(shown, out.picture);
			CopyAttributes(shown, &picture);
		}
	}
	TouchLegReading_Flags(model, data, out);
	aref answer;
	string accept = TouchLegReading_Accept(model, data);
	if (accept != "")
	{
		makearef(answer, out.accept);
		TouchLegLib_Button(model, accept, answer);
	}
	if (CheckAttribute(data, "check") && CheckAttribute(model, data.check))
	{
		makearef(answer, out.check);
		answer.label = "";
		TouchLegLib_Option(model, data.check, answer);
	}
	if (CheckAttribute(data, "answers"))
	{
		object answers;
		TouchLib_Words(data.answers, &answers);
		aref others;
		makearef(others, out.answers);
		for (k = 0; k < GetAttributesNum(&answers); k++)
		{
			aref button = GetAttributeN(&answers, k);
			if (!CheckAttribute(model, button.text)) continue; // the game shows only the answers it has
			aref other = TouchLib_Add(others, "a");
			TouchLegLib_Button(model, button.text, other);
			other.label = TouchLib_Trim(UiOneLine(other.label));
			other.node = button.text;
			other.main = CheckAttribute(data, "main") && data.main == button.text;
		}
	}
	if (CheckAttribute(data, "turn"))
	{
		out.turn.back = UiOffers(data.turn.back, "press");
		out.turn.next = UiOffers(data.turn.next, "press");
	}
	// A cancel without a caption is no answer of the window.
	if (TouchLegLib_Label(model, "B_CANCEL") != "")
	{
		makearef(answer, out.decline);
		TouchLegLib_Button(model, "B_CANCEL", answer);
	}
}

void TouchAdpReading_Accept(aref ui)
{
	aref data;
	makearef(data, ui.data);
	UiSend(TouchLegReading_Accept(TouchLegLib_Model(ui), data), "press", "");
}

void TouchAdpReading_Check(aref ui, bool on)
{
	TouchLegLib_OptionToggle(ui, ui.data.check, 0, on);
}

void TouchAdpReading_Answer(aref ui, string key)
{
	object state;
	TouchAdpReading_State(ui, &state);
	if (!CheckAttribute(&state, "answers." + key)) UiError("reading: the window has no answer " + key);
	if (sti(state.answers.(key).can)) UiSend(state.answers.(key).node, "press", "");
}

void TouchAdpReading_Turn(aref ui, int step)
{
	if (!CheckAttribute(ui, "data.turn")) UiError("reading: the window has no switch");
	string node = ui.data.turn.next;
	if (step < 0) node = ui.data.turn.back;
	if (UiOffers(node, "press")) UiSend(node, "press", "");
}

void TouchAdpReading_Decline(aref ui)
{
	UiSend("B_CANCEL", "press", "");
}

void TouchAdpReading_Leave(aref ui)
{
	UiBack("");
}

// SPDX-License-Identifier: GPL-3.0-only
// The reading windows over the running game: a card with the game's answers (and its figures and ‹ › switch), a notice of news under its flags, the
// interlude's line over its picture, a page of long text with its switch and answers, or nothing for a window the game
// closes at once; and the roll of the game's makers. The look of each capability: mode ("card", "notice", "frame",
// "page", "roll", "none"), icon, accept (the
// variant of the way on, a card's one plate: "danger" where it cannot be undone), the string keys acceptLabel and
// declineLabel (the game's captions where ""), acceptRefused and declineRefused (said of an answer the game does not
// offer without saying why, "" nothing), aside (a tap beside the card declines) and title (a notice's when the game
// gives none).

#event_handler("UiBuild", "TouchReading_Build");
#event_handler("UiTap", "TouchReading_Tap");

object TouchReading;

string TouchReading_Joined(aref game, string separator)
{
	string text = "";
	aref lines;
	makearef(lines, game.lines);
	for (int k = 0; k < GetAttributesNum(lines); k++)
	{
		aref line = GetAttributeN(lines, k);
		if (k > 0) text += separator;
		text += line.text;
	}
	return text;
}

string TouchReading_Key(aref look, string field)
{
	if (look.(field) == "") return "";
	return UiText(look.(field));
}

// An answer of the game as a button; `label` and `refused` are the look's keys of its caption and of why it is off.
void TouchReading_Button(aref actions, aref answer, string id, string variant, string label, string refused)
{
	aref at = TouchLib_Button(actions, id, answer.label, variant, answer);
	if (label != "") at.label = label;
	if (!sti(answer.can) && answer.reason == "") at.reason = refused;
}

// The window's sum is said on the answer that pays it, the last of `actions`, not in the text.
void TouchReading_Sum(aref actions, string amount)
{
	if (amount == "") return;
	aref pay = GetAttributeN(actions, GetAttributesNum(actions) - 1);
	pay.sub = TouchReading_Signed(amount);
	if (!TouchLib_StartsWith(amount, "-") && !TouchLib_StartsWith(amount, "+")) pay.sub = "+" + pay.sub;
}

// A sum of the game's account, a minus sign for its hyphen.
string TouchReading_Signed(string sum)
{
	if (!TouchLib_StartsWith(sum, "-") || strlen(sum) == 1) return TouchLib_Quantity(sum);
	return "−" + TouchLib_Quantity(TouchLib_Cut(sum, 1, strlen(sum)));
}

void TouchReading_Card(aref ui, aref game)
{
	aref look;
	makearef(look, ui.look);
	TouchReading.icon = look.icon;
	TouchReading.title = game.title;
	if (game.purse != "") TouchReading.purse = TouchLib_Quantity(game.purse);
	string separator = " ";
	if (sti(game.paragraphs)) separator = TouchLib_Newline();
	TouchReading.text = TouchReading_Joined(game, separator);
	// The window's figures under its text, a line each.
	for (int k = 0; k < TouchLib_Count(game, "facts"); k++)
	{
		aref fact = TouchLib_Item(game, "facts", k);
		TouchReading.text = TouchReading.text + TouchLib_Newline() + fact.label + "  " + TouchReading_Signed(TouchLib_Trim(fact.value));
	}
	if (CheckAttribute(game, "turn"))
	{
		TouchReading.turn.back = sti(game.turn.back);
		TouchReading.turn.next = sti(game.turn.next);
		UiOn("turn-back", "");
		UiOn("turn-next", "");
	}
	aref actions;
	makearef(actions, TouchReading.actions);
	string aside = "";
	if (CheckAttribute(game, "decline"))
	{
		aref decline;
		makearef(decline, game.decline);
		// The plate is the way on alone: declining is a plain word.
		TouchReading_Button(actions, decline, "cancel", "quiet", TouchReading_Key(look, "declineLabel"),
		                    TouchReading_Key(look, "declineRefused"));
		if (sti(look.aside) && sti(decline.can)) aside = "cancel";
	}
	// The answers as the game orders them, the window's main one last, on the plate.
	int chief = -1;
	aref other;
	for (k = 0; k < TouchLib_Count(game, "answers"); k++)
	{
		other = TouchLib_Item(game, "answers", k);
		if (sti(other.main)) { chief = k; continue; }
		TouchReading_Button(actions, other, "answer-" + GetAttributeName(other), "secondary", "", "");
	}
	if (chief >= 0)
	{
		other = TouchLib_Item(game, "answers", chief);
		TouchReading_Button(actions, other, "answer-" + GetAttributeName(other), look.accept, "", "");
		TouchReading_Sum(actions, game.amount);
	}
	if (CheckAttribute(game, "accept"))
	{
		aref accept;
		makearef(accept, game.accept);
		TouchReading_Button(actions, accept, "ok", look.accept, TouchReading_Key(look, "acceptLabel"),
		                    TouchReading_Key(look, "acceptRefused"));
		TouchReading_Sum(actions, game.amount);
	}
	UiModal("card", aside);
}

void TouchReading_Notice(aref ui, aref game)
{
	aref look;
	makearef(look, ui.look);
	TouchReading.icon = "";
	TouchReading.title = game.title;
	if (game.title == "") TouchReading.title = UiText(look.title);
	TouchReading.text = TouchReading_Joined(game, " ");
	aref flags, at;
	makearef(flags, TouchReading.flags);
	for (int k = 0; k < TouchLib_Count(game, "flags"); k++)
	{
		if (k == 1 && game.relation != "")
		{
			// Between two flags the relation of their nations, in a word.
			at = TouchLib_Add(flags, "f");
			at.icon = "rel-neutral";
			if (game.relation == "war") at.icon = "rel-war";
			if (game.relation == "alliance") at.icon = "rel-ally";
			at.word = UiText("reading." + game.relation);
			at.tone = "";
			if (game.relation == "war") at.tone = "war";
		}
		aref flag = TouchLib_Item(game, "flags", k);
		at = TouchLib_Add(flags, "f");
		at.icon = flag.icon;
	}
	// A notice asks nothing: its cross, or a tap beside it, is the game's one answer.
	UiOn("card-close", "");
	UiModal("card", "ok");
}

// A page: the game's title and text, its switch and its answers in the bar; the way back is its answer.
void TouchReading_Page(aref ui, aref game)
{
	TouchReading.title = game.title;
	TouchLib_Copy(&TouchReading, "parts", game, "parts");
	if (CheckAttribute(game, "check"))
	{
		object check = {label = game.check.label, on = game.check.on, disabled = !sti(game.check.can),
		                reason = game.check.reason};
		aref at;
		makearef(at, TouchReading.check);
		CopyAttributes(at, &check);
		UiOn("check", "");
	}
	aref actions;
	makearef(actions, TouchReading.actions);
	if (CheckAttribute(game, "accept"))
	{
		aref accept;
		makearef(accept, game.accept);
		TouchReading_Button(actions, accept, "ok", "primary", "", "");
	}
	// The window's other answers (a story's choices) under its text, a full line each.
	aref answers;
	if (TouchLib_Count(game, "answers") > 0) makearef(answers, TouchReading.answers);
	for (int k = 0; k < TouchLib_Count(game, "answers"); k++)
	{
		aref other = TouchLib_Item(game, "answers", k);
		TouchReading_Button(answers, other, "answer-" + GetAttributeName(other), "secondary", "", "");
	}
	UiOn("header-back", "");
}

void TouchReading_Build()
{
	aref ui = GetEventData();
	if (ui.screen != "reading") return;
	object game;
	TouchAdpReading_State(ui, &game);
	DeleteAttribute(&TouchReading, "");
	TouchReading.mode = ui.look.mode;
	TouchReading.title = "";
	TouchReading.text = "";
	TouchReading.icon = "";
	TouchReading.actions = "";
	if (ui.look.mode == "card") TouchReading_Card(ui, &game);
	if (ui.look.mode == "notice") TouchReading_Notice(ui, &game);
	if (ui.look.mode == "page") TouchReading_Page(ui, &game);
	if (ui.look.mode == "roll")
	{
		TouchReading.title = UiText(ui.look.title);
		TouchLib_Copy(&TouchReading, "roll", &game, "roll");
		UiOn("header-back", "");
	}
	if (ui.look.mode == "frame")
	{
		TouchReading.text = TouchReading_Joined(&game, TouchLib_Newline());
		TouchLib_Copy(&TouchReading, "picture", &game, "picture");
		// The interlude ends by itself; a tap ends it early the game's way.
		UiOn("frame", "");
	}
	UiShow(&TouchReading);
}

void TouchReading_Tap()
{
	aref ui = GetEventData();
	if (ui.screen != "reading") return;
	string id = GetEventData(), verb = GetEventData(), value = GetEventData();
	if (id == "frame") { TouchAdpReading_Leave(ui); return; }
	object game;
	TouchAdpReading_State(ui, &game);
	if (id == "check")
	{
		if (sti(game.check.can)) TouchAdpReading_Check(ui, value == "1");
		return;
	}
	if (id == "header-back" && !CheckAttribute(game, "accept")) { TouchAdpReading_Leave(ui); return; }
	if (id == "cancel")
	{
		if (sti(game.decline.can)) TouchAdpReading_Decline(ui);
		return;
	}
	if (id == "turn-back" || id == "turn-next")
	{
		int step = 1;
		if (id == "turn-back") step = -1;
		TouchAdpReading_Turn(ui, step);
		return;
	}
	if (TouchLib_StartsWith(id, "answer-")) { TouchAdpReading_Answer(ui, TouchLib_Cut(id, 7, strlen(id))); return; }
	if (sti(game.accept.can)) TouchAdpReading_Accept(ui);
}

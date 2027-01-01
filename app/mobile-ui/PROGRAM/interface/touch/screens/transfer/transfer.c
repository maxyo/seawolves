// SPDX-License-Identifier: GPL-3.0-only
// The exchange with another ship (pack screen s-transfer): the cargo, crew and ships tabs (the ships: both ships'
// figures side by side, the other's plainly better ones green, worse red), the other ship's card in the dock, the
// game's questions as a modal and the captain choice as a side sheet. An amount is set on the screen first and the
// bar's «Взять / Отдать N» sends it as the game's arrows; the build then shows where the game stopped them. A
// dangerous answer is held, never asked twice; a question whose way out decides something is answered by its
// buttons only.

#event_handler("UiBuild", "TouchTransfer_Build");
#event_handler("UiTap", "TouchTransfer_Tap");

// The screen's state while its window is open: the ships tab chosen (.ships), the goods' order (.sort), the amount set and not yet sent (.draft: {key, amount} of a cargo row or key "crew"), the amount sent
// and not yet answered (.sent: {key, from, asked}) and the adapter's state of the last build in .game.
object TouchTransfer;
object TouchTransfer_View;

// The sort keys of the goods' columns.
string TouchTransfer_Keys[2] = {"own", "other"};

void TouchTransfer_Build()
{
	aref ui = GetEventData();
	if (ui.screen != "transfer") return;
	if (UiFirst() || !CheckAttribute(&TouchTransfer, "ships"))
	{
		object fresh = {ships = false};
		fresh.sort.by = -1;
		fresh.sort.descending = true;
		fresh.draft.key = "";
		fresh.draft.amount = 0;
		fresh.sent.key = "";
		fresh.sent.refused = false;
		DeleteAttribute(&TouchTransfer, "");
		CopyAttributes(&TouchTransfer, &fresh);
	}
	aref game;
	makearef(game, TouchTransfer.game);
	TouchAdpTransfer_State(ui, game);
	TouchTransfer_Stopped(game);
	aref view;
	makearef(view, TouchTransfer_View);
	DeleteAttribute(view, "");
	view.title = game.title;
	if (view.title == "") view.title = UiText(ui.look.title);
	bool crew = CheckAttribute(game, "crew");
	bool figures = TouchLib_Count(game, "figures") > 0;
	if (!figures) TouchTransfer.ships = false;
	bool ships = sti(TouchTransfer.ships) && !crew;
	TouchTransfer_Tabs(game, view, crew, figures);
	TouchTransfer_Stats(game, view);
	TouchTransfer_Cargo(game, view);
	view.heads = "";
	view.rows = "";
	view.ships = ships;
	if (ships) TouchTransfer_Ships(game, view);
	view.prize = "";
	if (figures) TouchTransfer_Prize(game, view, ships);
	view.crew = "";
	if (crew) TouchTransfer_Crew(game, view);
	// the place's buttons are about the ships and their captains: with the ships tab they stand there, beside what they
	// are decided by, and leave the cargo and the crew their one main button
	view.actions = "";
	if (ships || !figures)
	{
		aref buttons;
		makearef(buttons, game.buttons);
		TouchLib_Actions(view, buttons);
	}
	view.primary = "";
	if (!ships) TouchTransfer_Primary(game, view, crew);
	view.modal = "";
	view.sheet = "";
	if (CheckAttribute(game, "question")) TouchTransfer_Question(game, view);
	else
	{
		if (CheckAttribute(game, "captains")) TouchTransfer_Captains(game, view);
	}
	UiOn("header-back", "");
	UiShow(view);
}

// Cargo (its pages where the game keeps the guns apart), the crew (the game's crew window) and the ships (our view of the two figure tables the game always sends).
void TouchTransfer_Tabs(aref game, aref view, bool crew, bool figures)
{
	view.tabs = "";
	if (!CheckAttribute(game, "crewTab") && !figures) return;
	aref tabs;
	makearef(tabs, view.tabs);
	bool ships = sti(TouchTransfer.ships);
	int pages = TouchLib_Count(game, "pages");
	if (pages == 0) TouchTransfer_Tab(tabs, "cargo", "transfer.cargo", !crew && !ships);
	for (int k = 0; k < pages; k++)
	{
		aref page = TouchLib_Item(game, "pages", k);
		object shown = {id = "page-" + k, label = page.label, selected = sti(page.selected) && !crew && !ships,
		                disabled = !sti(page.can) && !crew};
		aref to = TouchLib_Add(tabs, "t");
		CopyAttributes(to, &shown);
	}
	if (CheckAttribute(game, "crewTab"))
	{
		aref at = TouchTransfer_Tab(tabs, "crew", "transfer.crew", crew && !ships);
		at.disabled = !sti(game.crewTab.can);
		at.reason = game.crewTab.reason;
	}
	if (figures) TouchTransfer_Tab(tabs, "ships", "transfer.ships", ships);
	UiOn("header", "tab");
}

aref TouchTransfer_Tab(aref tabs, string id, string label, bool selected)
{
	aref at = TouchLib_Add(tabs, "t");
	at.id = id;
	at.label = UiText(label);
	at.selected = selected;
	return at;
}

// Each ship's free room, or the other ship left without a captain.
void TouchTransfer_Stats(aref game, aref view)
{
	aref stats;
	makearef(stats, view.stats);
	if (sti(game.ours.room) >= 0)
		TouchLib_Stat(stats, game.ours.name, TouchLib_Thousands(sti(game.ours.room)) + " " + UiText("transfer.free"), "");
	if (sti(game.theirs.vacant))
	{
		aref at = TouchLib_Stat(stats, game.theirs.name, UiText("transfer.no_captain"), "");
		at.tone = "danger";
	}
	else
	{
		if (sti(game.theirs.room) >= 0)
			TouchLib_Stat(stats, game.theirs.name, TouchLib_Thousands(sti(game.theirs.room)) + " " + UiText("transfer.free"), "");
	}
	if (GetAttributesNum(stats) == 0) view.stats = "";
}

// The cargo of the two holds, the columns named by the ships and sortable; the selected row's amount in the dock is
// set here and sent by the bar's button as the game's arrows, each way while the game shows that arrow.
void TouchTransfer_Cargo(aref game, aref view)
{
	aref list;
	makearef(list, view.list);
	list.label = UiText("transfer.cargo");
	int page = TouchLib_Selected(game, "pages");
	if (page >= 0) list.label = game.pages.("t" + page).label;
	aref sorting;
	makearef(sorting, TouchTransfer.sort);
	TouchLib_Column(list, game.ours.name, "", "", sorting);
	TouchLib_Column(list, game.theirs.name, "", "", sorting);
	list.quick = "hand";
	aref rows;
	makearef(rows, list.rows);
	view.chosen = "";
	view.deal = "";
	view.dealing = false;
	string key = "";
	if (sti(sorting.by) >= 0) key = TouchTransfer_Keys[sti(sorting.by)];
	object order;
	aref cargo;
	makearef(cargo, game.cargo.rows);
	TouchLib_Order(cargo, key, sti(sorting.descending), &order);
	for (int n = 0; n < GetAttributesNum(&order); n++)
	{
		aref row = GetAttributeN(&order, n);
		aref at = TouchLib_Add(rows, "r");
		bool selected = sti(row.selected);
		at.id = row.key;
		at.name = row.name;
		aref image, from;
		makearef(image, at.image);
		makearef(from, row.image);
		CopyAttributes(image, from);
		at.cells.c0 = row.ownText;
		at.cells.c1 = row.otherText;
		at.selected = selected;
		at.disabled = !sti(row.can);
		at.reason = row.reason;
		at.quick = sti(row.other) > 0 && sti(row.can);
		if (selected) at.quick = sti(row.other) > 0 && sti(game.cargo.move.take);
		if (selected) TouchTransfer_Deal(game, row, view);
	}
	if (GetAttributesNum(rows) == 0)
	{
		list.rows = "";
		list.empty = UiText("trade.empty");
	}
	UiOn("goods", "sort");
	UiOn("goods", "row");
	UiOn("goods", "quick");
	UiOn("goods", "change");
	UiOn("goods", "commit");
}

// The selected row's amount: ours, none only while the game shows the arrow giving, both holds the arrow taking, in the
// game's packs; what a pack weighs and how many pieces it is under its name.
void TouchTransfer_Deal(aref game, aref row, aref view)
{
	view.dealing = true;
	int own = sti(row.own);
	int pack = sti(row.pack);
	object deal = {value = own, min = 0, max = own + sti(row.other), floor = own, ceiling = own, zones = true, origin = own, lessLabel = UiText("trade.give"),
	               moreLabel = UiText("trade.take"), label = game.ours.name, summary = "-", disabled = false};
	if (sti(game.cargo.move.give)) deal.floor = 0;
	if (sti(game.cargo.move.take)) deal.ceiling = deal.max;
	// an arrow the game hides: the receiving hold is full, else it gives no reason
	deal.moreReason = "";
	deal.lessReason = "";
	if (sti(row.other) > 0 && !sti(game.cargo.move.take)) deal.moreReason = TouchTransfer_NoRoom(game.ours.room, "trade.no_room");
	if (own > 0 && !sti(game.cargo.move.give)) deal.lessReason = TouchTransfer_NoRoom(game.theirs.room, "trade.no_room_there");
	deal.value = TouchTransfer_Drafted(row.key, own);
	deal.steps.s0 = pack;
	deal.steps.s1 = pack * 10;
	deal.steps.s2 = pack * 100;
	aref to;
	makearef(to, view.deal);
	CopyAttributes(to, &deal);
	aref chosen;
	makearef(chosen, view.chosen);
	chosen.id = row.key;
	chosen.name = row.name;
	TouchLib_Copy(chosen, "image", row, "image");
	chosen.text = "";
	chosen.described = false;
	chosen.sides.s0.word = game.ours.name;
	chosen.sides.s0.price = TouchLib_Thousands(own);
	chosen.sides.s0.off = sti(deal.value) > own;
	chosen.sides.s1.word = game.theirs.name;
	chosen.sides.s1.price = TouchLib_Thousands(sti(row.other));
	chosen.sides.s1.off = sti(deal.value) < own;
	chosen.facts = "";
	if (row.weight == "") return;
	aref facts;
	makearef(facts, chosen.facts);
	string weight = TouchLib_Quantity(row.weight);
	if (pack > 1) weight += " " + UiFill(UiText("trade.per_units"), row.pack);
	TouchLib_Fact(facts, "weight", weight, "");
}

string TouchTransfer_NoRoom(string room, string full)
{
	if (sti(room) == 0) return UiText(full);
	return UiText("trade.limit");
}

// How many of `men` a ship of `aboard` takes over: up to the most it holds, none into a full hold (they fill it too).
int TouchTransfer_Takes(aref crew, int aboard, string room, int men)
{
	int takes = sti(crew.holds) - aboard;
	if (sti(room) == 0 || takes < 0) return 0;
	if (takes > men) return men;
	return takes;
}

// Why no more men go over to a ship ("" there are none to go).
string TouchTransfer_CrewReason(aref crew, int aboard, string room, int men, string full)
{
	if (men == 0) return "";
	if (sti(crew.holds) <= aboard) return UiText("crew.full");
	return TouchTransfer_NoRoom(room, full);
}

// The two ships row by row; the other's figure toned where a larger last number is plainly better.
void TouchTransfer_Ships(aref game, aref view)
{
	object larger = {Hull = true, Speed = true, MaxSpeed = true, Maneuver = true, Capacity = true, Crew = true};
	TouchTransfer_Heads(game, view, TouchTransfer_Kind(game.ours.type, game.ours.rank),
	                    TouchTransfer_Kind(game.theirs.type, game.theirs.rank));
	aref rows;
	makearef(rows, view.rows);
	for (int k = 0; k < TouchLib_Count(game, "figures"); k++)
	{
		aref figure = TouchLib_Item(game, "figures", k);
		string key = figure.key;
		string tone = "";
		if (CheckAttribute(&larger, key))
		{
			float ours = TouchLib_Last(figure.ours);
			float theirs = TouchLib_Last(figure.theirs);
			if (ours >= 0.0 && theirs > ours) tone = "ok";
			if (theirs >= 0.0 && ours > theirs) tone = "danger";
		}
		aref at = TouchLib_Add(rows, "r");
		at.k = figure.label;
		at.icon = TouchLib_ShipFigureIcon(key);
		if (at.icon == "") at.icon = "ship";
		TouchTransfer_Cell(at, key, figure.ours, "");
		TouchTransfer_Cell(at, key, figure.theirs, tone);
	}
}

void TouchTransfer_Heads(aref game, aref view, string ours, string theirs)
{
	view.heads.h0.title = game.ours.name;
	view.heads.h0.sub = ours;
	view.heads.h1.title = game.theirs.name;
	view.heads.h1.sub = theirs;
}

// A cell of the compare for the ship's figure `key`: the crew as the hiring screen writes it, the guns count first.
void TouchTransfer_Cell(aref row, string key, string text, string tone)
{
	object cell = {text = TouchLib_Quantity(text), sub = "", tone = tone, kind = "", bar = 0};
	object crew;
	if (key == "Crew" && TouchLib_CrewFigure(text, &crew))
	{
		cell.text = TouchLib_Thousands(UiAmount(crew.men, "the crew aboard"));
		cell.sub = TouchLib_Limits(UiAmount(crew.least, "the least crew"), UiAmount(crew.most, "the most crew"));
	}
	if (TouchLib_IsGuns(text))
	{
		if (key == "CannonType") cell.text = TouchLib_Guns(text);
		if (key == "sCannons") cell.text = TouchLib_GunsLimit(text);
	}
	aref cells;
	makearef(cells, row.cells);
	aref at = TouchLib_Add(cells, "c");
	CopyAttributes(at, &cell);
}

// "Бриг · класс 4", the class whole on its line (a no-break space before its number).
string TouchTransfer_Kind(string type, string rank)
{
	if (rank == "") return type;
	string kind = type;
	if (kind != "") kind += " · ";
	return kind + UiText("yard.class") + " " + rank;
}

// The other ship's card: what it is and who commands it; beside the cargo (`brief` false) also its hull and sails as a
// share of whole and its crew, which the ships tab has in its rows.
void TouchTransfer_Prize(aref game, aref view, bool brief)
{
	aref prize;
	makearef(prize, view.prize);
	prize.title = game.theirs.name;
	prize.sub = TouchTransfer_Kind(game.theirs.type, game.theirs.rank);
	prize.image = "";
	TouchLib_Copy(prize, "image", game, "theirs.image");
	aref facts;
	makearef(facts, prize.facts);
	aref at;
	if (game.theirs.captain != "")
	{
		at = TouchLib_Add(facts, "f");
		at.k = UiText("transfer.captain");
		at.v = game.theirs.captain;
	}
	if (brief)
	{
		if (GetAttributesNum(facts) == 0) prize.facts = "";
		return;
	}
	for (int k = 0; k < TouchLib_Count(game, "figures"); k++)
	{
		aref figure = TouchLib_Item(game, "figures", k);
		string key = figure.key;
		if (key != "Hull" && key != "Sails" && key != "Crew") continue;
		float whole = TouchLib_Last(figure.theirs);
		if (whole <= 0.0) continue;
		int now = UiAmount(figure.theirs, "the other ship's " + key);
		int percent = makeint(now * 100.0 / whole + 0.5);
		at = TouchLib_Add(facts, "f");
		at.k = figure.label;
		at.v = TouchLib_Percent(percent);
		if (key == "Crew") at.v = now + " / " + makeint(whole);
		at.tone = "";
		if (percent < 50) at.tone = "danger";
	}
}

// Both crews with the amount set on them, each beside the limits of its ship. Our number moves by the game's arrows, a
// man a press, and stops where the game stops them.
void TouchTransfer_Crew(aref game, aref view)
{
	int men = sti(game.crew.ours);
	int all = men + sti(game.crew.theirs);
	int after = TouchTransfer_Drafted("crew", men);
	TouchTransfer_Heads(game, view, "", "");
	aref ours, theirs, rows, at;
	makearef(ours, game.crew.ship);
	ours.men = men;
	ours.after = after;
	makearef(theirs, game.crew.other);
	theirs.men = all - men;
	theirs.after = all - after;
	makearef(rows, view.rows);
	TouchLib_Crews(rows, ours, theirs);
	aref from, to;
	makearef(from, game.crew);
	makearef(to, view.crew);
	TouchLib_Notes(from, to);
	int take = TouchTransfer_Takes(ours, men, game.ours.room, all - men);
	int give = TouchTransfer_Takes(theirs, all - men, game.theirs.room, men);
	object q = {value = after, min = 0, max = all, floor = men - give, ceiling = men + take,
	            moreReason = TouchTransfer_CrewReason(ours, after, game.ours.room, all - after, "trade.no_room"),
	            lessReason = TouchTransfer_CrewReason(theirs, all - after, game.theirs.room, after, "trade.no_room_there"),
	            zones = true, origin = men, lessLabel = UiText("trade.give"),
	            moreLabel = UiText("trade.take"), label = game.ours.name, summary = "-", all = true,
	            disabled = !sti(game.crew.take) && !sti(game.crew.give)};
	q.steps.s0 = 1;
	q.steps.s1 = 10;
	makearef(at, view.crew.q);
	CopyAttributes(at, &q);
	UiOn("crew", "change");
	UiOn("crew", "commit");
}

// The amount set for `key` (a cargo row's or "crew"), else what the game holds now (`now`).
int TouchTransfer_Drafted(string key, int now)
{
	if (TouchTransfer.draft.key != key) return now;
	return sti(TouchTransfer.draft.amount);
}

// The amount set and not sent: what the game holds now for its row (the open row's or the crew), else none (-1, the
// draft dropped: its row is no longer the open one or the game holds that amount already).
int TouchTransfer_Pending(aref game, bool crew)
{
	string key = TouchTransfer.draft.key;
	int now = -1;
	if (crew && key == "crew") now = sti(game.crew.ours);
	int open = TouchLib_Selected(game, "cargo.rows");
	if (!crew && open >= 0)
	{
		aref row = TouchLib_Item(game, "cargo.rows", open);
		if (row.key == key) now = sti(row.own);
	}
	if (now < 0 || now == sti(TouchTransfer.draft.amount))
	{
		TouchTransfer.draft.key = "";
		return -1;
	}
	return now;
}

// The bar: «Взять / Отдать N» of the amount set, else «Забрать весь груз» while the other hold has something, else the
// button at rest for the way the men or the chosen row can go.
void TouchTransfer_Primary(aref game, aref view, bool crew)
{
	int now = TouchTransfer_Pending(game, crew);
	if (now >= 0)
	{
		int change = sti(TouchTransfer.draft.amount) - now;
		object send = {label = UiText("trade.take") + " " + abs(change), sub = "", disabled = false, reason = "",
		               busy = UiPending("primary")};
		if (change < 0) send.label = UiText("trade.give") + " " + abs(change);
		aref to;
		makearef(to, view.primary);
		CopyAttributes(to, &send);
		UiOn("primary", "");
		return;
	}
	// a button at rest stays where the amount's button stands, for the way the men or the row can go (taking where neither)
	if (crew)
	{
		string way = "trade.take";
		if (!sti(game.crew.take) && sti(game.crew.give)) way = "trade.give";
		TouchLib_Rest(view, way);
		return;
	}
	bool there = false;
	for (int k = 0; k < TouchLib_Count(game, "cargo.rows"); k++)
	{
		aref row = TouchLib_Item(game, "cargo.rows", k);
		if (sti(row.other) > 0) there = true;
	}
	if (!there || !CheckAttribute(game, "takeAll"))
	{
		bool gives = CheckAttribute(view, "deal.floor");
		if (gives) gives = sti(view.deal.floor) < sti(view.deal.origin);
		bool takes = CheckAttribute(view, "deal.ceiling");
		if (takes) takes = sti(view.deal.ceiling) > sti(view.deal.origin);
		if (gives && !takes) TouchLib_Rest(view, "trade.give");
		else TouchLib_Rest(view, "trade.take");
		return;
	}
	object all = {label = UiText("transfer.take_all"), sub = "", disabled = !sti(game.takeAll.can),
	              reason = game.takeAll.reason, busy = UiPending("primary")};
	aref at;
	makearef(at, view.primary);
	CopyAttributes(at, &all);
	UiOn("primary", "");
}

// The answer that leaves things as they are, by the question's kind ("" none: every answer decides something).
string TouchTransfer_Neutral(string kind)
{
	if (kind == "captain") return "cancel";
	if (kind == "ship" || kind == "ask") return "no";
	if (kind == "message") return "ok";
	return "";
}

// The way out of a question: its neutral answer, else the one deciding least (the defectors refused, the prisoners
// let go).
int TouchTransfer_WayOut(aref question)
{
	string out = TouchTransfer_Neutral(question.kind);
	if (question.kind == "hire") out = "none";
	if (question.kind == "crew") out = "free";
	for (int k = 0; k < TouchLib_Count(question, "answers"); k++)
	{
		aref answer = TouchLib_Item(question, "answers", k);
		if (answer.key == out) return k;
	}
	return -1;
}

// The game's question as a modal: a dangerous answer held, the defectors' number as the window's amount.
void TouchTransfer_Question(aref game, aref view)
{
	aref question;
	makearef(question, game.question);
	string kind = question.kind;
	aref modal;
	makearef(modal, view.modal);
	modal.title = question.title;
	modal.text = question.text;
	if (kind == "ship") modal.title = "«" + game.theirs.name + "»: " + UiText("transfer.fate");
	TouchLib_Copy(modal, "image", question, "image");
	aref actions;
	makearef(actions, modal.actions);
	for (int k = 0; k < TouchLib_Count(question, "answers"); k++)
		TouchTransfer_Answer(question, TouchLib_Item(question, "answers", k), k, TouchLib_Add(actions, "a"));
	if (kind == "hire") TouchTransfer_Hire(question, modal);
	string cancel = "";
	int out = TouchTransfer_WayOut(question);
	if (out >= 0 && TouchTransfer_Neutral(kind) != "") cancel = "answer-" + out;
	string window = "modal";
	if (kind == "hire") window = "amount";
	UiModal(window, cancel);
}

void TouchTransfer_Answer(aref question, aref answer, int k, aref at)
{
	string key = answer.key;
	string kind = question.kind;
	object action = {id = "answer-" + k, label = answer.label, variant = "secondary", hold = false,
	                 disabled = !sti(answer.can), reason = answer.reason, busy = UiPending("answer-" + k)};
	if (key == "kill")
	{
		action.variant = "dire";
		action.hold = true;
	}
	if (key == "free" || key == "ok") action.variant = "primary";
	if (key == "prison" && kind == "captain") action.variant = "primary";
	if (key == "cancel" || key == "none") action.variant = "quiet";
	if (key == "none") action.label = UiText("transfer.nobody");
	if (kind == "ask")
	{
		if (key == "no") action.variant = "quiet";
		if (key == "yes") action.variant = "primary";
	}
	if (kind == "ship")
	{
		if (key == "no")
		{
			action.label = UiText("transfer.stay");
			action.variant = "primary";
		}
		if (key == "yes" && question.leave == "sink")
		{
			action.label = UiText("transfer.sink");
			action.variant = "dire";
			action.hold = true;
		}
		if (key == "yes" && question.leave == "release") action.label = UiText("transfer.release");
	}
	CopyAttributes(at, &action);
	UiOn(action.id, "");
}

// The defectors: the men the game has taken so far of everyone willing; «Взять N» with our crew before and with them.
void TouchTransfer_Hire(aref question, aref modal)
{
	int men = sti(question.men);
	int crew = sti(question.crew);
	int most = sti(question.most);
	for (int k = 0; k < TouchLib_Count(modal, "actions"); k++)
	{
		aref action = TouchLib_Item(modal, "actions", k);
		aref answer = TouchLib_Item(question, "answers", k);
		if (answer.key != "ok") continue;
		action.label = UiText("transfer.take");
		if (men > 0)
		{
			action.label = action.label + " " + men;
			action.sub = UiText("transfer.crew") + " " + (crew - men) + " › " + crew;
		}
		action.disabled = !sti(answer.can) || men == 0;
	}
	object q = {value = men, min = 0, max = most, unit = UiText("transfer.men"), all = true,
	            allLabel = UiText("transfer.all_men"), disabled = !sti(question.adjust)};
	q.steps.s0 = 1;
	q.steps.s1 = 10;
	aref at;
	makearef(at, modal.q);
	CopyAttributes(at, &q);
	UiOn("hire", "change");
	UiOn("hire", "commit");
}

// The captain choice, the shipyard's captain sheet: a tap selects a passenger in the game's list, «Назначить» is the
// game's; ✕, the scrim and back its «Отмена».
void TouchTransfer_Captains(aref game, aref view)
{
	aref from;
	makearef(from, game.captains);
	aref sheet;
	makearef(sheet, view.sheet);
	sheet.kind = "captain";
	sheet.title = from.title;
	sheet.closable = true;
	TouchLib_Captains(from, sheet);
	UiOn("sheet-close", "");
	UiModal("sheet", "sheet-close");
}

void TouchTransfer_Tap()
{
	aref ui = GetEventData();
	if (ui.screen != "transfer") return;
	string id = GetEventData(), verb = GetEventData(), value = GetEventData();
	aref game;
	makearef(game, TouchTransfer.game);
	if (id != "primary" && sti(TouchTransfer.sent.refused)) TouchTransfer.sent.key = ""; // its goods are not this tap's
	if (id == "header-back") { TouchTransfer_Back(ui, game); return; }
	if (id == "header") { TouchTransfer_TabTap(ui, game, value); return; }
	if (id == "primary") { TouchTransfer_Send(ui, game); UiHold(); return; }
	if (TouchLib_Action(id) >= 0)
	{
		TouchAdpTransfer_Press(ui, TouchLib_Action(id));
		UiHold();
		return;
	}
	if (TouchLib_StartsWith(id, "answer-"))
	{
		int answer = TouchLib_TapIndex(TouchLib_Cut(id, 7, strlen(id)), TouchLib_Count(game, "question.answers"),
		                               "the answer");
		TouchAdpTransfer_Answer(ui, answer);
		// A held answer is the end of a long press, through which the game may not run: the window it answers
		// closes with the game's answer, nothing of it is kept.
		aref action = TouchLib_Item(&TouchTransfer_View, "modal.actions", answer);
		if (!sti(action.hold)) UiHold();
		return;
	}
	if (TouchLib_StartsWith(id, "candidate-"))
	{
		int person = TouchLib_Find(game, "captains.candidates", "key", TouchLib_Cut(id, 10, strlen(id)));
		if (person < 0) return; // the captain tapped is no longer listed
		aref chosen = TouchLib_Item(game, "captains.candidates", person);
		if (sti(chosen.selected)) return;
		TouchAdpTransfer_Pick(ui, person);
		UiHold();
		return;
	}
	if (id == "sheet-ok") { TouchAdpTransfer_Appoint(ui); UiHold(); return; }
	if (id == "sheet-close") { TouchAdpTransfer_Dismiss(ui); UiHold(); return; }
	if (id == "hire") { TouchAdpTransfer_Hire(ui, UiAmount(value, "the defectors")); UiHold(); return; }
	if (id == "crew")
	{
		TouchTransfer_Set("crew", UiAmount(value, "our crew"));
		return;
	}
	if (id != "goods") UiError("transfer: no tap of " + id);
	int open = TouchLib_Selected(game, "cargo.rows");
	if (verb == "change" || verb == "commit")
	{
		if (open < 0) UiError("transfer: an amount is set with no cargo row selected");
		aref chosen = TouchLib_Item(game, "cargo.rows", open);
		TouchTransfer_Set(chosen.key, UiAmount(value, "the cargo amount"));
		return;
	}
	if (verb == "sort")
	{
		aref sorting;
		makearef(sorting, TouchTransfer.sort);
		TouchLib_SortTap(sorting, TouchLib_TapIndex(value, 2, "the goods column"));
		UiRebuild();
		return;
	}
	// The row by its identity: the list may have changed since the frame the player tapped; a row gone ends the tap.
	int k = TouchLib_Find(game, "cargo.rows", "key", value);
	if (k < 0) return;
	aref row = TouchLib_Item(game, "cargo.rows", k);
	if (verb == "quick") TouchAdpTransfer_Take(ui, k);
	if (verb == "row")
	{
		bool arrowless = !sti(game.cargo.move.take) && !sti(game.cargo.move.give);
		if ((k == open && !arrowless) || !sti(row.can)) return;
		TouchAdpTransfer_Select(ui, k);
	}
	UiHold();
}

// An amount set on the screen (ours of a cargo row or the crew): shown until it is sent or its row is left.
void TouchTransfer_Set(string key, int amount)
{
	TouchTransfer.draft.key = key;
	TouchTransfer.draft.amount = amount;
	UiRebuild();
}

// The bar's button: the amount set, as the game's arrows (the build shows where the game stopped them); else the
// game's «take all».
void TouchTransfer_Send(aref ui, aref game)
{
	bool crew = CheckAttribute(game, "crew");
	int now = TouchTransfer_Pending(game, crew);
	if (now < 0)
	{
		if (crew || !CheckAttribute(game, "takeAll")) UiError("transfer: the bar's button tapped with nothing to send");
		TouchAdpTransfer_TakeAll(ui);
		return;
	}
	int amount = sti(TouchTransfer.draft.amount);
	TouchTransfer.sent.key = TouchTransfer.draft.key;
	TouchTransfer.sent.from = now;
	TouchTransfer.sent.asked = amount;
	TouchTransfer.sent.refused = false;
	TouchTransfer.draft.key = "";
	if (crew) { TouchAdpTransfer_Men(ui, amount); return; }
	TouchAdpTransfer_Move(ui, TouchLib_Selected(game, "cargo.rows"), amount);
}

// The amount sent, once the game has answered: where its arrows stopped short of it (the other ship's room, a hold
// full) is said, else the player sees the old number and nothing else. The game hides its arrow at the limit, so the
// presses after it are refused; the refusal is answered before the model that shows the goods moved ahead of it, and
// is counted only once that model is here (a build that sees nothing moved waits for it).
void TouchTransfer_Stopped(aref game)
{
	string key = TouchTransfer.sent.key;
	if (key == "") return;
	string answer = UiAnswer();
	if (answer == "waiting") return;
	if (answer == "refused") TouchTransfer.sent.refused = true;
	bool refused = sti(TouchTransfer.sent.refused);
	if (!refused && answer != "applied" && answer != "late")
	{
		TouchTransfer.sent.key = "";
		return;
	}
	int now = -1;
	if (key == "crew")
	{
		if (CheckAttribute(game, "crew")) now = sti(game.crew.ours);
	}
	else
	{
		int k = TouchLib_Find(game, "cargo.rows", "key", key);
		if (k >= 0)
		{
			aref row = TouchLib_Item(game, "cargo.rows", k);
			now = sti(row.own);
		}
	}
	int from = sti(TouchTransfer.sent.from);
	int asked = sti(TouchTransfer.sent.asked);
	if (refused && now == from) return;
	TouchTransfer.sent.key = "";
	if (now < 0 || now == asked) return;
	UiToast(TouchLib_FillTwo(UiText("transfer.stopped"), "" + abs(now - from), "" + abs(asked - from)));
}

// Back answers the game's question by its way out, puts away the captains or the crew, else leaves.
void TouchTransfer_Back(aref ui, aref game)
{
	if (CheckAttribute(game, "question"))
	{
		aref question;
		makearef(question, game.question);
		int out = TouchTransfer_WayOut(question);
		if (out < 0) return;
		TouchAdpTransfer_Answer(ui, out);
		UiHold();
		return;
	}
	if (CheckAttribute(game, "captains")) { TouchAdpTransfer_Dismiss(ui); UiHold(); return; }
	if (CheckAttribute(game, "crew")) { TouchAdpTransfer_Crew(ui, false); UiHold(); return; }
	TouchAdpTransfer_Leave(ui);
}

// The crew tab opens the game's crew window, another tab closes it; the ships tab is ours and waits for that window
// to close (the models between still have it open).
void TouchTransfer_TabTap(aref ui, aref game, string value)
{
	aref tabs;
	makearef(tabs, TouchTransfer_View.tabs);
	int k = TouchLib_TapIndex(value, GetAttributesNum(tabs), "the tab");
	aref tab = GetAttributeN(tabs, k);
	string id = tab.id;
	bool crew = CheckAttribute(game, "crew");
	TouchTransfer.ships = id == "ships";
	if (id == "crew" && !crew && sti(game.crewTab.can)) { TouchAdpTransfer_Crew(ui, true); UiHold(); return; }
	if (TouchLib_StartsWith(id, "page-"))
	{
		int page = TouchLib_TapIndex(TouchLib_Cut(id, 5, strlen(id)), TouchLib_Count(game, "pages"), "the goods' page");
		if (crew || !sti(TouchLib_Item(game, "pages", page).selected))
		{
			TouchAdpTransfer_Page(ui, page);
			UiHold();
			return;
		}
	}
	if (id != "crew" && crew) { TouchAdpTransfer_Crew(ui, false); UiHold(); return; }
	UiRebuild();
}

// SPDX-License-Identifier: GPL-3.0-only
// Trade: goods on two sides, and the deal of one row between them (pack screen s-trade). The list never moves; the
// chosen row shows in the dock with its deal, a draft until the player confirms it. Our side stands on the left (the
// list's columns, the dock's figures, the slider's end that gives), theirs on the right.

#event_handler("UiBuild", "TouchTrade_Build");
#event_handler("UiTap", "TouchTrade_Tap");

// The screen's state while its window is open: its filter, its sort, the row whose deal was last asked for without a tap
// (.opened, "" none), the row whose reach was asked for (.asked, "" once it is known),
// the description of the last open deal (.known.{name, text}, absent before one), the adapter's state of the last build in .game (the taps act on what that build showed) and the
// header's figures as they were with no amount set in .figures.
object TouchTrade;
object TouchTrade_View;

// The sort keys of the list's columns.
string TouchTrade_Keys[4] = {"own", "other", "sell", "buy"};

void TouchTrade_Build()
{
	aref ui = GetEventData();
	if (ui.screen != "trade") return;
	if (UiFirst() || TouchTrade.capability != ui.capability)
	{
		object fresh = {capability = ui.capability, filter = 0, takeAll = false, opened = "", asked = ""};
		DeleteAttribute(&TouchTrade, "");
		CopyAttributes(&TouchTrade, &fresh);
		TouchTrade.sort.by = -1;
		TouchTrade.sort.descending = true;
	}
	aref game;
	makearef(game, TouchTrade.game);
	TouchAdpTrade_State(ui, game);
	TouchTrade_Opening(ui, game);
	aref look;
	makearef(look, ui.look);
	aref view;
	makearef(view, TouchTrade_View);
	DeleteAttribute(view, "");
	view.title = game.title;
	view.chosen = "";
	view.deal = "";
	if (view.title == "") view.title = UiText(look.title);
	object captions;
	TouchTrade_Captions(look, &captions);
	object deal;
	TouchTrade_Deal(ui, game, &deal);
	TouchTrade_List(game, look, &captions, &deal, view);
	// Whose side: the ship or character selector, none where the window has no selector.
	TouchTrade.current = TouchLib_Current(game, "sides", "trade: the sides");
	aref sides;
	makearef(sides, game.sides);
	TouchLib_Stepper(view, sides, sti(TouchTrade.current), sti(game.switch));
	TouchTrade_Stats(game, look, view);
	TouchTrade_Primary(game, &deal, view);
	if (CheckAttribute(game, "question"))
	{
		object confirm = {text = game.question.text, yes = game.question.yes, no = game.question.no};
		if (confirm.no == "") confirm.no = UiText("common.cancel");
		aref asked;
		makearef(asked, view.confirm);
		CopyAttributes(asked, &confirm);
		UiOn("confirm-confirm", "");
		UiOn("confirm-cancel", "");
		UiModal("confirm", "confirm-cancel");
	}
	UiOn("header-back", "");
	TouchLib_Next(view, game);
	UiShow(view);
}

// The engine's take-all says what was too heavy once answered. The selected row's deal is open: asked for once a row,
// again after a move that closed it (TouchTrade_Moved); a window may select its first row a frame after its list came.
// An open deal with nothing set is asked how far it goes, once: the control promises no more than the game gives.
void TouchTrade_Opening(aref ui, aref game)
{
	if (UiAnswer() == "waiting" || CheckAttribute(game, "question")) return;
	if (sti(TouchTrade.takeAll))
	{
		TouchTrade.takeAll = false;
		if (UiAnswer() == "applied" && TouchTrade_AnyThere(game)) UiToast(UiText("trade.too_heavy"));
	}
	int k = TouchLib_Selected(game, "rows");
	if (k < 0) return;
	aref row = TouchLib_Item(game, "rows", k);
	if (!TouchTrade_Shown(game, row))
	{
		TouchTrade_Aside(ui, game);
		return;
	}
	if (!CheckAttribute(game, "deal"))
	{
		if (sti(game.waits) || !sti(row.can) || TouchTrade.opened == row.key) return;
		TouchAdpTrade_Deal(ui, k);
		UiHold();
	}
	else
	{
		row = TouchLib_Item(game, "rows", sti(game.deal.row));
		if (CheckAttribute(game, "deal.take")) TouchTrade.asked = "";
		else if (sti(game.deal.edit) && !sti(game.waits) && sti(game.deal.amount) == 0 && TouchTrade.asked != row.key)
		{
			TouchTrade.asked = row.key;
			TouchAdpTrade_Reach(ui);
			UiHold();
		}
	}
	TouchTrade.opened = row.key;
}

// The list does not show the row the game has selected: the first one it shows is chosen instead. With none to choose
// the dock is empty, and an amount set before does not stay in the game's window unseen.
void TouchTrade_Aside(aref ui, aref game)
{
	if (sti(game.waits)) return;
	object order;
	TouchTrade_Order(game, &order);
	for (int n = 0; n < GetAttributesNum(&order); n++)
	{
		aref row = GetAttributeN(&order, n);
		if (!sti(row.can) || !TouchTrade_Shown(game, row)) continue;
		if (TouchTrade.opened == row.key) return;
		TouchTrade.opened = row.key;
		TouchAdpTrade_Deal(ui, sti(row.k));
		UiHold();
		return;
	}
	if (!CheckAttribute(game, "deal")) return;
	if (!sti(game.deal.edit) || sti(game.deal.amount) == 0) return;
	TouchAdpTrade_Offer(ui, 0);
	UiHold();
}

// k of the row the dock shows, -1 none.
int TouchTrade_Docked(aref game)
{
	int k = TouchLib_Selected(game, "rows");
	if (k < 0) return -1;
	if (!TouchTrade_Shown(game, TouchLib_Item(game, "rows", k))) return -1;
	return k;
}

// Goods were moved: the game closed its window, the row it selects then opens again.
void TouchTrade_Moved()
{
	TouchTrade.opened = "";
}

bool TouchTrade_AnyThere(aref game)
{
	for (int k = 0; k < TouchLib_Count(game, "rows"); k++)
	{
		aref row = TouchLib_Item(game, "rows", k);
		if (sti(row.other) > 0) return true;
	}
	return false;
}

// The two sides' names, in full (the filter, the dock) and as the heads of their columns.
void TouchTrade_Captions(aref look, aref out)
{
	out.own = UiText(look.own);
	out.ownHead = UiText(look.ownHead);
	out.other = UiText(look.other);
	out.otherHead = UiText(look.otherHead);
}

// What a row can go from and to, as the two sides hold it: nothing below what we hold where the game does not buy
// the row from us (a price of a dash), nothing above it where it does not sell it to us.
void TouchTrade_Span(aref row, bool money, aref span)
{
	span.least = 0;
	span.most = sti(row.own) + sti(row.other);
	if (!money) return;
	if (!CheckAttribute(row, "sell")) span.least = row.own;
	if (!CheckAttribute(row, "buy")) span.most = row.own;
}

// The open deal as the player sets it (UiDeal: value, change, button): the control spans what the two sides hold
// (a side the game does not trade with this row, its price a dash, gives nothing), goes as far as the window lets it and follows the amount the game's
// window answers to each move; the total, weight and note are the game's for that amount.
void TouchTrade_Deal(aref ui, aref game, aref deal)
{
	if (!CheckAttribute(game, "deal") || TouchTrade_Docked(game) < 0) return;
	int k = sti(game.deal.row);
	aref row = TouchLib_Item(game, "rows", k);
	bool money = sti(game.money);
	object spec = {key = row.key, element = "goods", origin = row.own, other = row.other,
	               answer = sti(row.own) + sti(game.deal.amount),
	               moreReason = game.deal.more, lessReason = game.deal.less, more = "trade.take", less = "trade.give",
	               reason = game.deal.reason, disabled = !sti(game.deal.confirm) || !sti(game.deal.edit),
	               commit = "deal-commit", offer = "deal-offer"};
	if (money)
	{
		spec.more = "trade.buy";
		spec.less = "trade.sell";
	}
	object span;
	TouchTrade_Span(row, money, &span);
	spec.low = span.least;
	spec.high = span.most;
	int least = sti(span.least), most = sti(span.most);
	if (CheckAttribute(game, "deal.take"))
	{
		if (sti(row.own) - sti(game.deal.give) > least) spec.low = sti(row.own) - sti(game.deal.give);
		if (sti(row.own) + sti(game.deal.take) < most) spec.high = sti(row.own) + sti(game.deal.take);
	}
	UiDeal(&spec, deal);
	deal.least = least;
	deal.most = most;
	deal.low = spec.low;
	deal.high = spec.high;
	deal.total = game.deal.total;
	deal.weight = game.deal.weight;
	deal.note = game.deal.note;
}

// One slider for both directions: what we hold is the origin, the zone to its left gives, the zone to its right
// takes, each in its colour. A row whose deal the game is still opening has the same control at rest: it looks the same
// and moves nothing yet.
void TouchTrade_Quantity(aref game, aref look, aref row, aref deal, string label, aref out)
{
	bool open = CheckAttribute(deal, "value");
	object span;
	TouchTrade_Span(row, sti(game.money), &span);
	object quantity = {value = row.own, min = span.least, max = span.most, zones = true, origin = row.own,
	                   lessLabel = UiText("trade.give"), moreLabel = UiText("trade.take"), label = label,
	                   summary = "-", moreReason = "", lessReason = "", reason = row.reason,
	                   disabled = !sti(row.can), all = true, surface = "wood"};
	if (!open)
	{
		UiOn("goods", "change");
		UiOn("goods", "commit");
	}
	else
	{
		quantity.value = deal.value;
		quantity.min = deal.least;
		quantity.max = deal.most;
		quantity.floor = deal.low;
		quantity.ceiling = deal.high;
		quantity.moreReason = game.deal.more;
		quantity.lessReason = game.deal.less;
		quantity.disabled = !sti(game.deal.edit);
		quantity.reason = "";
	}
	if (sti(game.money))
	{
		quantity.lessLabel = UiText("trade.sell");
		quantity.moreLabel = UiText("trade.buy");
	}
	CopyAttributes(out, &quantity);
	if (!sti(look.small)) return;
	out.steps.s0 = 1;
	out.steps.s1 = 10;
}

// The goods list: its head (the name, the sortable amount and price columns, the filters or the game's tabs) and the
// rows in the chosen order and filter; the selected one is the dock's.
void TouchTrade_List(aref game, aref look, aref captions, aref deal, aref view)
{
	aref list;
	makearef(list, view.list);
	aref sorting;
	makearef(sorting, TouchTrade.sort);
	bool money = sti(game.money);
	TouchLib_Column(list, captions.ownHead, "", "", sorting);
	TouchLib_Column(list, captions.otherHead, "", "", sorting);
	if (money)
	{
		TouchLib_Column(list, UiText("trade.head_sell"), "", "", sorting);
		TouchLib_Column(list, UiText("trade.head_buy"), "", "", sorting);
	}
	list.empty = UiText("trade.empty");
	list.quick = "";
	if (sti(look.quick)) list.quick = "hand";
	list.foot = game.foot;
	list.footIcon = game.footOf;
	TouchTrade_Filters(game, look, captions, list);
	object order;
	TouchTrade_Order(game, &order);
	aref shown;
	makearef(shown, list.rows);
	for (int n = 0; n < GetAttributesNum(&order); n++)
	{
		aref row = GetAttributeN(&order, n);
		if (!TouchTrade_Shown(game, row)) continue;
		TouchTrade_Row(game, look, row, TouchLib_Add(shown, "r"));
		if (sti(row.selected)) TouchTrade_Chosen(game, look, captions, deal, row);
	}
	if (GetAttributesNum(shown) == 0) list.rows = "";
	UiOn("goods", "sort");
	UiOn("goods", "row");
	if (sti(look.quick)) UiOn("goods", "quick");
}

// The rows in the chosen order, each with its k.
void TouchTrade_Order(aref game, aref out)
{
	string key = "";
	if (sti(TouchTrade.sort.by) >= 0) key = TouchTrade_Keys[sti(TouchTrade.sort.by)];
	aref rows;
	makearef(rows, game.rows);
	TouchLib_Order(rows, key, sti(TouchTrade.sort.descending), out);
}

bool TouchTrade_Shown(aref game, aref row)
{
	if (CheckAttribute(row, "stray")) return false;
	int filter = sti(TouchTrade.filter);
	if (filter == 1) return sti(row.own) > 0;
	if (filter != 2) return true;
	if (!sti(game.money)) return sti(row.other) > 0;
	if (!CheckAttribute(row, "type")) return false;
	return row.type.profit != "";
}

void TouchTrade_Row(aref game, aref look, aref row, aref at)
{
	at.id = row.key;
	at.name = row.name;
	TouchLib_Copy(at, "image", row, "image");
	at.meta = "";
	at.metaTone = "";
	if (CheckAttribute(row, "type"))
	{
		at.meta = row.type.word;
		at.metaTone = row.type.tone;
	}
	at.quick = sti(look.quick) && sti(row.other) > 0 && sti(row.can);
	at.cells.c0 = row.ownText;
	at.cells.c1 = row.otherText;
	if (sti(game.money))
	{
		at.cells.c2.text = row.sellText;
		at.cells.c2.tone = TouchTrade_PriceTone(row, "sell");
		at.cells.c2.bold = true;
		at.cells.c3.text = row.buyText;
		at.cells.c3.tone = TouchTrade_PriceTone(row, "buy");
		at.cells.c3.bold = true;
	}
	at.selected = sti(row.selected);
	at.disabled = !sti(row.can);
	at.reason = row.reason;
}

// The chosen row in the dock: what it is, what it costs and how much of it there is on each side, its description, and
// the amount.
void TouchTrade_Chosen(aref game, aref look, aref captions, aref deal, aref row)
{
	aref at;
	makearef(at, TouchTrade_View.chosen);
	at.id = row.key;
	at.name = row.name;
	TouchLib_Copy(at, "image", row, "image");
	// The game writes the description into the window it opens a frame or more after its row is chosen: the row keeps the
	// one it had, another has the look of the last.
	bool open = CheckAttribute(game, "deal");
	if (open)
	{
		TouchTrade.known.name = row.name;
		TouchTrade.known.text = UiDecimal(game.deal.text);
	}
	at.text = "";
	at.described = true;
	if (CheckAttribute(&TouchTrade, "known"))
	{
		if (TouchTrade.known.name == row.name) at.text = TouchTrade.known.text;
		at.described = !open && TouchTrade.known.text != "";
	}
	aref facts;
	makearef(facts, at.facts);
	if (CheckAttribute(row, "type")) TouchLib_Fact(facts, "", row.type.word, row.type.tone);
	string weight = "";
	if (row.weight != "") weight = TouchLib_Quantity(row.weight);
	// goods sold by the piece have their figures for a pack
	string pack = "";
	if (sti(row.pack) > 1 && (weight != "" || sti(game.money))) pack = UiFill(UiText("trade.per_units"), row.pack);
	if (weight != "" && pack != "") weight += " " + pack;
	if (weight != "") TouchLib_Fact(facts, "weight", weight, "");
	// the cannons' range, damage and reload, each a fact of its own: the line breaks between them
	for (int s = 0; s < TouchLib_Count(row, "about"); s++)
	{
		aref said = TouchLib_Item(row, "about", s);
		TouchLib_Fact(facts, "", UiDecimal(said.text), "");
	}
	if (open)
	{
		// what the open window says of an item: its figures under the game's pictures, then what kind of thing it is
		for (int n = 0; n < TouchLib_Count(game, "deal.stats"); n++)
		{
			aref stat = TouchLib_Item(game, "deal.stats", n);
			TouchLib_Copy(TouchLib_Fact(facts, "", stat.value, ""), "image", stat, "image");
		}
		if (game.deal.kind != "") TouchLib_Fact(facts, "", game.deal.kind, "");
	}
	if (GetAttributesNum(facts) == 0) at.facts = "";
	int change = 0;
	if (CheckAttribute(deal, "change")) change = sti(deal.change);
	aref ours, theirs;
	makearef(ours, at.sides.s0);
	makearef(theirs, at.sides.s1);
	ours.off = change > 0;
	theirs.off = change < 0;
	if (!sti(game.money))
	{
		// without prices what each side holds is the main figure
		ours.word = captions.own;
		ours.price = TouchLib_Thousands(sti(row.own));
		theirs.word = captions.other;
		theirs.price = TouchLib_Thousands(sti(row.other));
	}
	else
	{
		ours.place = captions.own;
		ours.amount = TouchLib_Thousands(sti(row.own));
		theirs.place = captions.other;
		theirs.amount = TouchLib_Thousands(sti(row.other));
		TouchTrade_Price(row, "sell", pack, ours);
		TouchTrade_Price(row, "buy", pack, theirs);
	}
	aref quantity;
	makearef(quantity, TouchTrade_View.deal);
	TouchTrade_Quantity(game, look, row, deal, captions.own, quantity);
	UiOn("goods", "info");
}

// The colour of a price: the one that pays here by the game's trade type of the good.
string TouchTrade_PriceTone(aref row, string price)
{
	if (CheckAttribute(row, "type") && row.type.profit == price) return "ok";
	return "";
}

// A side's price, of `pack` where the game counts it for more than one piece: a dash where the game does not trade the
// row this way.
void TouchTrade_Price(aref row, string price, string pack, aref side)
{
	side.word = UiText("trade." + price);
	if (pack != "") side.pack = pack;
	side.price = "—";
	side.tone = "dim";
	if (!CheckAttribute(row, price)) return;
	side.price = TouchLib_Thousands(sti(row.(price)));
	side.tone = TouchTrade_PriceTone(row, price);
}

// The game's own category tabs replace our filters.
void TouchTrade_Filters(aref game, aref look, aref captions, aref list)
{
	UiOn("goods", "filter");
	for (int k = 0; k < TouchLib_Count(game, "tabs"); k++)
	{
		aref tab = TouchLib_Item(game, "tabs", k);
		aref at = TouchLib_Filter(list, tab.label, sti(tab.selected));
		at.id = tab.id;
		at.disabled = !sti(tab.can);
		if (tab.icon != "") at.icon = tab.icon;
		if (tab.iconToo != "") at.iconToo = tab.iconToo;
	}
	if (CheckAttribute(game, "tabs")) return;
	int filter = sti(TouchTrade.filter);
	TouchLib_Filter(list, UiText("common.all"), filter == 0);
	aref own = TouchLib_Filter(list, captions.own, filter == 1);
	if (sti(look.small)) return;
	if (!sti(game.money))
	{
		aref other = TouchLib_Filter(list, captions.other, filter == 2);
		other.icon = "chest";
		other.tight = true;
		own.icon = look.carryIcon;
		own.tight = true;
		return;
	}
	if (!sti(game.types)) return;
	// the two marks stand for the words where three words find no room
	own.icon = look.carryIcon;
	aref profitable = TouchLib_Filter(list, UiText("trade.profitable"), filter == 2);
	profitable.icon = "commerce";
}

// The header's figures, the adapter's: what we carry, the place's load, the purse, all as they are before the
// deal is made. With an amount set the game writes its load with the deal, but not the purse and not every place's
// load, so each keeps its figure of no amount set; what the deal costs and weighs stands on its button.
void TouchTrade_Stats(aref game, aref look, aref view)
{
	aref stats;
	makearef(stats, view.stats);
	bool dealing = CheckAttribute(game, "deal");
	bool moved = false;
	if (dealing) moved = sti(game.deal.amount) != 0;
	for (int k = 0; k < TouchLib_Count(game, "figures"); k++)
	{
		aref figure = TouchLib_Item(game, "figures", k);
		string kind = figure.kind;
		if (!moved || !CheckAttribute(&TouchTrade, "figures." + kind)) TouchTrade.figures.(kind) = figure.value;
		if (kind == "purse") TouchTrade_Purse(figure, stats);
		else
		{
			string icon = "";
			string label = figure.label;
			if (kind == "carry")
			{
				icon = look.carryIcon;
				label = "";
			}
			TouchLib_Stat(stats, label, TouchLib_Quantity(TouchTrade.figures.(kind)), icon);
		}
	}
	if (GetAttributesNum(stats) == 0) view.stats = "";
}

// The purse takes the second place of a full header.
void TouchTrade_Purse(aref figure, aref stats)
{
	if (GetAttributesNum(stats) == 2) DeleteAttribute(stats, "s1");
	object purse = {value = figure.value, tone = "gold"};
	if (figure.currency != "") purse.label = UiText(figure.currency);
	else purse.icon = "money";
	aref at = TouchLib_Add(stats, "s");
	CopyAttributes(at, &purse);
}

// The bar's buttons: the place's own (those that move the whole list stand under it), and the deal named in our words with
// its price and weight; with no amount set the place's plan of the most valuable or its take-all, and where there is
// none the deal's button at rest, for the way the row can go (for buying or taking where it can go neither way).
void TouchTrade_Primary(aref game, aref deal, aref view)
{
	view.primary = "";
	view.actions = "";
	aref primary;
	makearef(primary, view.primary);
	aref buttons;
	makearef(buttons, game.buttons);
	aref bar;
	makearef(bar, view.actions);
	for (int b = 0; b < GetAttributesNum(buttons); b++)
	{
		aref own = GetAttributeN(buttons, b);
		if (sti(own.whole)) makearef(bar, view.list.whole);
		aref shown = TouchLib_Button(bar, "action-" + b, own.label, "secondary", own);
		if (!sti(own.whole)) continue;
		shown.hold = own.supplies;
		if (sti(own.supplies)) shown.variant = "dire";
	}
	if (CheckAttribute(deal, "button"))
	{
		aref made;
		makearef(made, deal.button);
		CopyAttributes(primary, made);
		primary.sub = TouchTrade_Sub(game, deal);
		return;
	}
	if (CheckAttribute(game, "best"))
	{
		object best = {label = game.best.label, sub = "", disabled = !sti(game.best.can), reason = game.best.reason,
		               busy = UiPending("primary")};
		if (best.label == "") best.label = UiText("trade.take_best");
		if (game.best.weight != "" && game.unit != "") best.sub = TouchLib_Quantity(game.best.weight) + game.unit;
		CopyAttributes(primary, &best);
		UiOn("primary", "");
		return;
	}
	bool takeAll = CheckAttribute(game, "takeAll");
	if (takeAll)
	{
		// in our words, also over the game's «Взять всё»: the slider's end takes all of one row, this all the rows
		object all = {label = UiText("trade.take_items"), sub = "", disabled = !sti(game.takeAll.can),
		              reason = game.takeAll.reason, busy = UiPending("primary")};
		if (game.takeAll.label == "")
		{
			all.disabled = false;
			all.busy = false;
			all.reason = "";
		}
		// the game's own stays pressable when there is nothing to take
		if (!TouchTrade_AnyThere(game))
		{
			all.disabled = true;
			all.reason = UiText("trade.nothing_there");
		}
		CopyAttributes(primary, &all);
		UiOn("primary", "");
		return;
	}
	int k = TouchTrade_Docked(game);
	if (k < 0) return;
	aref row = TouchLib_Item(game, "rows", k);
	bool money = sti(game.money);
	bool more = sti(row.can) && sti(row.other) > 0 && (!money || CheckAttribute(row, "buy"));
	bool less = sti(row.can) && sti(row.own) > 0 && (!money || CheckAttribute(row, "sell"));
	if (CheckAttribute(deal, "high"))
	{
		more = more && sti(deal.high) > sti(row.own);
		less = less && sti(deal.low) < sti(row.own);
	}
	// the button stays where it is for every row: one with no way to go has it at rest for the buying or the taking
	string way = "trade.take";
	if (money) way = "trade.buy";
	if (less && !more)
	{
		way = "trade.give";
		if (money) way = "trade.sell";
	}
	TouchLib_Rest(view, way);
}

// The deal's money, weight and note as the game writes them; a weight the game gives no unit is a bare number beside
// the price, so it is left out.
string TouchTrade_Sub(aref game, aref deal)
{
	string sub = "";
	if (sti(game.money)) sub = TouchLib_Thousands(sti(deal.total));
	string weight = deal.weight;
	if (weight != "" && game.unit != "")
	{
		if (sub != "") sub += " · ";
		sub += TouchLib_Quantity(weight) + game.unit;
	}
	string note = deal.note;
	if (note == "") return sub;
	if (sub != "") sub += " · ";
	return sub + note;
}

void TouchTrade_Tap()
{
	aref ui = GetEventData();
	if (ui.screen != "trade") return;
	string id = GetEventData(), verb = GetEventData(), value = GetEventData();
	aref game;
	makearef(game, TouchTrade.game);
	if (id == "header-back") { TouchAdpTrade_Leave(ui); return; }
	if (id == "confirm-confirm" || id == "confirm-cancel")
	{
		if (!CheckAttribute(game, "question")) return; // answered since the frame the player tapped
		TouchTrade_Moved();
		TouchAdpTrade_Answer(ui, id == "confirm-confirm");
		UiHold();
		return;
	}
	if (id == "next") { TouchAdpTrade_Next(ui); return; }
	if (id == "deal-offer") { TouchAdpTrade_Offer(ui, sti(value)); UiHold(); return; }
	if (id == "deal-commit") { TouchAdpTrade_Commit(ui, sti(value)); UiHold(); return; }
	if (id == "header")
	{
		int sides = TouchLib_Count(game, "sides");
		TouchAdpTrade_Side(ui, TouchLib_StepTap(verb, sti(TouchTrade.current), sides, "the side"));
		UiHold();
		return;
	}
	if (id == "primary" && CheckAttribute(game, "best"))
	{
		if (!sti(game.best.can)) return;
		TouchTrade_Moved();
		TouchAdpTrade_TakeBest(ui);
		UiHold();
		return;
	}
	if (id == "primary")
	{
		if (!CheckAttribute(game, "takeAll")) UiError("trade: a primary tapped without best or take-all");
		TouchTrade.takeAll = game.takeAll.label == "";
		TouchTrade_Moved();
		TouchAdpTrade_TakeAll(ui);
		UiHold();
		return;
	}
	if (TouchLib_Action(id) >= 0) { TouchAdpTrade_Press(ui, TouchLib_Action(id)); return; }
	if (id != "goods") UiError("trade: no tap of " + id);
	if (verb == "info")
	{
		UiRead(TouchTrade.known.name, TouchTrade.known.text);
		return;
	}
	if (verb == "change" || verb == "commit") return; // the deal is not open yet
	if (verb == "sort")
	{
		aref sorting;
		makearef(sorting, TouchTrade.sort);
		TouchLib_SortTap(sorting, TouchLib_TapIndex(value, 4, "the goods column"));
		UiRebuild();
		return;
	}
	if (verb == "filter") { TouchTrade_Filter(ui, game, value); return; }
	// The row by its identity: the list may have changed since the frame the player tapped; a row gone ends the tap.
	int k = TouchLib_Find(game, "rows", "key", value);
	if (k < 0) return;
	aref row = TouchLib_Item(game, "rows", k);
	if (verb == "quick")
	{
		TouchTrade_Moved();
		TouchAdpTrade_Take(ui, k);
		UiHold();
		return;
	}
	bool open = false;
	if (CheckAttribute(game, "deal")) open = sti(game.deal.row) == k;
	if (open || !sti(row.can)) return;
	TouchTrade.opened = row.key;
	TouchAdpTrade_Deal(ui, k);
	UiHold();
}

void TouchTrade_Filter(aref ui, aref game, string value)
{
	if (!CheckAttribute(game, "tabs"))
	{
		TouchTrade.filter = TouchLib_TapIndex(value, 3, "the goods filter");
		UiRebuild();
		return;
	}
	int tab = TouchLib_Find(game, "tabs", "id", value);
	if (tab < 0) return; // the category tapped is no longer offered
	aref at = TouchLib_Item(game, "tabs", tab);
	if (!sti(at.can)) return;
	TouchTrade_Moved();
	TouchAdpTrade_Category(ui, tab);
}

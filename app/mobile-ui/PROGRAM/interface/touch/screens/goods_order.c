// SPDX-License-Identifier: GPL-3.0-only
// The purchase list (pack screen s-goods-order): per good of the list, what the ship carries and the standing order.
// The chosen row's amount stands in the dock; the amount set is the player's draft, which «Сохранить N» gives the game
// as the good's order and «Отмена» drops: a standing order is a setting, not a transfer. The switch of the contraband is
// a draft of the same button.

#event_handler("UiBuild", "TouchGoodsOrder_Build");
#event_handler("UiTap", "TouchGoodsOrder_Tap");

// The screen's state while its window is open: the good chosen (.open, its key), the draft {key, ship,
// value}, the contraband's (.bought: set to it) and the adapter's state of the last build in .game (the taps act on what that build showed).
object TouchGoodsOrder;
object TouchGoodsOrder_View;

void TouchGoodsOrder_Build()
{
	aref ui = GetEventData();
	if (ui.screen != "goods_order") return;
	if (UiFirst())
	{
		DeleteAttribute(&TouchGoodsOrder, "");
		TouchGoodsOrder.open = "";
	}
	aref game;
	makearef(game, TouchGoodsOrder.game);
	DeleteAttribute(game, "");
	TouchAdpGoodsOrder_State(ui, game);
	// The game's own amount window, opened by the game: its good is the open one, set there.
	int window = sti(game.window);
	if (window >= 0)
	{
		aref shown = TouchLib_Item(game, "rows", window);
		TouchGoodsOrder.open = shown.key;
	}
	// The first good stands chosen until another is, and after the chosen one is gone from the list.
	if (TouchLib_Find(game, "rows", "key", TouchGoodsOrder.open) < 0)
	{
		TouchGoodsOrder.open = "";
		if (TouchLib_Count(game, "rows") > 0)
		{
			aref first = TouchLib_Item(game, "rows", 0);
			TouchGoodsOrder.open = first.key;
		}
	}
	aref view;
	makearef(view, TouchGoodsOrder_View);
	DeleteAttribute(view, "");
	view.title = UiText("goods.title");
	TouchGoodsOrder_List(game, view);
	aref ships;
	makearef(ships, game.ships);
	TouchLib_Stepper(view, ships, sti(game.ship), sti(game.switch));
	TouchGoodsOrder_Contraband(game, view);
	TouchGoodsOrder_Primary(game, view);
	UiOn("header-back", "");
	UiShow(view);
}

// The draft of row `row` on the ship shown, else none.
bool TouchGoodsOrder_Drafted(aref game, aref row)
{
	if (!CheckAttribute(&TouchGoodsOrder, "draft")) return false;
	return TouchGoodsOrder.draft.key == row.key && sti(TouchGoodsOrder.draft.ship) == sti(game.ship);
}

// The amount a row shows: the draft set on it, else the game's order.
int TouchGoodsOrder_Amount(aref game, aref row)
{
	if (TouchGoodsOrder_Drafted(game, row)) return sti(TouchGoodsOrder.draft.value);
	return sti(row.order);
}

void TouchGoodsOrder_List(aref game, aref view)
{
	aref list;
	makearef(list, view.list);
	list.label = UiText("goods.good");
	view.chosen = "";
	view.deal = "";
	list.cols.c0.icon = "";
	list.cols.c0.label = UiText("goods.hold");
	list.cols.c1.icon = "";
	list.cols.c1.label = UiText("goods.order");
	aref rows;
	makearef(rows, list.rows);
	for (int k = 0; k < TouchLib_Count(game, "rows"); k++)
	{
		aref row = TouchLib_Item(game, "rows", k);
		aref at = TouchLib_Add(rows, "r");
		int amount = TouchGoodsOrder_Amount(game, row);
		at.id = row.key;
		at.name = row.name;
		TouchLib_Copy(at, "image", row, "image");
		at.cells.c0 = row.hold;
		if (row.hold == "") at.cells.c0 = "—";
		at.cells.c1 = amount;
		at.selected = row.key == TouchGoodsOrder.open;
		at.disabled = !sti(row.can);
		at.reason = row.reason;
		if (sti(at.selected)) TouchGoodsOrder_Chosen(row, amount, sti(game.window) >= 0, view);
	}
	if (GetAttributesNum(rows) == 0) list.rows = "";
	UiOn("goods", "row");
	UiOn("goods", "change");
	UiOn("goods", "commit");
}

// The chosen good in the dock with its amount. The game takes any order its window's field holds (only its arrows stop
// at a number of their own): the slider spans twice the larger of the order and what the ship carries, at least a
// thousand.
void TouchGoodsOrder_Chosen(aref row, int amount, bool window, aref view)
{
	view.chosen.id = row.key;
	view.chosen.name = row.name;
	view.chosen.text = "";
	view.chosen.described = true;
	view.chosen.facts = "";
	view.chosen.sides = "";
	aref chosen;
	makearef(chosen, view.chosen);
	TouchLib_Copy(chosen, "image", row, "image");
	if (row.hold != "") view.chosen.facts.f0.v = UiText("goods.hold") + " " + TouchLib_Thousands(sti(row.hold));
	int most = sti(row.order);
	if (row.hold != "" && sti(row.hold) > most) most = sti(row.hold);
	int top = (most * 2 + 99) / 100 * 100;
	if (top < 1000) top = 1000;
	object quantity = {value = amount, min = 0, max = top, label = UiText("goods.order"), summary = "-", all = false,
	                   disabled = window || !sti(row.can), reason = row.reason};
	aref deal;
	makearef(deal, view.deal);
	CopyAttributes(deal, &quantity);
}

void TouchGoodsOrder_Contraband(aref game, aref view)
{
	view.contraband = "";
	if (!CheckAttribute(game, "contraband")) return;
	view.contraband.label = game.contraband.label;
	view.contraband.on = TouchGoodsOrder_Bought(game);
	view.contraband.disabled = !sti(game.contraband.can);
	view.contraband.reason = game.contraband.reason;
	UiOn("contraband", "change");
}

// Whether contraband is bought: as set on the switch, else as the game holds it.
bool TouchGoodsOrder_Bought(aref game)
{
	if (CheckAttribute(&TouchGoodsOrder, "bought")) return sti(TouchGoodsOrder.bought);
	return sti(game.contraband.on);
}

bool TouchGoodsOrder_Switched(aref game)
{
	return CheckAttribute(game, "contraband") && TouchGoodsOrder_Bought(game) != sti(game.contraband.on);
}

// The chosen good's draft differs from the game's order.
bool TouchGoodsOrder_Changed(aref game)
{
	int k = TouchLib_Find(game, "rows", "key", TouchGoodsOrder.open);
	if (k < 0 || sti(game.window) >= 0) return false;
	aref row = TouchLib_Item(game, "rows", k);
	return TouchGoodsOrder_Amount(game, row) != sti(row.order);
}

void TouchGoodsOrder_Drop()
{
	DeleteAttribute(&TouchGoodsOrder, "draft");
	DeleteAttribute(&TouchGoodsOrder, "bought");
}

// «Сохранить» with «Отмена» beside it while something set differs from what the game holds, with the amount of a good's
// order when that is what differs; else at rest.
void TouchGoodsOrder_Primary(aref game, aref view)
{
	view.actions = "";
	TouchLib_Rest(view, "goods.save");
	bool changed = TouchGoodsOrder_Changed(game);
	if (!changed && !TouchGoodsOrder_Switched(game)) return;
	object primary = {label = UiText("goods.save"), sub = "", disabled = false, reason = "", busy = UiPending("primary")};
	if (changed)
	{
		aref row = TouchLib_Item(game, "rows", TouchLib_Find(game, "rows", "key", TouchGoodsOrder.open));
		primary.label = primary.label + " " + TouchLib_Thousands(TouchGoodsOrder_Amount(game, row));
		primary.disabled = !sti(row.can);
		primary.reason = row.reason;
	}
	aref at;
	makearef(at, view.primary);
	CopyAttributes(at, &primary);
	UiOn("primary", "");
	object cancel = {can = true, reason = ""};
	aref actions;
	makearef(actions, view.actions);
	TouchLib_Button(actions, "deal-cancel", UiText("common.cancel"), "secondary", &cancel);
}

void TouchGoodsOrder_Tap()
{
	aref ui = GetEventData();
	if (ui.screen != "goods_order") return;
	string id = GetEventData(), verb = GetEventData(), value = GetEventData();
	aref game;
	makearef(game, TouchGoodsOrder.game);
	if (id == "header-back") { TouchGoodsOrder_Back(ui, game); return; }
	if (id == "header")
	{
		TouchGoodsOrder.open = "";
		TouchGoodsOrder_Drop();
		TouchAdpGoodsOrder_Ship(ui, TouchLib_StepTap(verb, sti(game.ship), TouchLib_Count(game, "ships"), "the ship"));
		UiHold();
		return;
	}
	if (id == "contraband") { TouchGoodsOrder.bought = value == "1"; UiRebuild(); return; }
	if (id == "deal-cancel") { TouchGoodsOrder_Drop(); UiRebuild(); return; }
	int k = TouchLib_Find(game, "rows", "key", TouchGoodsOrder.open);
	if (id == "primary")
	{
		if (UiPending("primary")) return; // saved, the game's answer not drawn yet
		bool changed = TouchGoodsOrder_Changed(game), switched = TouchGoodsOrder_Switched(game);
		if (!changed && !switched) UiError("goods order: a save with nothing set");
		if (switched) TouchAdpGoodsOrder_Contraband(ui, TouchGoodsOrder_Bought(game));
		if (changed) TouchAdpGoodsOrder_Order(ui, k, sti(TouchGoodsOrder.draft.value));
		UiHold();
		return;
	}
	if (id != "goods") UiError("goods order: no tap of " + id);
	if (verb == "change" || verb == "commit")
	{
		if (k < 0) UiError("goods order: an amount set with no good chosen");
		TouchGoodsOrder.draft.key = TouchGoodsOrder.open;
		TouchGoodsOrder.draft.ship = game.ship;
		TouchGoodsOrder.draft.value = UiAmount(value, "the order");
		UiRebuild();
		return;
	}
	// The row by its identity: a row gone since the frame tapped ends the tap.
	if (value == TouchGoodsOrder.open || TouchLib_Find(game, "rows", "key", value) < 0) return;
	DeleteAttribute(&TouchGoodsOrder, "draft");
	TouchGoodsOrder.open = value;
	UiRebuild();
}

// Back closes the game's amount window it opened itself, then drops what was set, then leaves.
void TouchGoodsOrder_Back(aref ui, aref game)
{
	if (sti(game.window) >= 0) { TouchAdpGoodsOrder_Close(ui); UiHold(); return; }
	bool set = TouchGoodsOrder_Changed(game) || TouchGoodsOrder_Switched(game);
	TouchGoodsOrder_Drop();
	if (set) { UiRebuild(); return; }
	TouchAdpGoodsOrder_Leave(ui);
}

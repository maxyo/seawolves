// SPDX-License-Identifier: GPL-3.0-only
// The trade windows (chests and bodies, the storage, the store, the smugglers, the cannons, the items trade): the goods
// table TABLE_LIST with the columns of the binding's data, the amount window QTY_*, the side switch and the place's
// buttons. A window that lists the other side's goods in a list of its own names it in data.second (node and its
// columns, as data's): a good of both lists is one row. Implements contracts/trade.c.

// The game's step a deal is at while the screen waits for the answer: "open" (row key's window comes a frame after
// its selection; `side`: a switch waiting for it), "quick" (then all of their stack is taken), "whole" (all of it is set, its OK comes), "again" (a confirmed
// deal closed key's window: it opens again), "side" (the switch binds a frame after the selector moved to `side`),
// "settle" (its rows come the frame after; the goods `name` that were open open again).
object TouchLegTrade;

void TouchLegTrade_Step(string step, string key, string name, int side)
{
	object at = {step = step, key = key, name = name, side = side};
	CopyAttributes(&TouchLegTrade, &at);
}

// The good or item of a row of list `node`: the game keeps it beside the row it shows (GameInterface.<node>.tr<n>.index).
int TouchLegTrade_Good(string node, aref row)
{
	string tr = "tr" + (sti(row.index) + 1);
	if (!CheckAttribute(&GameInterface, node + "." + tr + ".index"))
		UiError("trade: the game's list " + node + " has no good for its row " + tr);
	return sti(GameInterface.(node).(tr).index);
}

// The last State's rows in the game's lists: rows.r<k>.{own, theirs (the row's position in TABLE_LIST and in the
// second list, -1 none), good}.
object TouchLegTrade_Lists;

aref TouchLegTrade_At(int k)
{
	return TouchLib_Item(&TouchLegTrade_Lists, "rows", k);
}

// The list a deal on row k is opened in: ours where the good is in it, else the second.
bool TouchLegTrade_InOwn(int k)
{
	aref at = TouchLegTrade_At(k);
	return sti(at.own) >= 0;
}

string TouchLegTrade_Node(aref ui, int k)
{
	if (TouchLegTrade_InOwn(k)) return "TABLE_LIST";
	return ui.data.second.node;
}

aref TouchLegTrade_Columns(aref ui, int k)
{
	aref columns;
	if (TouchLegTrade_InOwn(k)) makearef(columns, ui.data);
	else makearef(columns, ui.data.second);
	return columns;
}

int TouchLegTrade_Position(int k)
{
	aref at = TouchLegTrade_At(k);
	if (sti(at.own) >= 0) return sti(at.own);
	return sti(at.theirs);
}

aref TouchLegTrade_Row(aref ui, int k)
{
	return TouchLib_Item(ui, "model." + TouchLegTrade_Node(ui, k) + ".rows", TouchLegTrade_Position(k));
}

string TouchLegTrade_Key(aref ui, int k)
{
	aref row = TouchLegTrade_Row(ui, k);
	return row.id;
}

string TouchLegTrade_Name(aref ui, int k)
{
	aref columns = TouchLegTrade_Columns(ui, k);
	return TouchLegLib_Cell(TouchLegTrade_Row(ui, k), sti(columns.name));
}

// The window's deals have prices: a list of it has a price column.
bool TouchLegTrade_Money(aref data)
{
	if (sti(data.buy) >= 0 || sti(data.sell) >= 0) return true;
	if (!CheckAttribute(data, "second")) return false;
	return sti(data.second.buy) >= 0 || sti(data.second.sell) >= 0;
}

// What the other side holds of row k, as its list writes it.
int TouchLegTrade_Theirs(aref ui, int k)
{
	aref at = TouchLegTrade_At(k);
	if (sti(at.theirs) >= 0)
	{
		aref row = TouchLib_Item(ui, "model." + ui.data.second.node + ".rows", sti(at.theirs));
		return TouchLegLib_Amount(row, sti(ui.data.second.other), "the other amount column");
	}
	if (sti(ui.data.other) < 0) return 0;
	return TouchLegLib_Amount(TouchLegTrade_Row(ui, k), sti(ui.data.other), "the other amount column");
}

// What our side holds of row k; of a good only the second list has, none or what our list says unseen (Hidden).
int TouchLegTrade_Ours(aref ui, int k)
{
	if (!TouchLegTrade_InOwn(k))
	{
		aref at = TouchLegTrade_At(k);
		return sti(at.hidden);
	}
	return TouchLegLib_Amount(TouchLegTrade_Row(ui, k), sti(ui.data.own), "the own amount column");
}

// k of the row the game's lists have selected, -1 none.
int TouchLegTrade_Selected()
{
	for (int k = 0; k < TouchLib_Count(&TouchLegTrade_Lists, "rows"); k++)
		if (CheckAttribute(&TouchLegTrade_Lists, "rows.r" + k + ".selected")) return k;
	return -1;
}

// k of the row the amount window is open on, -1 none: the game opens it on the selected row and keeps it selected.
// A window whose binding sets data.panel shows its amount window from its start and fills it for whatever row gets
// selected (Caribbean Legend's store and cannons select their first row in a later frame): with no row selected yet no
// deal is open there; elsewhere a window on no row is a state the game never has.
int TouchLegTrade_Open(aref ui)
{
	aref model = TouchLegLib_Model(ui);
	if (!TouchLegLib_Window(model)) return -1;
	int k = TouchLegTrade_Selected();
	if (k >= 0) return k;
	if (!TouchLegTrade_Panel(ui)) UiError("trade: the amount window is open on no row of the game's lists");
	return -1;
}

// The binding's data.panel: the amount window is a part of the game's window.
bool TouchLegTrade_Panel(aref ui)
{
	if (!CheckAttribute(ui, "data.panel")) return false;
	return sti(ui.data.panel);
}

// The amount window closes by itself. A panel has nothing to close: where the game still shows its cancel (Caribbean
// Legend's items exchange), that button leaves the whole window.
bool TouchLegTrade_Closes(aref ui, aref model)
{
	return !TouchLegTrade_Panel(ui) && CheckAttribute(model, "QTY_CANCEL_BUTTON");
}

// A row's trade type: its store's TradeType of the row's good (store.c's refStore, a global of the open interface),
// named by the binding's data.types.t<type>.{word (a string key), tone, profit}; a type it does not name is plain.
void TouchLegTrade_Type(aref types, aref row, aref out)
{
	string good = Goods[TouchLegTrade_Good("TABLE_LIST", row)].name;
	string slot = "t" + UiGameInt("refStore.Goods." + good + ".TradeType");
	if (!CheckAttribute(types, slot)) return;
	aref type;
	makearef(type, types.(slot));
	out.type.word = UiText(type.word);
	out.type.tone = type.tone;
	out.type.profit = type.profit;
}

// The game's goods text ends with a line of the good's weight, known by `mark`; the screen shows the weight and what
// the figures are for itself, so that line goes.
string TouchLegTrade_WithoutLine(string text, string mark)
{
	if (mark == "") return text;
	string out = "";
	int begin = 0;
	int size = strlen(text);
	while (begin <= size)
	{
		int end = findSubStr(text, TouchLib_Newline(), begin);
		if (end < 0) end = size;
		string line = TouchLib_Cut(text, begin, end);
		if (findSubStr(line, mark, 0) < 0)
		{
			if (out != "") out += TouchLib_Newline();
			out += line;
		}
		begin = end + 1;
	}
	int last = strlen(out) - 1;
	while (last >= 0 && findSubStr(TouchLib_LineEnds(), strcut(out, last, last), 0) >= 0) last--;
	return TouchLib_Cut(out, 0, last + 1);
}

// The weight of what a row's figures are for: a pack of goods as the game counts it, or one of the game's items (the
// row's index is its Items[] entry; "" for one that weighs nothing, such as gold, whose weight the game writes as "-").
string TouchLegTrade_PieceWeight(aref data, aref columns, string node, aref row, aref at)
{
	if (sti(columns.packWeight) >= 0) return UiOneLine(TouchLegLib_Cell(row, sti(columns.packWeight)));
	if (sti(data.goods)) return TouchAdpCargoWeight_Of(TouchLegTrade_Good(node, row), sti(at.pack));
	if (!sti(data.items)) return "";
	int item = TouchLegTrade_Good(node, row);
	if (!CheckAttribute(&Items[item], "Weight")) UiError("trade: the game's item " + item + " has no weight");
	float weight = stf(Items[item].Weight);
	if (weight <= 0.0) return "";
	return Sprintf("%.2g", weight);
}

void TouchLegTrade_Rows(aref data, aref model, aref out)
{
	DeleteAttribute(&TouchLegTrade_Lists, "");
	bool second = CheckAttribute(data, "second");
	aref list;
	makearef(list, out.rows);
	object goods; // g<good>: k of its row
	// an empty list is one widget without rows: its heads still name the sides
	if (CheckAttribute(model, "TABLE_LIST.rows")) TouchLegTrade_List(data, data, "TABLE_LIST", model, list, &goods);
	if (second)
	{
		aref columns;
		makearef(columns, data.second);
		if (CheckAttribute(model, columns.node + ".rows")) TouchLegTrade_List(data, columns, columns.node, model, list, &goods);
		TouchLegTrade_OneSelected(list);
		if (CheckAttribute(data, "unseen")) TouchLegTrade_Hidden(data, list);
	}
}

// A window that does not show our list (the binding's data.unseen, Caribbean Legend's search of a body): the game fills
// it all the same, and its amount window counts from what it says.
void TouchLegTrade_Hidden(aref data, aref list)
{
	string cell = "td" + (sti(data.own) + 1);
	string good;
	object held; // g<good>: what we hold of it, as the game writes it
	for (int n = 1; CheckAttribute(&GameInterface, "TABLE_LIST.tr" + n + ".index"); n++)
	{
		string tr = "tr" + n;
		good = "g" + GameInterface.TABLE_LIST.(tr).index;
		held.(good) = GameInterface.TABLE_LIST.(tr).(cell).str;
	}
	for (int k = 0; k < TouchLib_Count(&TouchLegTrade_Lists, "rows"); k++)
	{
		aref place = TouchLegTrade_At(k);
		good = "g" + place.good;
		if (!CheckAttribute(&held, good)) continue;
		aref row = GetAttributeN(list, k);
		row.ownText = held.(good);
		row.own = UiAmount(row.ownText, "the own amount column");
		place.hidden = row.own;
	}
}

// Caribbean Legend selects the first row of both lists on a change of section or person: the row its amount window
// moves is the one of its current good.
void TouchLegTrade_OneSelected(aref list)
{
	int first = TouchLegTrade_Selected();
	int current = first;
	int several = 0;
	int k;
	aref at;
	for (k = 0; k < TouchLib_Count(&TouchLegTrade_Lists, "rows"); k++)
	{
		at = TouchLegTrade_At(k);
		if (!CheckAttribute(at, "selected")) continue;
		several++;
		if (several > 1 && sti(at.good) == UiGameInt("iCurGoodsIdx")) current = k;
	}
	if (several < 2) return;
	for (k = first; k < TouchLib_Count(&TouchLegTrade_Lists, "rows"); k++)
	{
		at = TouchLegTrade_At(k);
		if (k == current || !CheckAttribute(at, "selected")) continue;
		DeleteAttribute(at, "selected");
		at = GetAttributeN(list, k);
		at.selected = false;
	}
}

// The rows of list `node` by its `columns` (data's keys): a good a row already holds adds its figures to that row.
void TouchLegTrade_List(aref data, aref columns, string node, aref model, aref list, aref goods)
{
	bool own = node == "TABLE_LIST";
	aref rows;
	makearef(rows, model.(node).rows);
	aref headers;
	makearef(headers, model.(node).headers);
	aref types;
	makearef(types, data.types);
	aref places;
	makearef(places, TouchLegTrade_Lists.rows);
	for (int n = 0; n < GetAttributesNum(rows); n++)
	{
		aref row = GetAttributeN(rows, n);
		string good = "g" + TouchLegTrade_Good(node, row);
		aref at;
		aref place;
		if (!own && CheckAttribute(goods, good))
		{
			at = GetAttributeN(list, sti(goods.(good)));
			place = TouchLegTrade_At(sti(goods.(good)));
		}
		else
		{
			goods.(good) = GetAttributesNum(list);
			place = TouchLib_Add(places, "r");
			place.own = -1;
			place.theirs = -1;
			place.hidden = 0;
			place.good = TouchLegTrade_Good(node, row);
			at = TouchLegTrade_Fresh(data, columns, node, headers, row, list);
			if (GetAttributesNum(types) > 0) TouchLegTrade_Type(types, row, at);
		}
		if (own) place.own = n;
		else place.theirs = n;
		TouchLegTrade_Amounts(columns, row, at);
		if (row.value == "1")
		{
			at.selected = true;
			place.selected = true;
		}
	}
}
// A new row of `list` from `row` of list `node`: what it is (name, picture, pack, weight, further columns); its figures
// come from each list that holds it.
aref TouchLegTrade_Fresh(aref data, aref columns, string node, aref headers, aref row, aref list)
{
	aref at = TouchLib_Add(list, "r");
	object fresh = {key = row.id, name = TouchLegLib_Cell(row, sti(columns.name)), own = 0, other = 0, ownText = "",
	                otherText = "", buyText = "", sellText = "", can = false, reason = row.reason, selected = false,
	                pack = 1};
	CopyAttributes(at, &fresh);
	// a window that moves packs without writing how much one holds: the good's own pack
	if (CheckAttribute(columns, "packs") && !CheckAttribute(row, "cells.c" + columns.pack))
		at.pack = sti(Goods[TouchLegTrade_Good(node, row)].Units);
	else if (sti(columns.pack) >= 0) at.pack = UiAmount(TouchLegLib_Cell(row, sti(columns.pack)), "the pack column");
	at.weight = TouchLegTrade_PieceWeight(data, columns, node, row, at);
	if (sti(data.goods)) at.weight = at.weight + TouchAdpCargoWeight_Unit();
	aref image;
	makearef(image, at.image);
	TouchLegLib_Picture(row, sti(columns.name), image);
	aref about;
	makearef(about, at.about);
	TouchLegTrade_About(columns, headers, row, about);
	return at;
}

// The figures list `row` writes of its good into `at`: the amounts and prices its `columns` have.
void TouchLegTrade_Amounts(aref columns, aref row, aref at)
{
	if (sti(columns.own) >= 0)
	{
		at.ownText = TouchLegLib_Cell(row, sti(columns.own));
		at.own = TouchLegLib_Amount(row, sti(columns.own), "the own amount column");
	}
	if (sti(columns.other) >= 0)
	{
		at.otherText = TouchLegLib_Cell(row, sti(columns.other));
		at.other = TouchLegLib_Amount(row, sti(columns.other), "the other amount column");
	}
	if (sti(columns.buy) >= 0)
	{
		at.buyText = TouchLegLib_Cell(row, sti(columns.buy));
		if (UiHasAmount(at.buyText)) at.buy = UiAmount(at.buyText, "the price column");
	}
	if (sti(columns.sell) >= 0)
	{
		at.sellText = TouchLegLib_Cell(row, sti(columns.sell));
		if (UiHasAmount(at.sellText)) at.sell = UiAmount(at.sellText, "the price column");
	}
	if (CheckAttribute(row, "offers.activate") || CheckAttribute(row, "offers.select")) at.can = true;
}

// The game's further columns of a row as "caption value" (the cannons' range, damage and reload): the binding's
// data.details, none without it.
void TouchLegTrade_About(aref data, aref headers, aref row, aref about)
{
	if (!CheckAttribute(data, "details")) return;
	aref details;
	makearef(details, data.details);
	for (int i = 0; i < GetAttributesNum(details); i++)
	{
		aref detail = GetAttributeN(details, i);
		int column = sti(GetAttributeValue(detail));
		string cell = TouchLegLib_Cell(row, column);
		if (cell == "") continue;
		aref said = TouchLib_Add(about, "a");
		said.text = UiOneLine(headers.("c" + column)) + " " + TouchLib_Multiplier(cell); // no-break: a figure stays with its caption
	}
}

// Our short words of the game's category tabs by position (the binding's data).
aref TouchLegTrade_Words(aref ui)
{
	aref words;
	makearef(words, ui.data.tabs);
	return words;
}

string TouchLegTrade_Buttons[2] = {"DELBODY_BUTTON", "SKULL_BUTTON"};
// Those that move the goods of the whole list at once.
string TouchLegTrade_Whole[5] = {"SELL_ALL_BUTTON", "SELL_GOODS_BUTTON", "LOOT_ALL_BUTTON", "LOOT_GOODS_BUTTON",
                                 "DROP_ITEMS_BUTTON"};

// The place's buttons, and its take-all: a chest's is hidden by the game, and the engine runs it in one script call.
void TouchLegTrade_Places(aref data, aref model, aref out)
{
	bool locked = CheckAttribute(data, "locks") && CheckAttribute(model, "QTY_CANCEL_BUTTON") && UiOffers("QTY_CANCEL_BUTTON", "press");
	aref buttons;
	makearef(buttons, out.buttons);
	for (int i, string node: TouchLegTrade_Buttons)
		if (CheckAttribute(model, node)) TouchLegTrade_Button(model, node, buttons, false, locked);
	for (int w, string whole: TouchLegTrade_Whole)
		if (CheckAttribute(model, whole)) TouchLegTrade_Button(model, whole, buttons, true, locked);
	string all = "GETALL_BUTTON";
	if (!CheckAttribute(model, all)) all = "ANDROID_TAKE_ALL";
	if (!CheckAttribute(model, all)) return;
	aref take;
	makearef(take, out.takeAll);
	take.node = all;
	TouchLegTrade_Unlock(model, all, take, locked);
	if (all != "GETALL_BUTTON") take.label = "";
}

// A button of the window. Caribbean Legend's chests and bodies lock theirs while the amount window is open (the
// binding's data.locks): `locked`, a press closes that window first (Press, TakeAll), so the button is there to be used.
void TouchLegTrade_Unlock(aref model, string node, aref at, bool locked)
{
	TouchLegLib_Button(model, node, at);
	if (!locked) return;
	at.can = true;
	at.reason = "";
}

void TouchLegTrade_Button(aref model, string node, aref buttons, bool whole, bool locked)
{
	aref at = TouchLib_Add(buttons, "b");
	at.node = node;
	at.whole = whole;
	at.supplies = node == "SELL_ALL_BUTTON"; // the game's other sale leaves the ship her supplies
	TouchLegTrade_Unlock(model, node, at, locked);
	// Caribbean Legend's «Сбросить» of a chest puts there every item of ours the chest already holds some of
	if (node == "DROP_ITEMS_BUTTON") at.label = UiText("trade.put_same");
}

// What the line under the list is about: the games write it of the chosen good, one the ship lives on.
string TouchLegTrade_FootOf()
{
	int k = TouchLegTrade_Selected();
	if (k < 0) return "food";
	aref at = TouchLegTrade_At(k);
	object supplies = {Food = "food", Rum = "rum", Medicament = "medicine"};
	string good = Goods[sti(at.good)].name;
	if (!CheckAttribute(&supplies, good)) return "food";
	return supplies.(good);
}

// The header's figures as the game writes them: what we carry ("Трюм:\n189 / 199", during a deal the game's figure
// after it), the place's load, else the storage's named by the place or by its own caption ("Склад", its figure in the
// caption or in STORAGE_CAPACITY; another ship's by its STORE_NAME), and our money, which a window without prices has no
// room for beside both loads. figures.f<k>.{kind
// ("carry", "place", "purse"), label, value, currency (purse: the string key of what is paid, "" money)}.
void TouchLegTrade_Figures(aref data, aref model, aref out)
{
	aref figures;
	makearef(figures, out.figures);
	object figure;
	string load = TouchLegLib_Label(model, "CAPACITY");
	if (CheckAttribute(data, "carry")) load = TouchLegTrade_Written(model, data.carry);
	if (TouchLib_Figure(load, &figure)) TouchLegTrade_Figure(figures, "carry", "", figure.value);
	// a person's load has its limit, a chest's is a bare weight that limits nothing
	string held = "";
	if (CheckAttribute(data, "held")) held = TouchLegTrade_Written(model, data.held);
	if (findSubStr(held, "/", 0) >= 0 && TouchLib_Figure(held, &figure))
	{
		TouchLegTrade_Figure(figures, "place", UiText("trade.theirs"), figure.value);
		return;
	}
	string place = UiOneLine(TouchLegLib_Label(model, "STORE_CAPACITY"));
	bool placed = TouchLib_Figure(place, &figure);
	if (placed)
	{
		if (figure.label == "") figure.label = UiOneLine(TouchLegLib_Label(model, "STORE_NAME"));
	}
	else
	{
		string storage = TouchLegLib_Label(model, "STORAGE_INFO");
		placed = TouchLib_Figure(storage, &figure);
		if (!placed)
		{
			placed = TouchLib_Figure(TouchLegLib_Label(model, "STORAGE_CAPACITY"), &figure);
			figure.label = UiOneLine(storage);
		}
		if (place != "") figure.label = place;
	}
	if (placed) TouchLegTrade_Figure(figures, "place", figure.label, figure.value);
	object purse;
	if (placed && !TouchLegTrade_Money(data) && TouchLib_Count(out, "figures") > 1) return;
	if (!TouchLegLib_Purse(model, &purse)) return;
	aref at = TouchLegTrade_Figure(figures, "purse", "", purse.value);
	at.currency = purse.currency;
}

// What the window writes in a text node, or beside its nodes in one of the game's own strings (GameInterface.strings).
string TouchLegTrade_Written(aref model, string name)
{
	if (CheckAttribute(model, name)) return TouchLegLib_Label(model, name);
	if (!CheckAttribute(&GameInterface, "strings." + name)) return "";
	return GameInterface.strings.(name);
}

aref TouchLegTrade_Figure(aref figures, string kind, string label, string value)
{
	aref at = TouchLib_Add(figures, "f");
	at.kind = kind;
	at.label = label;
	at.value = value;
	return at;
}

string TouchLegTrade_ItemText(int k)
{
	aref at = TouchLegTrade_At(k);
	return TouchAdpItemText_Of(sti(at.good));
}

void TouchLegTrade_Deal(aref data, aref model, int open, aref out)
{
	aref row = TouchLib_Item(out, "rows", open);
	object deal = {row = open, edit = UiOffers(TouchLegLib_Edit(model), "edit"), confirm = false, reason = "",
	               title = TouchLegLib_Label(model, "QTY_CAPTION"),
	               text = TouchLegLib_MarkedText(model, "QTY_GOODS_INFO")};
	if (sti(data.goods))
	{
		aref place = TouchLegTrade_At(open);
		deal.text = TouchLegTrade_WithoutLine(deal.text, TouchAdpCargoWeight_Line(sti(place.good), sti(row.pack)));
	}
	// a window without room for it does not say what the item is
	if (sti(data.items) && !CheckAttribute(model, "QTY_GOODS_INFO")) deal.text = TouchLegTrade_ItemText(open);
	string ok = TouchLegLib_Ok(model);
	if (ok != "")
	{
		deal.confirm = UiOffers(ok, "press");
		deal.reason = model.(ok).reason;
	}
	aref at;
	makearef(at, out.deal);
	CopyAttributes(at, &deal);
	at.kind = "";
	if (CheckAttribute(data, "kinds"))
	{
		aref kinds;
		makearef(kinds, data.kinds);
		at.kind = TouchLegTrade_Kinds(model, kinds);
	}
	if (CheckAttribute(data, "stats")) TouchLegLib_Figures(model, data.stats, at);
	TouchLegTrade_Answer(data, model, row, at);
	TouchLegLib_Reached(model, row.key, at);
	at.more = "";
	at.less = "";
}

// Nothing more fits a load "502 / 270" (the last figure `kind` of the header; false where the window shows none): it is
// full, or has no more room than one pack takes.
bool TouchLegTrade_Full(aref out, string kind, float room)
{
	int k = TouchLib_Find(out, "figures", "kind", kind);
	if (k < 0) return false;
	aref figure = TouchLib_Item(out, "figures", k);
	string load = figure.value;
	int slash = findSubStr(load, "/", 0);
	if (slash < 0) return false;
	return TouchLib_Last(load) - TouchLib_Last(TouchLib_Cut(load, 0, slash)) <= room;
}

// Why the open deal goes no further than it has, each way, by the figures the window itself shows (out.deal.more,
// .less; "" where that side has nothing left, which needs no words): the game only turns an amount down.
void TouchLegTrade_Reasons(aref out)
{
	aref row = TouchLib_Item(out, "rows", sti(out.deal.row));
	int amount = sti(out.deal.amount);
	bool money = sti(out.money);
	string room = "trade.no_carry";
	if (sti(out.weighs)) room = "trade.no_room";
	float pack = TouchLib_Last(row.weight);
	int purse = TouchLib_Find(out, "figures", "kind", "purse");
	if (sti(row.other) > amount)
	{
		string more = "trade.limit";
		if (TouchLegTrade_Full(out, "carry", pack)) more = room;
		if (money && CheckAttribute(row, "buy") && purse >= 0)
		{
			aref ours = TouchLib_Item(out, "figures", purse);
			int left = UiAmount(ours.value, "our money");
			if (amount > 0) left -= sti(out.deal.total);
			if (left < sti(row.buy)) more = "trade.no_money";
		}
		if (TouchLegTrade_Full(out, "carry", 0.0)) more = room;
		if (money && !CheckAttribute(row, "buy")) more = "trade.no_buy";
		out.deal.more = UiText(more);
	}
	if (sti(row.own) + amount > 0)
	{
		string less = "trade.limit";
		if (TouchLegTrade_Full(out, "place", pack)) less = "trade.no_room_there";
		else if (CheckAttribute(out, "deal.give") && sti(out.deal.give) == 0) less = "trade.no_give";
		if (money && !CheckAttribute(row, "sell")) less = "trade.no_sell";
		out.deal.less = UiText(less);
	}
}

// What the window says the item is: its nodes <prefix>1<suffix>, <prefix>2<suffix>…, a word each, as one line (commas: it wraps in a
// narrow dock, and a line ends with a comma, not with a dot).
string TouchLegTrade_Kinds(aref model, aref kinds)
{
	string line = "";
	for (int k = 1; CheckAttribute(model, kinds.prefix + k + kinds.suffix); k++)
	{
		string word = TouchLib_Trim(UiOneLine(TouchLegLib_Label(model, kinds.prefix + k + kinds.suffix)));
		if (word == "") continue;
		if (line != "") line += ", ";
		line += word;
	}
	return line;
}

// What the game's window holds now, as its ChangeQTY_EDIT has clamped and counted it: our side after the deal
// (QTY_INFO_SHIP_QTY), and its result (QTY_Result, empty while nothing is set): in a store "Деньги 25, вес 5 ц", in a
// window without money (a looted town) "Вес 5 ц".
void TouchLegTrade_Answer(aref data, aref model, aref row, aref deal)
{
	if (!CheckAttribute(model, "QTY_INFO_SHIP_QTY")) UiError("trade: the amount window has no QTY_INFO_SHIP_QTY");
	deal.amount = UiAmount(model.QTY_INFO_SHIP_QTY.label, "QTY_INFO_SHIP_QTY") - sti(row.own);
	deal.total = 0;
	deal.weight = "";
	deal.note = "";
	string result = TouchLegLib_Label(model, "QTY_Result");
	if (!UiHasAmount(result)) return;
	int from = 0;
	if (TouchLegTrade_Money(data))
	{
		deal.total = UiAmount(result, "QTY_Result");
		from = findSubStr(result, ",", 0);
		if (from < 0) UiError("trade: no weight in the game's deal result '" + result + "'");
	}
	int digit = TouchLib_FindDigit(result, from, true);
	if (digit < 0) UiError("trade: no weight in the game's deal result '" + result + "'");
	int end = digit;
	if (digit > 0 && strcut(result, digit - 1, digit - 1) == "<") digit--; // "<1"
	while (end < strlen(result) && findSubStr("0123456789.", strcut(result, end, end), 0) >= 0) end++;
	deal.weight = TouchLib_Cut(result, digit, end);
}

// Looting a town (ColonyCapture.c): «take the most valuable» fills the hold with the goods worth most per cwt first.
// The order is ours (the ANDROID_LOOT cost of a pack by the game's pack weight); the amounts are the game's: of each
// good what its GetGoodQuantityByWeight fits in the room left, weighing what its GetGoodWeightByType says, the room
// being the hold's figures. The plan goes to the game's own amount window, good by good (ANDROID_LOOT, xinterface),
// which clamps each. best.{label ("" ours), weight (what the plan fills), can, reason}.
object TouchLegTrade_Best; // .plan: the last State's, "<tr>=<amount>,…"

void TouchLegTrade_Loot(aref ui, aref model, aref out)
{
	TouchLegTrade_Best.plan = "";
	object best = {label = "", weight = "", can = false, reason = UiText("trade.no_room")};
	int room = TouchLegTrade_Room(model);
	object costs;
	if (CheckAttribute(model, "ANDROID_LOOT.rows"))
	{
		aref facts;
		makearef(facts, model.ANDROID_LOOT.rows);
		for (int f = 0; f < GetAttributesNum(facts); f++)
		{
			aref fact = GetAttributeN(facts, f);
			costs.(fact.id) = fact.context.cost;
		}
	}
	else
	{
		if (TouchLib_Count(out, "rows") > 0) UiError("trade: the town's goods have no ANDROID_LOOT values");
		best.reason = UiText("items.unavailable");
	}
	object ranked;
	for (int k = 0; k < TouchLib_Count(out, "rows"); k++)
	{
		aref row = TouchLib_Item(out, "rows", k);
		aref cells = TouchLegTrade_Row(ui, k);
		string tr = "tr" + (sti(cells.index) + 1);
		float pack = UiNumber(TouchLegLib_Cell(cells, sti(ui.data.packWeight)), "the pack weight column");
		// android_hero.c AndroidLootValues gives every listed good its cost
		if (!CheckAttribute(&costs, tr)) UiError("trade: the town's good of " + tr + " has no ANDROID_LOOT cost");
		if (sti(row.other) <= 0 || pack <= 0.0) continue;
		aref at = TouchLib_Add(&ranked, "r");
		at.k = k;
		at.worth = makeint(UiNumber(costs.(tr), "an ANDROID_LOOT cost") * 100.0 / pack);
	}
	UiOrder(&ranked, "worth", true);
	int weight = 0;
	for (int n = 0; n < GetAttributesNum(&ranked); n++)
	{
		aref pick = GetAttributeN(&ranked, n);
		row = TouchLib_Item(out, "rows", sti(pick.k));
		cells = TouchLegTrade_Row(ui, sti(pick.k));
		int good = TouchLegTrade_Good("TABLE_LIST", cells);
		int amount = GetGoodQuantityByWeight(good, room);
		if (amount > sti(row.other)) amount = sti(row.other);
		if (amount <= 0) continue; // not a pack of it fits: a lighter good further down may
		int moved = GetGoodWeightByType(good, amount);
		room -= moved;
		weight += moved;
		if (TouchLegTrade_Best.plan != "") TouchLegTrade_Best.plan = TouchLegTrade_Best.plan + ",";
		TouchLegTrade_Best.plan = TouchLegTrade_Best.plan + (sti(cells.index) + 1) + "=" + amount;
	}
	if (TouchLegTrade_Best.plan != "")
	{
		best.weight = weight;
		best.can = true; // the facts are read only: the engine takes the plan by their node
		best.reason = "";
	}
	aref at;
	makearef(at, out.best);
	CopyAttributes(at, &best);
}

// What the hold still takes by the game's figures "Трюм:\n201 / 240"; -1 unknown.
int TouchLegTrade_Room(aref model)
{
	object figure;
	if (!TouchLib_Figure(TouchLegLib_Label(model, "CAPACITY"), &figure)) return -1;
	string value = figure.value;
	int slash = findSubStr(value, "/", 0);
	if (slash < 0) return -1;
	int room = UiAmount(TouchLib_Cut(value, slash + 1, strlen(value)), "the hold's capacity") -
	           UiAmount(TouchLib_Cut(value, 0, slash), "the hold's load");
	if (room < 0) return 0;
	return room;
}

// To Each His Own keeps the money row in every tab: it strays into one that lists what a side holds when that side
// has none, and into one of other things (the binding's strays.<tab>: "own", "other", "any").
void TouchLegTrade_Strays(aref data, aref out)
{
	for (int t = 0; t < TouchLib_Count(out, "tabs"); t++)
	{
		aref tab = TouchLib_Item(out, "tabs", t);
		if (!sti(tab.selected) || !CheckAttribute(data, "strays." + tab.id)) continue;
		string side = data.strays.(tab.id);
		for (int k = 0; k < TouchLib_Count(out, "rows"); k++)
		{
			aref place = TouchLegTrade_At(k);
			if (Items[sti(place.good)].id != "Gold") continue;
			aref row = TouchLib_Item(out, "rows", k);
			if (side == "any") row.stray = true;
			else if (sti(row.(side)) == 0) row.stray = true;
		}
	}
}

void TouchAdpTrade_State(aref ui, aref out)
{
	aref data;
	makearef(data, ui.data);
	aref model = TouchLegLib_Model(ui);
	DeleteAttribute(out, "");
	out.title = TouchLegLib_Label(model, "TITLE");
	if (out.title == "") out.title = UiOneLine(TouchLegLib_Label(model, "STORECAPTION1"));
	// a window that names its place in another node (a taken ship by her name)
	if (CheckAttribute(data, "caption")) out.title = UiOneLine(TouchLegLib_Label(model, data.caption));
	out.money = TouchLegTrade_Money(data);
	out.weighs = data.goods;
	out.unit = "";
	if (!sti(data.pieces)) out.unit = TouchAdpCargoWeight_Unit();
	aref types;
	makearef(types, data.types);
	out.types = GetAttributesNum(types) > 0;
	TouchLegTrade_Rows(data, model, out);
	int open = TouchLegTrade_Open(ui);
	if (open >= 0) TouchLegTrade_Deal(data, model, open, out);
	// a side switch closes an open deal with the game's cancel first
	aref sides;
	makearef(sides, out.sides);
	TouchLegLib_Choices(model, data.owners, sides);
	// (an amount window without one, a panel always open on the selected row, follows the switch by itself)
	out.switch = open < 0 || !TouchLegTrade_Closes(ui, model);
	if (!sti(out.switch)) out.switch = UiOffers("QTY_CANCEL_BUTTON", "press");
	TouchLegLib_Tabs(model, TouchLegTrade_Words(ui), out);
	TouchLegLib_TabIcons(data, "tabIcons", out);
	TouchLegTrade_Strays(data, out);
	TouchLegTrade_Figures(data, model, out);
	if (open >= 0) TouchLegTrade_Reasons(out);
	TouchLegTrade_Places(data, model, out);
	out.foot = UiOneLine(TouchLegLib_Label(model, "FOOD_SHIP"));
	out.footOf = "food";
	if (sti(data.goods)) out.footOf = TouchLegTrade_FootOf();
	TouchLegLib_Next(ui, model, out);
	if (CheckAttribute(data, "loot")) TouchLegTrade_Loot(ui, model, out);
	object set;
	if (TouchLegLib_Question(model, &set))
	{
		object asked;
		TouchLegLib_Asked(model, &asked);
		out.question.text = asked.question;
		out.question.yes = TouchLib_Trim(TouchLegLib_Label(model, set.yes));
		out.question.no = TouchLib_Trim(asked.no);
	}
	out.waits = TouchLegTrade_Follow(ui, out);
	if (sti(out.waits)) UiAwait();
}

// The steps of the deal asked for, in this model; true while its answer needs another game frame.
bool TouchLegTrade_Follow(aref ui, aref out)
{
	string answer = UiAnswer();
	if (answer == "" || answer == "refused") TouchLegTrade_Step("", "", "", -1);
	string step = TouchLegTrade.step;
	string asked = TouchLegTrade.key;
	string name = TouchLegTrade.name;
	int side = sti(TouchLegTrade.side);
	if (step == "" || answer == "waiting") return false;
	if (CheckAttribute(out, "question")) // the move goes on by the player's answer
	{
		TouchLegTrade_Step("", "", "", -1);
		return false;
	}
	int open = -1;
	if (CheckAttribute(out, "deal")) open = sti(out.deal.row);
	aref row;
	if (step == "side")
	{
		row = TouchLib_Item(out, "sides", side);
		if (sti(row.selected)) TouchLegTrade_Step("settle", "", name, -1);
		return true;
	}
	if (step == "open" || step == "quick")
	{
		if (open < 0) return true;
		// the window came (the game's choice of row stands where it opened another)
		TouchLegTrade_Step("", "", "", -1);
		if (side >= 0) return TouchLegTrade_Switch(ui, side); // a side chosen while it was on its way
		row = TouchLib_Item(out, "rows", open);
		if (step == "open" || row.key != asked) return false;
		return TouchLegTrade_Fetch(ui, sti(row.other), asked);
	}
	if (step == "whole")
	{
		TouchLegTrade_Step("", "", "", -1);
		if (open < 0 || !sti(out.deal.confirm)) return false;
		row = TouchLib_Item(out, "rows", open);
		if (row.key != asked) return false;
		TouchLegLib_Accept(TouchLegLib_Model(ui), asked);
		return true;
	}
	// "again": the row of the confirmed deal, still selected; "settle": the goods of the old side's deal, else the row
	// the game selected (in the model after the bound one, or the bound one when the game changed nothing more)
	TouchLegTrade_Step("", "", "", -1);
	// (a panel is always open, but holds the old side's good until a row is selected: the game only moves its lists)
	bool anew = step == "settle" && TouchLegTrade_Panel(ui);
	if (!anew && (open >= 0 || (step == "settle" && name == ""))) return false;
	int chosen = -1;
	for (int k = 0; k < TouchLib_Count(out, "rows"); k++)
	{
		row = TouchLib_Item(out, "rows", k);
		if (step == "again" && row.key == asked && sti(row.selected)) chosen = k;
		if (step == "settle" && (row.name == name || (chosen < 0 && sti(row.selected)))) chosen = k;
	}
	if (chosen < 0) return false;
	return TouchLegTrade_Activate(ui, chosen) && answer != "late";
}

// A row opened as the player's tap opens it (step "open" for its window); true when a window comes.
// Caribbean Legend's barrels and bodies open it on the first good of their list (the binding's data.reselect): the row
// chosen once more, with the window open, gives it the row's good.
bool TouchLegTrade_Activate(aref ui, int k)
{
	if (!TouchLegLib_Open(TouchLegLib_Model(ui), TouchLegTrade_Node(ui, k), TouchLegTrade_Position(k))) return false;
	if (CheckAttribute(ui, "data.reselect"))
		TouchLegLib_Choose(TouchLegLib_Model(ui), TouchLegTrade_Node(ui, k), TouchLegTrade_Position(k));
	TouchLegTrade_Step("open", TouchLegTrade_Key(ui, k), "", -1);
	return true;
}

// The open window closed with the game's cancel; the name of its goods, "" for none open.
string TouchLegTrade_Cancel(aref ui)
{
	aref model = TouchLegLib_Model(ui);
	int open = TouchLegTrade_Open(ui);
	if (open < 0 || !TouchLegTrade_Closes(ui, model)) return "";
	TouchLegLib_Cancel(TouchLegTrade_Key(ui, open));
	return TouchLegTrade_Name(ui, open);
}

// A row tapped while the game switches sides (its rows are still the old side's) opens by its goods once it has.
void TouchAdpTrade_Deal(aref ui, int row)
{
	if (TouchLegTrade.step == "side" || TouchLegTrade.step == "settle")
	{
		TouchLegTrade.name = TouchLegTrade_Name(ui, row);
		return;
	}
	TouchLegTrade_Cancel(ui);
	TouchLegTrade_Activate(ui, row);
}

void TouchAdpTrade_Reach(aref ui)
{
	int open = TouchLegTrade_Open(ui);
	if (open < 0) UiError("trade: the reach of a deal is asked with no amount window open");
	TouchLegLib_Reach(TouchLegLib_Model(ui), TouchLegTrade_Theirs(ui, open), TouchLegTrade_Ours(ui, open),
	                  TouchLegTrade_Key(ui, open));
}

void TouchAdpTrade_Commit(aref ui, int amount)
{
	aref model = TouchLegLib_Model(ui);
	int open = TouchLegTrade_Open(ui);
	if (open < 0) UiError("trade: a deal is confirmed with no amount window open");
	aref row = TouchLegTrade_Row(ui, open);
	string key = row.id;
	TouchLegLib_Confirm(model, amount, key);
	TouchLegTrade_Step("again", key, "", -1);
}

void TouchAdpTrade_Answer(aref ui, bool yes)
{
	UiSend(TouchLegLib_Reply(TouchLegLib_Model(ui), yes), "press", "");
}

// The game's window takes the amount and answers it clamped (State's deal.amount).
void TouchAdpTrade_Offer(aref ui, int amount)
{
	aref model = TouchLegLib_Model(ui);
	int open = TouchLegTrade_Open(ui);
	if (open < 0) UiError("trade: an amount is offered with no amount window open");
	aref row = TouchLegTrade_Row(ui, open);
	TouchLegLib_Offer(model, amount, row.id);
}

void TouchAdpTrade_Take(aref ui, int row)
{
	if (TouchLegTrade_Open(ui) == row)
	{
		TouchLegTrade_Fetch(ui, TouchLegTrade_Theirs(ui, row), TouchLegTrade_Key(ui, row));
		return;
	}
	TouchLegTrade_Cancel(ui);
	if (TouchLegTrade_Activate(ui, row)) TouchLegTrade.step = "quick";
}

// The open window takes `amount` and its OK; true when they are on their way. Caribbean Legend's window shows its OK only
// for an amount set: there it is pressed in the step "whole", once the window answered.
bool TouchLegTrade_Fetch(aref ui, int amount, string key)
{
	aref model = TouchLegLib_Model(ui);
	if (!UiOffers(TouchLegLib_Edit(model), "edit")) return false;
	string ok = TouchLegLib_Ok(model);
	if (ok != "")
	{
		if (!UiOffers(ok, "press")) return false;
		TouchLegLib_Confirm(model, amount, key);
		return true;
	}
	TouchLegLib_Offer(model, amount, key);
	TouchLegTrade_Step("whole", key, "", -1);
	return true;
}

// A side chosen while a row's window is on its way waits for it: the game hides its window on a switch but keeps it
// armed, and the next opened row would confirm the old amount.
void TouchAdpTrade_Side(aref ui, int side)
{
	if (TouchLegTrade.step == "open" || TouchLegTrade.step == "quick")
	{
		TouchLegTrade.side = side;
		return;
	}
	TouchLegTrade_Switch(ui, side);
}

// The deal open, or the selected row, opens again on the new side.
bool TouchLegTrade_Switch(aref ui, int side)
{
	string name = TouchLegTrade_Cancel(ui);
	aref model = TouchLegLib_Model(ui);
	int k = TouchLegTrade_Selected();
	if (name == "" && k >= 0) name = TouchLegTrade_Name(ui, k);
	TouchLegLib_Choose(model, ui.data.owners, side);
	TouchLegTrade_Step("side", "", name, side);
	return true;
}

// The moves of a whole list close an open window first: the game leaves it armed with the figures from before them.
void TouchAdpTrade_Category(aref ui, int tab)
{
	TouchLegTrade_Cancel(ui);
	object state;
	TouchLegLib_Tabs(TouchLegLib_Model(ui), TouchLegTrade_Words(ui), &state);
	aref at = TouchLib_Item(&state, "tabs", tab);
	UiSend(at.node, "press", "");
}

void TouchAdpTrade_Press(aref ui, int button)
{
	object state;
	aref model = TouchLegLib_Model(ui);
	if (CheckAttribute(ui, "data.locks")) TouchLegTrade_Cancel(ui);
	aref data;
	makearef(data, ui.data);
	TouchLegTrade_Places(data, model, &state);
	aref at = TouchLib_Item(&state, "buttons", button);
	UiSend(at.node, "press", "");
}

void TouchAdpTrade_TakeAll(aref ui)
{
	TouchLegTrade_Cancel(ui);
	object state;
	aref model = TouchLegLib_Model(ui);
	aref data;
	makearef(data, ui.data);
	TouchLegTrade_Places(data, model, &state);
	UiSend(state.takeAll.node, "press", "");
}

// The plan of the last State, in one action the engine runs on the game's window.
void TouchAdpTrade_TakeBest(aref ui)
{
	if (TouchLegTrade_Best.plan == "") UiError("trade: the most valuable is taken with no plan");
	TouchLegTrade_Cancel(ui);
	UiSend("ANDROID_LOOT", "take", TouchLegTrade_Best.plan);
}

void TouchAdpTrade_Next(aref ui)
{
	TouchLegTrade_Step("", "", "", -1);
	UiSend(ui.data.next.node, "press", "");
}

// The game's exit closes its amount window when one is open and leaves only when none is (a window without a cancel
// is a part of the window: the exit leaves).
void TouchAdpTrade_Leave(aref ui)
{
	TouchLegTrade_Step("", "", "", -1);
	aref model = TouchLegLib_Model(ui);
	string leave = TouchLegLib_Exit(model, "EXIT_BTN");
	if (TouchLegLib_Window(model) && TouchLegTrade_Closes(ui, model)) UiBack(leave);
	UiBack(leave);
}

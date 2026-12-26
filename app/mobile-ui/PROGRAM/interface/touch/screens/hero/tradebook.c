// SPDX-License-Identifier: GPL-3.0-only
// The trade book, a hero section: the places whose prices the hero has seen on the left (flag, town, the date of
// the prices, island) and the price list of the one shown on the right (goods with its trade type, what
// the hero pays and is paid, the store's stock) in the shop's words and colours. A book without a place is one sheet.

#event_handler("UiBuild", "TouchTradebook_Build");
#event_handler("UiTap", "TouchTradebook_Tap");

object TouchTradebook;      // the adapter's state of the last build (.game)
object TouchTradebook_View;
object TouchTradebook_Header; // the section tapped while the game opens it (TouchLib_Section)

void TouchTradebook_Places(aref game, aref view)
{
	view.townColumns.c0.w = "1";
	aref towns;
	makearef(towns, view.towns);
	for (int k = 0; k < TouchLib_Count(game, "places"); k++)
	{
		aref place = TouchLib_Item(game, "places", k);
		aref row = TouchLib_Add(towns, "r");
		row.id = place.key;
		row.cells.c0.text = place.label;
		row.cells.c0.sub = UiText("tradebook.no_data");
		if (CheckAttribute(place, "day"))
			row.cells.c0.sub = TouchLib_Day(sti(place.day.number), sti(place.day.month), sti(place.day.year));
		if (place.sub != "") row.cells.c0.sub = row.cells.c0.sub + ", " + place.sub;
		if (place.flag != "")
		{
			row.cells.c0.icon = place.flag;
			row.cells.c0.iconTone = "color";
			row.cells.c0.iconSize = 30;
		}
		row.selected = place.shown;
		row.disabled = !sti(place.can);
	}
}

void TouchTradebook_Column(aref view, string slot, string word)
{
	view.columns.(slot).label = UiText("trade." + word);
	view.columns.(slot).w = "56px";
	view.columns.(slot).align = "right";
}

// A price of the shown place, in the shop's colour where the goods' trade type pays.
void TouchTradebook_Price(aref row, string slot, aref goods, string price)
{
	row.cells.(slot).text = TouchLib_Quantity(goods.(price));
	row.cells.(slot).bold = true;
	row.cells.(slot).tone = "";
	if (CheckAttribute(goods, "type") && goods.type.profit == price) row.cells.(slot).tone = "ok";
}

void TouchTradebook_Prices(aref game, aref view)
{
	string shown = "";
	for (int k = 0; k < TouchLib_Count(game, "places"); k++)
	{
		aref place = TouchLib_Item(game, "places", k);
		if (sti(place.shown)) shown = place.label;
	}
	view.columns.c0.label = shown;
	view.columns.c0.w = "1";
	TouchTradebook_Column(view, "c1", "head_store");
	TouchTradebook_Column(view, "c2", "head_sell");
	TouchTradebook_Column(view, "c3", "head_buy");
	aref prices;
	makearef(prices, view.prices);
	for (int n = 0; n < TouchLib_Count(game, "goods"); n++)
	{
		aref goods = TouchLib_Item(game, "goods", n);
		aref row = TouchLib_Add(prices, "r");
		row.cells.c0.text = goods.label;
		TouchLib_Copy(row, "cells.c0.image", goods, "image");
		// The kind of the goods here, and what the prices are for when it is not a piece.
		string kind = "";
		if (CheckAttribute(goods, "type"))
		{
			kind = goods.type.word;
			row.cells.c0.subTone = goods.type.tone;
		}
		if (sti(goods.pack) > 1)
		{
			if (kind != "") kind += ", ";
			kind += UiFill(UiText("trade.per_units"), goods.pack);
		}
		if (kind != "") row.cells.c0.sub = kind;
		row.cells.c1 = TouchLib_Quantity(goods.stock);
		TouchTradebook_Price(row, "c2", goods, "sell");
		TouchTradebook_Price(row, "c3", goods, "buy");
	}
}

void TouchTradebook_Build()
{
	aref ui = GetEventData();
	if (ui.screen != "tradebook") return;
	DeleteAttribute(&TouchTradebook, "");
	aref game;
	makearef(game, TouchTradebook.game);
	TouchAdpTradebook_State(ui, game);
	DeleteAttribute(&TouchTradebook_View, "");
	aref view;
	makearef(view, TouchTradebook_View);
	view.title = game.title;
	aref sections;
	makearef(sections, game.sections);
	TouchLib_SectionHead(view, &TouchTradebook_Header, "tradebook", sections);
	TouchTradebook_Places(game, view);
	TouchTradebook_Prices(game, view);
	UiOn("towns", "row");
	UiOn("header-back", "");
	UiShow(&TouchTradebook_View);
}

void TouchTradebook_Tap()
{
	aref ui = GetEventData();
	if (ui.screen != "tradebook") return;
	string id = GetEventData(), verb = GetEventData(), value = GetEventData();
	if (id == "header")
	{
		if (!TouchLib_SectionTap(&TouchTradebook_Header, &TouchTradebook_View, "tradebook", value)) return;
		TouchAdpTradebook_Section(ui, value);
		UiHold();
		return;
	}
	if (id == "header-back") { TouchAdpTradebook_Leave(ui); return; }
	aref game;
	makearef(game, TouchTradebook.game);
	int place = TouchLib_Find(game, "places", "key", value);
	if (place < 0) return; // the town tapped is no longer listed
	TouchAdpTradebook_Choose(ui, place);
	UiHold();
}

// SPDX-License-Identifier: GPL-3.0-only
// A map of the game to look at closely: pan, pinch, the game's markers on it, the maps the hero carries on the left.
// Over its right side lies the list of the colonies on it by name, or the colony the player pointed at in a sheet, in
// pages of ours (what it trades, the trade assistant's profits, the town) instead of one scrolling window. The page
// shown, the list and the place marked on the map are the screen's own.

#event_handler("UiBuild", "TouchMap_Build");
#event_handler("UiTap", "TouchMap_Tap");

object TouchMap;   // the view
object TouchMap_Sheet; // .colony (the colony the sheet shows), .page (the page of it the player chose), .places (the
                       // list is open), .place (the marker chosen, marked on the map; "" none)

bool TouchMap_Has(aref info, string page)
{
	for (int k = 0; k < TouchLib_Count(info, "sections"); k++)
	{
		aref section = TouchLib_Item(info, "sections", k);
		if (section.page == page) return true;
	}
	return false;
}

void TouchMap_Tab(aref tabs, string id, string key, bool there)
{
	if (!there) return;
	aref tab = TouchLib_Add(tabs, "t");
	tab.id = id;
	tab.label = UiText(key);
	tab.selected = false;
}

// What the game says in place of the trade assistant's goods ("" when it lists them).
string TouchMap_Word(aref info)
{
	for (int k = 0; k < TouchLib_Count(info, "sections"); k++)
	{
		aref section = TouchLib_Item(info, "sections", k);
		if (section.page != "assistant" || TouchLib_Count(section, "lines") == 0) continue;
		aref line = TouchLib_Item(section, "lines", 0);
		return line.text;
	}
	return "";
}

// The colony sheet: a new colony opens on the first page it has; a page with nothing on it is not offered, but the
// trade keeps its place before the assistant, dim with the game's word for what it does not know.
void TouchMap_Info(aref colony)
{
	aref info;
	makearef(info, TouchMap.info);
	CopyAttributes(info, colony);
	if (TouchMap_Sheet.colony != colony.title)
	{
		TouchMap_Sheet.colony = colony.title;
		TouchMap_Sheet.page = "";
	}
	object tabs;
	bool assistant = TouchMap_Has(info, "assistant");
	bool trade = TouchMap_Has(info, "trade");
	TouchMap_Tab(&tabs, "trade", "colony.trade", trade || assistant);
	TouchMap_Tab(&tabs, "assistant", "colony.assistant", assistant);
	TouchMap_Tab(&tabs, "city", "colony.city", TouchLib_Count(info, "facts") + TouchLib_Count(info, "notes") > 0);
	int k;
	aref tab;
	info.page = "trade";
	for (k = GetAttributesNum(&tabs) - 1; k >= 0; k--)
	{
		tab = GetAttributeN(&tabs, k);
		if (tab.id == "trade" && !trade)
		{
			tab.disabled = true;
			tab.reason = TouchMap_Word(info);
		}
		else info.page = tab.id;
	}
	for (k = 0; k < GetAttributesNum(&tabs); k++)
	{
		tab = GetAttributeN(&tabs, k);
		if (tab.id == TouchMap_Sheet.page) info.page = TouchMap_Sheet.page;
	}
	aref shown;
	makearef(shown, info.tabs);
	if (GetAttributesNum(&tabs) < 2) return;
	for (k = 0; k < GetAttributesNum(&tabs); k++)
	{
		tab = GetAttributeN(&tabs, k);
		tab.selected = tab.id == info.page;
	}
	CopyAttributes(shown, &tabs);
	UiOn("info-tabs", "select");
}

// The map's markers, and the colonies among them by name: a tap on either shows the colony.
void TouchMap_Places(aref game, aref map)
{
	aref markers, named;
	makearef(markers, map.markers);
	object places;
	makearef(named, places);
	int k, n;
	for (k = 0; k < TouchLib_Count(game, "markers"); k++)
	{
		aref place = TouchLib_Item(game, "markers", k);
		aref marker = TouchLib_Add(markers, "m");
		object at = {id = place.id, x = place.x, y = place.y, w = place.w, h = place.h, target = false};
		at.target = CheckAttribute(place, "label");
		CopyAttributes(marker, &at);
		TouchLib_Copy(marker, "image", place, "image");
		if (sti(at.target))
		{
			// its place by name: after every colony whose name is not greater
			int before = 0;
			for (n = 0; n < GetAttributesNum(named); n++)
			{
				aref other = GetAttributeN(named, n);
				if (other.label <= place.label) before++;
				else other.by = sti(other.by) + 1;
			}
			aref colony = TouchLib_Add(named, "p");
			colony.id = place.id;
			colony.label = place.label;
			colony.flag = place.flag;
			colony.by = before;
		}
	}
	if (GetAttributesNum(named) == 0) return;
	UiOrder(named, "by", false);
	TouchMap.placesOpen = TouchMap_Sheet.places;
	TouchMap.placeColumns.c0.w = "1";
	aref rows;
	makearef(rows, TouchMap.places);
	for (k = 0; k < GetAttributesNum(named); k++)
	{
		colony = GetAttributeN(named, k);
		aref row = TouchLib_Add(rows, "r");
		row.id = colony.id;
		row.cells.c0.text = colony.label;
		if (colony.flag != "")
		{
			row.cells.c0.icon = colony.flag;
			row.cells.c0.iconTone = "color";
			row.cells.c0.iconSize = 28;
		}
		row.selected = colony.id == TouchMap_Sheet.place;
	}
	UiOn("places-key", "");
	UiOn("places", "row");
}

void TouchMap_Build()
{
	aref ui = GetEventData();
	if (ui.screen != "map") return;
	if (UiFirst()) DeleteAttribute(&TouchMap_Sheet, "");
	if (!CheckAttribute(&TouchMap_Sheet, "colony"))
	{
		TouchMap_Sheet.colony = "";
		TouchMap_Sheet.places = false;
		TouchMap_Sheet.place = "";
	}
	object game;
	TouchAdpMap_State(ui, &game);
	DeleteAttribute(&TouchMap, "");
	TouchMap.title = game.title;
	if (game.title == "") TouchMap.title = UiText("map.title");
	UiOn("header-back", "");
	if (game.empty != "")
	{
		TouchMap.empty = game.empty;
		UiShow(&TouchMap);
		return;
	}
	TouchLib_Copy(&TouchMap, "map", &game, "map");
	aref map;
	makearef(map, TouchMap.map);
	map.home = game.ship;
	map.focus = TouchMap_Sheet.place;
	TouchMap_Places(&game, map);
	if (CheckAttribute(&game, "supplies"))
	{
		aref stats;
		makearef(stats, TouchMap.stats);
		TouchLib_Stat(stats, "", game.supplies.food, "food");
		TouchLib_Stat(stats, "", game.supplies.rum, "rum");
	}
	TouchMap.mapsTitle = game.mapsTitle;
	TouchMap.mapColumns.c0.w = "1";
	aref rows;
	makearef(rows, TouchMap.maps);
	for (int k = 0; k < TouchLib_Count(&game, "maps"); k++)
	{
		aref listed = TouchLib_Item(&game, "maps", k);
		aref row = TouchLib_Add(rows, "r");
		row.id = listed.key;
		row.cells.c0.text = listed.label;
		row.cells.c0.icon = "map";
		row.selected = listed.selected;
		row.disabled = !sti(listed.can);
	}
	if (TouchLib_Count(&game, "maps") == 1) DeleteAttribute(rows, ""); // one map needs no list to choose it from
	TouchMap.other = game.other;
	if (game.other != "") UiOn("other-map", "");
	UiOn("map", "point");
	UiOn("map", "marker");
	UiOn("maps", "row");
	UiOn("info-close", "");
	if (CheckAttribute(&game, "colony"))
	{
		aref colony;
		makearef(colony, game.colony);
		TouchMap_Info(colony);
		// The open colony takes the back key: it lets go of the colony as its cross does.
		UiBackTo("info-close");
	}
	else
	{
		TouchMap_Sheet.colony = "";
		if (sti(TouchMap_Sheet.places)) UiBackTo("places-key");
	}
	UiShow(&TouchMap);
}

void TouchMap_Tap()
{
	aref ui = GetEventData();
	if (ui.screen != "map") return;
	string id = GetEventData(), verb = GetEventData(), value = GetEventData();
	if (id == "places-key")
	{
		TouchMap_Sheet.places = !sti(TouchMap_Sheet.places);
		if (TouchMap_Sheet.colony != "") { TouchMap_Sheet.places = true; TouchAdpMap_Release(ui); return; }
		UiRebuild();
		return;
	}
	if (id == "map" && verb == "point")
	{
		TouchMap_Sheet.place = "";
		UiRebuild();
		TouchAdpMap_Point(ui, value);
		return;
	}
	if (id == "info-close") { TouchAdpMap_Release(ui); return; }
	if (id == "other-map") { TouchAdpMap_Other(ui); return; }
	if (id == "header-back") { TouchAdpMap_Leave(ui); return; }
	if (id == "info-tabs")
	{
		TouchMap_Sheet.page = value;
		UiRebuild();
		return;
	}
	object game;
	TouchAdpMap_State(ui, &game);
	if (id == "map" || id == "places")
	{
		int place = TouchLib_Find(&game, "markers", "id", value);
		if (place < 0) return; // the game took the marker off its map
		TouchMap_Sheet.place = value;
		UiRebuild();
		TouchAdpMap_Pick(ui, value);
		return;
	}
	int map = TouchLib_Find(&game, "maps", "key", value);
	if (map < 0) return; // the map tapped is no longer carried
	TouchAdpMap_Choose(ui, map);
}

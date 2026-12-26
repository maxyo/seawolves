// SPDX-License-Identifier: GPL-3.0-only
// The maps of this lineage (mapview, MapBest, PaperMap): the scrolled picture MAP the engine exports with its base
// size, view and imagelist markers, a point given back as the right click the scripts read, and the colony window
// they fill while it is held. The binding's data: exit (the node that leaves), backdrop (the picture under a
// transparent MAP, the first of these nodes the window has, "" none), chart (absent: every map is MAP), and pictures (absent: the window names its goods by nodes), MapBest's goods drawn as
// pictures of `node`: sections.s<k>.{drawn (the game's name of the list, as goods_sections gives it), caption, page,
// prices (the node of the profits beside its goods)}; without that script fix, the lists by the pictures' places:
// colonyFrom (x of the colony's goods), bands.b<k>.{caption, from, to} (their y bands), returnFrom (x of the trade
// assistant's second column), prices.{p0, p1} (the nodes of the two columns' profits); supplies (present: the game
// writes the days of food and rum over this map). Implements contracts/map.c.

object TouchLegMap; // .point: the point waiting for the game to let its colony go

// One section of the colony window: <prefix>_CAPTION heads the <prefix>… pictures, named by the <prefix>_INFO lines,
// and its other texts; a section with neither is left out.
void TouchLegMap_Section(aref model, string prefix, string page, aref sections)
{
	string caption = prefix + "_CAPTION";
	string named = prefix + "_INFO";
	object section = {title = TouchLegLib_Label(model, caption), page = page};
	aref goods, lines, at;
	makearef(goods, section.goods);
	makearef(lines, section.lines);
	object names;
	TouchLegLib_Lines(model, named, &names, "n");
	int k;
	aref node;
	string name;
	for (k = 0; k < GetAttributesNum(model); k++)
	{
		node = GetAttributeN(model, k);
		name = GetAttributeName(node);
		if (TouchLib_StartsWith(name, prefix) && name != caption && node.type == "image")
		{
			if (CheckAttribute(node, "images.i0"))
			{
				at = TouchLib_Add(goods, "g");
				TouchLib_Copy(at, "image", node, "images.i0");
				at.label = "";
				if (GetAttributesNum(goods) <= GetAttributesNum(&names))
				{
					aref label = GetAttributeN(&names, GetAttributesNum(goods) - 1);
					at.label = label.text;
				}
			}
		}
	}
	for (k = 0; k < GetAttributesNum(model); k++)
	{
		node = GetAttributeN(model, k);
		name = GetAttributeName(node);
		if (TouchLib_StartsWith(name, prefix) && name != caption && node.type != "image")
			if (GetAttributesNum(goods) == 0 || name != named) TouchLegLib_Lines(model, name, lines, "l");
	}
	if (GetAttributesNum(goods) == 0 && GetAttributesNum(lines) == 0) return;
	at = TouchLib_Add(sections, "s");
	CopyAttributes(at, &section);
}

// A picture of MapBest's goods as a good {image, label, value}: its name is the row's label, else its id.
void TouchLegMap_Good(aref picture, aref goods, string value)
{
	aref good = TouchLib_Add(goods, "g");
	aref image, source;
	makearef(image, good.image);
	makearef(source, picture.images.i0);
	CopyAttributes(image, source);
	good.label = picture.label;
	if (good.label == "") good.label = picture.id;
	if (value != "") good.value = value;
}

int TouchLegMap_Place(aref picture, string axis)
{
	return UiAmount(picture.context.(axis), "the place " + axis + " of " + picture.id);
}

// MapBest's goods by the list the game drew each in (goods_sections), each good of a list with a price line beside the
// profit of the same row; a picture drawn without a record, or a record without its picture, is an error.
void TouchLegMap_Drawn(aref model, aref layout, aref sections)
{
	string node = layout.node;
	aref rows;
	makearef(rows, model.(node).rows);
	object drawn, section, prices, words;
	TouchAdpGoodsSections_Drawn(&drawn);
	if (GetAttributesNum(&drawn) != GetAttributesNum(rows))
		UiError("map: the game drew " + GetAttributesNum(rows) + " goods pictures and recorded " +
		        GetAttributesNum(&drawn));
	aref lists;
	makearef(lists, layout.sections);
	for (int s = 0; s < GetAttributesNum(lists); s++)
	{
		aref list = GetAttributeN(lists, s);
		DeleteAttribute(&section, "");
		section.title = TouchLegLib_Label(model, list.caption);
		section.page = list.page;
		section.lines = "";
		aref goods;
		makearef(goods, section.goods);
		DeleteAttribute(&prices, "");
		DeleteAttribute(&words, "");
		if (CheckAttribute(list, "prices"))
		{
			TouchLegLib_Lines(model, list.prices, &prices, "p");
			for (int p = 0; p < GetAttributesNum(&prices); p++)
			{
				aref line = GetAttributeN(&prices, p);
				TouchLib_Words(line.text, &words);
			}
		}
		for (int d = 0; d < GetAttributesNum(&drawn); d++)
		{
			aref record = GetAttributeN(&drawn, d);
			if (record.section != list.drawn) continue;
			string profit = "";
			if (CheckAttribute(list, "prices") && GetAttributesNum(goods) < GetAttributesNum(&words))
			{
				aref word = GetAttributeN(&words, GetAttributesNum(goods));
				profit = "+" + word.text;
			}
			TouchLegMap_Good(TouchLegMap_PictureAt(rows, record), goods, profit);
		}
		if (GetAttributesNum(goods) > 0)
		{
			aref at = TouchLib_Add(sections, "s");
			CopyAttributes(at, &section);
		}
	}
}

// The picture the game drew for `record` {good, x, y}.
aref TouchLegMap_PictureAt(aref rows, aref record)
{
	for (int k = 0; k < GetAttributesNum(rows); k++)
	{
		aref picture = GetAttributeN(rows, k);
		if (picture.id == record.good && TouchLegMap_Place(picture, "x") == sti(record.x) &&
		    TouchLegMap_Place(picture, "y") == sti(record.y))
			return picture;
	}
	UiError("map: no picture of " + record.good + " at " + record.x + ", " + record.y + " the game recorded");
	return rows;
}

// Without the script fix that records them: MapBest's goods by the places its script drew them at, the colony's own
// in y bands right of colonyFrom, the trade assistant's in two columns left of it, each good beside its profit on the
// price line of its row. A reading by place, marked: it holds only while the game draws where these bands say.
void TouchLegMap_Pictures(aref model, aref layout, aref sections)
{
	string drawn = layout.node;
	aref rows;
	makearef(rows, model.(drawn).rows);
	aref bands;
	makearef(bands, layout.bands);
	int k, b;
	aref picture, at, goods;
	object section, listed, prices, words;
	for (b = 0; b < GetAttributesNum(bands); b++)
	{
		aref band = GetAttributeN(bands, b);
		DeleteAttribute(&section, "");
		section.title = TouchLegLib_Label(model, band.caption);
		section.page = "trade";
		section.lines = "";
		makearef(goods, section.goods);
		for (k = 0; k < GetAttributesNum(rows); k++)
		{
			picture = GetAttributeN(rows, k);
			int x = TouchLegMap_Place(picture, "x");
			int y = TouchLegMap_Place(picture, "y");
			if (x >= sti(layout.colonyFrom) && y >= sti(band.from) && y < sti(band.to))
				TouchLegMap_Good(picture, goods, "");
		}
		if (GetAttributesNum(goods) > 0)
		{
			at = TouchLib_Add(sections, "s");
			CopyAttributes(at, &section);
		}
	}
	for (int column = 0; column < 2; column++)
	{
		DeleteAttribute(&listed, "");
		for (k = 0; k < GetAttributesNum(rows); k++)
		{
			picture = GetAttributeN(rows, k);
			int left = TouchLegMap_Place(picture, "x");
			bool back = left >= sti(layout.returnFrom);
			if (left < sti(layout.colonyFrom) && back == (column == 1))
			{
				at = TouchLib_Add(&listed, "r");
				CopyAttributes(at, picture);
				at.by = TouchLegMap_Place(picture, "y");
			}
		}
		UiOrder(&listed, "by", false);
		DeleteAttribute(&prices, "");
		DeleteAttribute(&words, "");
		string node = "p" + column;
		TouchLegLib_Lines(model, layout.prices.(node), &prices, "p");
		for (k = 0; k < GetAttributesNum(&prices); k++)
		{
			at = GetAttributeN(&prices, k);
			TouchLib_Words(at.text, &words);
		}
		string direction = "TRADEASSISTANT_TO";
		if (column == 1) direction = "TRADEASSISTANT_FROM";
		DeleteAttribute(&section, "");
		section.title = TouchLegLib_Label(model, direction);
		section.page = "assistant";
		section.lines = "";
		makearef(goods, section.goods);
		for (k = 0; k < GetAttributesNum(&listed); k++)
		{
			string profit = "";
			if (k < GetAttributesNum(&words))
			{
				at = GetAttributeN(&words, k);
				profit = "+" + at.text;
			}
			TouchLegMap_Good(GetAttributeN(&listed, k), goods, profit);
		}
		if (GetAttributesNum(goods) > 0)
		{
			at = TouchLib_Add(sections, "s");
			CopyAttributes(at, &section);
		}
	}
}

// The trade assistant's word when it lists nothing (no prices known, no profit).
void TouchLegMap_Special(aref model, aref sections)
{
	string special = TouchLegLib_Label(model, "TRADEASSISTANT_SPECIAL");
	if (special == "") return;
	aref at = TouchLib_Add(sections, "s");
	at.title = "";
	at.page = "assistant";
	at.goods = "";
	at.lines.l0.text = special;
}

// A line of the colony's window ("Расстояние до колонии: 3 дня.") in our few words, what it says after its colon placed
// in them; a line without one as the game writes it.
string TouchLegMap_Short(aref model, string node, string words)
{
	string text = UiOneLine(TouchLegLib_Label(model, node));
	if (findSubStr(text, ":", 0) < 0) return text;
	return UiFill(UiText(words), TouchLib_Trim(TouchLib_Unpad(TouchLib_AfterColon(text), ".")));
}

void TouchLegMap_Colony(aref model, aref data, aref out)
{
	string caption = TouchLegLib_Label(model, "INFO_CAPTION");
	if (caption == "") return;
	aref colony;
	makearef(colony, out.colony);
	colony.title = caption;
	// The game draws every colony it describes under a nation's flag (mapview/MapBest: the colony's nation,
	// papermap: its mark's nation); a flag we cannot name is our read gone wrong, never a colony without one.
	object flag;
	colony.nation = "";
	if (TouchLegLib_NodeImage(model, "INFO_NATION_PICTURE", &flag)) colony.nation = TouchLegLib_FlagOf(&flag);
	if (colony.nation == "") UiError("map: the colony " + caption + " has no nation flag the interface knows");
	string way = TouchLegMap_Short(model, "COLONY_TRAVEL_INFO", "map.away");
	string news = TouchLegMap_Short(model, "COLONY_TIME_INFO", "map.news");
	colony.sub = way + news;
	if (way != "" && news != "") colony.sub = way + " · " + news;
	int k;
	aref at;
	// The window's facts are two columns of lines: the names and their values.
	object names, values;
	TouchLegLib_Lines(model, "COLONY_INFO_TEXT", &names, "l");
	TouchLegLib_Lines(model, "COLONY_INFO_TEXT2", &values, "l");
	if (GetAttributesNum(&values) == 0) TouchLegLib_Lines(model, "COLONY_INFO", &values, "l");
	aref facts, notes, sections;
	makearef(facts, colony.facts);
	makearef(notes, colony.notes);
	TouchLegLib_Lines(model, "COLONY_INFO_SIEGE", notes, "n");
	for (k = 0; k < GetAttributesNum(&names); k++)
	{
		aref name = GetAttributeN(&names, k);
		// MapBest writes a siege as a last name that has no value.
		if (GetAttributesNum(&values) > 0 && k >= GetAttributesNum(&values))
		{
			at = TouchLib_Add(notes, "s");
			at.text = name.text;
			continue;
		}
		aref fact = TouchLib_Add(facts, "f");
		fact.k = name.text;
		fact.v = "";
		if (k < GetAttributesNum(&values))
		{
			at = GetAttributeN(&values, k);
			fact.v = at.text;
			string figure = TouchLib_Trim(at.text);
			if (figure == "" + sti(figure)) fact.v = TouchLib_Thousands(sti(figure)); // not a date's or a word's digits
		}
	}
	colony.factsTitle = TouchLegLib_Label(model, "COLONY_INFO_LABEL");
	makearef(sections, colony.sections);
	if (CheckAttribute(data, "pictures"))
	{
		if (CheckAttribute(model, data.pictures.node + ".rows"))
		{
			aref layout;
			makearef(layout, data.pictures);
			if (sti(data.optional.goods_sections)) TouchLegMap_Drawn(model, layout, sections);
			else TouchLegMap_Pictures(model, layout, sections);
			TouchLegMap_Special(model, sections);
			return;
		}
	}
	TouchLegMap_Section(model, "EXPORT", "trade", sections);
	TouchLegMap_Section(model, "IMPORT", "trade", sections);
	TouchLegMap_Section(model, "CONTRABAND", "trade", sections);
	TouchLegMap_Section(model, "AGGRESSIVE", "trade", sections);
	TouchLegMap_Section(model, "TRADEASSISTANT", "assistant", sections);
}

// The node of the map shown now, "" none: MAP, the one its points are given to, or where the window keeps the plain
// charts of its atlas apart from the map of the whole archipelago, their picture (data.chart).
string TouchLegMap_Node(aref model, aref data)
{
	if (CheckAttribute(model, "MAP")) return "MAP";
	if (CheckAttribute(data, "chart") && CheckAttribute(model, data.chart)) return data.chart;
	return "";
}

int TouchLegMap_Whole(float value)
{
	if (value < 0.0) return makeint(value - 0.5);
	return makeint(value + 0.5);
}

// The node that draws the picture of the map `node`, and the picture: its own, else the backdrop's.
string TouchLegMap_Sheet(aref model, aref data, string node, aref image)
{
	if (TouchLegLib_NodeImage(model, node, image)) return node;
	string backdrop = TouchLegLib_Exit(model, data.backdrop);
	if (!TouchLegLib_NodeImage(model, backdrop, image)) UiError("map: no picture for " + node + " (nor its backdrop)");
	return backdrop;
}

// The game's map as it is drawn: `node` holds the points in units of its own (base), `sheet` the picture, which may
// stand out round the node (a frame drawn in the paper), and both are stretched on the screen. Ours measures the whole
// sheet in the points' units across: .base (the size of the sheet), .x, .y (where the points begin on it), .tall (how much
// longer a unit of theirs is down than across), .view (the part the game shows).
void TouchLegMap_Frame(aref model, string node, string sheet, aref out)
{
	aref at, paper;
	makearef(at, model.(node).context);
	makearef(paper, model.(sheet).context);
	object base, view;
	TouchLib_Numbers(at.base, &base);
	TouchLib_Numbers(at.view, &view);
	float across = (stf(at.right) - stf(at.left)) / (stf(view.n2) - stf(view.n0));
	float down = (stf(at.bottom) - stf(at.top)) / (stf(view.n3) - stf(view.n1));
	if (across <= 0.0 || down <= 0.0) UiError("map: " + node + " has no size on the screen");
	float tall = down / across;
	float x = 0.0;
	float y = 0.0;
	float w = stf(base.n0);
	float h = stf(base.n1) * tall;
	if (sheet != node)
	{
		x = (stf(at.left) - stf(paper.left)) / across - stf(view.n0);
		y = (stf(at.top) - stf(paper.top)) / across - stf(view.n1) * tall;
		w = (stf(paper.right) - stf(paper.left)) / across;
		h = (stf(paper.bottom) - stf(paper.top)) / across;
	}
	object frame = {x = x, y = y, tall = tall};
	CopyAttributes(out, &frame);
	out.base = TouchLegMap_Whole(w) + "," + TouchLegMap_Whole(h);
	out.view = TouchLegMap_Whole(x + stf(view.n0)) + "," + TouchLegMap_Whole(y + stf(view.n1) * tall) + "," +
	           TouchLegMap_Whole(x + stf(view.n2)) + "," + TouchLegMap_Whole(y + stf(view.n3) * tall);
	if (sheet != node) out.view = "0,0," + out.base; // the frame of the paper with it
}

// A point of our map ("x,y") in the units of the game's node.
string TouchLegMap_At(aref ui, string at)
{
	aref model = TouchLegLib_Model(ui);
	aref data;
	makearef(data, ui.data);
	string node = TouchLegMap_Node(model, data);
	object image, frame, point;
	TouchLegMap_Frame(model, node, TouchLegMap_Sheet(model, data, node, &image), &frame);
	TouchLib_Numbers(at, &point);
	return TouchLegMap_Whole(stf(point.n0) - stf(frame.x)) + "," +
	       TouchLegMap_Whole((stf(point.n1) - stf(frame.y)) / stf(frame.tall));
}

void TouchAdpMap_State(aref ui, aref out)
{
	aref model = TouchLegLib_Model(ui);
	aref data;
	makearef(data, ui.data);
	out.title = TouchLegLib_Label(model, "TITLE");
	out.empty = "";
	// The game hides its map and says so in STR_NOMAP when the hero carries none (Caribbean Legend's atlas).
	string node = TouchLegMap_Node(model, data);
	if (node == "")
	{
		out.empty = TouchLegLib_Text(model, "STR_NOMAP");
		if (out.empty == "") UiError("map: the window has no MAP and says nothing of it (STR_NOMAP)");
		return;
	}
	aref map, image;
	makearef(map, out.map);
	makearef(image, map.image);
	object frame;
	TouchLegMap_Frame(model, node, TouchLegMap_Sheet(model, data, node, image), &frame);
	map.base = frame.base;
	map.view = frame.view;
	out.ship = "";
	aref markers;
	makearef(markers, out.markers);
	int k;
	for (k = 0; k < TouchLib_Count(model, node + ".rows"); k++)
	{
		aref row = TouchLib_Item(model, node + ".rows", k);
		if (CheckAttribute(row, "images.i0"))
		{
			aref marker = TouchLib_Add(markers, "m");
			object place = {id = row.id, x = TouchLegMap_Whole(stf(frame.x) + stf(row.context.x)),
			                y = TouchLegMap_Whole(stf(frame.y) + stf(row.context.y) * stf(frame.tall)), w = row.context.width,
			                h = row.context.height};
			CopyAttributes(marker, &place);
			TouchLib_Copy(marker, "image", row, "images.i0");
			if (row.id == "PShip") out.ship = row.id;
			int colony = FindColony(row.id);
			if (colony >= 0)
			{
				marker.label = XI_ConvertString("Colony" + Colonies[colony].id);
				marker.flag = TouchLegLib_Flag(row.images.i0.image);
			}
		}
	}
	out.mapsTitle = TouchLegLib_Label(model, "STR_1");
	out.other = "";
	if (CheckAttribute(model, "SWITCH_MAP_BUTTON") && UiOffers("SWITCH_MAP_BUTTON", "press"))
		out.other = TouchLegLib_Label(model, "SWITCH_MAP_BUTTON");
	aref maps;
	makearef(maps, out.maps);
	for (k = 0; k < TouchLib_Count(model, "TABLE_MAPS.rows"); k++)
	{
		aref listed = TouchLib_Item(model, "TABLE_MAPS.rows", k);
		// The game's row tr<n> holds the map it lists (mapview.c: the item's index).
		string tr = "tr" + (sti(listed.index) + 1);
		if (!CheckAttribute(&GameInterface, "TABLE_MAPS." + tr + ".index"))
			UiError("map: the maps' row " + tr + " has no map");
		object entry = {key = GameInterface.TABLE_MAPS.(tr).index, label = listed.cells.c0.text,
		                selected = listed.value == "1", can = sti(listed.enabled)};
		aref at = TouchLib_Add(maps, "m");
		CopyAttributes(at, &entry);
	}
	if (CheckAttribute(data, "supplies") && sti(data.optional.map_supplies))
	{
		aref supplies;
		makearef(supplies, out.supplies);
		TouchAdpMapSupplies_Read(supplies);
	}
	TouchLegMap_Colony(model, data, out);
	TouchLegMap_Follow();
}

// A point the player gave while the game's colony window held the map (TouchLegMap.point): once the game let the
// colony go, the build of that answer points there.
void TouchLegMap_Follow()
{
	if (!CheckAttribute(&TouchLegMap, "point")) return;
	string answer = UiAnswer();
	if (answer == "waiting") { UiAwait(); return; }
	string at = TouchLegMap.point;
	DeleteAttribute(&TouchLegMap, "point");
	if (answer != "applied") return;
	if (!UiOffers("MAP", "point"))
	{
		// The colony is closed and the map is whole: only the player's point is lost, so the window stays ours.
		Trace("map: the game let its colony go but offers no point on the map; the point " + at + " is dropped");
		return;
	}
	UiSend("MAP", "point", at);
	UiAwait();
}

void TouchAdpMap_Point(aref ui, string at)
{
	TouchLegMap_Send(ui, TouchLegMap_At(ui, at));
}

void TouchAdpMap_Pick(aref ui, string id)
{
	aref model = TouchLegLib_Model(ui);
	int k = TouchLib_Find(model, "MAP.rows", "id", id);
	if (k < 0) return; // the game took the marker off its map
	aref row = TouchLib_Item(model, "MAP.rows", k);
	TouchLegMap_Send(ui, row.context.x + "," + row.context.y);
}

void TouchLegMap_Send(aref ui, string point)
{
	aref model = TouchLegLib_Model(ui);
	if (!CheckAttribute(model, "MAP")) return; // a sheet of the atlas: a picture without places
	if (UiOffers("MAP", "point")) { UiSend("MAP", "point", point); return; }
	// The colony window the game opens for a point locks its map (MapBest SelectRColony / HideRColony): a point at
	// another place on our map, which stays open beside the colony, lets that colony go first.
	if (TouchLegLib_Label(model, "INFO_CAPTION") == "") return;
	TouchLegMap.point = point;
	UiSend("MAP", "release", "");
	UiHold();
}

void TouchAdpMap_Release(aref ui)
{
	UiSend("MAP", "release", "");
}

void TouchAdpMap_Choose(aref ui, int map)
{
	TouchLegLib_Choose(TouchLegLib_Model(ui), "TABLE_MAPS", map);
}

void TouchAdpMap_Other(aref ui)
{
	if (UiOffers("SWITCH_MAP_BUTTON", "press")) UiSend("SWITCH_MAP_BUTTON", "press", "");
}

// A window without its exit button (MapBest's model has none) is left the game's own way, by its back.
void TouchAdpMap_Leave(aref ui)
{
	UiBack(TouchLegLib_Exit(TouchLegLib_Model(ui), ui.data.exit));
}

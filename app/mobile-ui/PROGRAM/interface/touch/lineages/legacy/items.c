// SPDX-License-Identifier: GPL-3.0-only
// The items from the hero's items window (TEHO's items, Caribbean Legend's inventory: lineages/cl/items.c binds it).
// Implements contracts/items.c. The rows are the game's TABLE_ITEMS (its tr<n> shows Items[] of
// tr<n>.index), what each slot holds the game's equipment functions and its pictures ITEM_<n> / SLOT_ITEM_<n>; the
// button EQUIP_BUTTON is the game's: its caption and whether it may be pressed are the game's answer to the row chosen
// (SetItemInfo).
// data: load (the node of the weight carried), slots.s<k>.{node, group, label, icon, place, charge, ammo} (the window's
// pictures of what is worn, in our order; place: of the two of a group the game wears in two places, places.<group>,
// which one; charge: the node that writes what is left in it; ammo: the node of the picture of what it is loaded with),
// artefact.{group, label, icon, nodes.<the game's slot>} (the artefact slots: a person has those of chr.equip_item),
// figures.<group>.f<n>.{attr, to, key, unit, digits, better} (the attributes of an item of that group set against the worn
// one; to: the attribute that ends the range attr starts), kinds.<group> (the attribute naming its kind), quest.<item type> (the quest items' types), describe.{node |
// file} (where the item's description is), stats (the node of the window's own table of an item's figures),
// discard.{free, quest, wornWords, questWords, ok, cancel} (the window's own way to throw an item away, opened by the row's activation: its globals of how
// many are free and whether a quest needs it, the game's words why not, its confirm and cancel buttons by either of
// its two windows), type (the node that names the kind of the item described), tabs.<node> (our icon of a category; one of a modification has its word alone),
// show.{node, group, on, off} (the window's switch that shows a worn thing of that group on the person or hides it, the
// string keys of what a tap does), first.{node, <group> = string key} (the picture that is also the button of the weapon
// the person takes up first: it shows that weapon, one of the groups named), exchange (the node of the button to the
// exchange).

aref TouchLegItems_Data(aref ui)
{
	aref data;
	makearef(data, ui.data);
	return data;
}

// The item of a TABLE_ITEMS row.
int TouchLegItems_Index(aref row)
{
	string tr = "tr" + (sti(row.index) + 1);
	if (!CheckAttribute(&GameInterface, "TABLE_ITEMS." + tr + ".index")) UiError("items: the game's row " + tr + " has no item");
	return sti(GameInterface.TABLE_ITEMS.(tr).index);
}

string TouchLegItems_Group(int index)
{
	if (!CheckAttribute(&Items[index], "groupID")) return "";
	return Items[index].groupID;
}

bool TouchLegItems_Timed(int index)
{
	if (!CheckAttribute(&Items[index], "time")) return false;
	return sti(Items[index].time) > -1;
}

// A picture as group/image, "" none: the slots' pictures are told apart from the rows' by it.
string TouchLegItems_PictureName(aref at)
{
	if (!CheckAttribute(at, "images.i0")) return "";
	return at.images.i0.group + "/" + at.images.i0.image;
}

void TouchLegItems_Picture(aref from, aref out)
{
	aref image;
	makearef(image, out.image);
	if (!TouchLegLib_Image(from, image)) out.image = "";
}

// The person the game shows: the one its equipment caption names (SetVariable), else the one listed.
int TouchLegItems_Shown(aref model, aref out, int listed)
{
	if (!CheckAttribute(model, "SETUP_FRAME_CAPTION")) return listed;
	string caption = UiOneLine(model.SETUP_FRAME_CAPTION.label);
	for (int k = 0; k < TouchLib_Count(out, "people"); k++)
	{
		aref person = TouchLib_Item(out, "people", k);
		if (TouchLib_EndsWith(caption, " " + person.label)) return k;
	}
	UiError("items: the game shows a person not in its character list: " + caption);
	return listed;
}

void TouchLegItems_Rows(aref ui, ref chr, aref out)
{
	aref model = TouchLegLib_Model(ui);
	aref data = TouchLegItems_Data(ui);
	aref rows;
	makearef(rows, out.rows);
	for (int k = 0; k < TouchLib_Count(model, "TABLE_ITEMS.rows"); k++)
	{
		aref row = TouchLib_Item(model, "TABLE_ITEMS.rows", k);
		int index = TouchLegItems_Index(row);
		string id = Items[index].id;
		aref at = TouchLib_Add(rows, "r");
		at.id = id;
		at.label = UiOneLine(TouchLegLib_Cell(row, 0));
		at.image = "";
		aref image;
		makearef(image, at.image);
		TouchLegLib_Picture(row, 0, image);
		at.count = TouchLegLib_Amount(row, 2, "TABLE_ITEMS count");
		at.weight = UiDecimal(UiOneLine(TouchLegLib_Cell(row, 3)));
		at.selected = row.value == "1";
		at.group = TouchLegItems_Group(index);
		// The place of a gun: the game's musket, or a pistol; "" a game that cannot say, or not a gun.
		at.place = "";
		if (CheckAttribute(data, "places." + at.group) && sti(ui.data.optional.musket))
		{
			at.place = "pistol";
			if (TouchAdpMusket_Is(id)) at.place = "musket";
		}
		at.item = index;
		at.worn = false;
		if (IsEquipCharacterByItem(chr, id)) at.worn = true;
		if (IsEquipCharacterByArtefact(chr, id)) at.worn = true;
		at.quest = false;
		if (CheckAttribute(&Items[index], "itemType")) at.quest = CheckAttribute(data, "quest." + Items[index].itemType);
	}
}

// k of the row of item `id`, -1 none.
int TouchLegItems_RowOf(aref out, string id)
{
	if (id == "") return -1;
	for (int k = 0; k < TouchLib_Count(out, "rows"); k++)
	{
		aref at = TouchLib_Item(out, "rows", k);
		if (Items[sti(at.item)].id == id) return k;
	}
	return -1;
}

// The window's switch that shows a worn thing on the person is there and off.
bool TouchLegItems_Off(aref model, aref show)
{
	if (TouchLib_Count(model, show.node + ".rows") == 0) return false;
	aref row = TouchLib_Item(model, show.node + ".rows", 0);
	return row.value != "1";
}

// The group of the weapon the person takes up first, by the picture its button shows (that of the worn weapon); "" the
// window has no such button for the person.
string TouchLegItems_First(aref model, aref data)
{
	string node = data.first.node;
	if (!CheckAttribute(model, node)) return "";
	aref button, picture;
	makearef(button, model.(node));
	string shown = TouchLegItems_PictureName(button);
	for (int k = 0; k < TouchLib_Count(data, "slots"); k++)
	{
		aref slot = TouchLib_Item(data, "slots", k);
		if (!CheckAttribute(data, "first." + slot.group) || !CheckAttribute(model, slot.node)) continue;
		makearef(picture, model.(slot.node));
		if (TouchLegItems_PictureName(picture) == shown) return slot.group;
	}
	UiError("items: " + node + " shows no weapon worn: " + shown);
	return "";
}

string TouchLegItems_Mark(aref ui, string group)
{
	aref model = TouchLegLib_Model(ui);
	aref data = TouchLegItems_Data(ui);
	if (CheckAttribute(data, "show"))
	{
		aref show;
		makearef(show, data.show);
		if (group == show.group && TouchLegItems_Off(model, show)) return "hidden";
	}
	if (CheckAttribute(data, "first." + group)) { if (TouchLegItems_First(model, data) == group) return "first"; }
	return "";
}

// What the window lets change of a worn thing: the hat shown on the person or hidden, the other of the two weapons
// taken up first.
void TouchLegItems_Turn(aref ui, string group, aref detail)
{
	aref model = TouchLegLib_Model(ui);
	aref data = TouchLegItems_Data(ui);
	if (CheckAttribute(data, "show"))
	{
		aref show;
		makearef(show, data.show);
		if (group == show.group && TouchLib_Count(model, show.node + ".rows") > 0)
		{
			aref row = TouchLib_Item(model, show.node + ".rows", 0);
			detail.turn.node = show.node;
			detail.turn.mark = "hidden";
			detail.turn.key = show.off;
			if (TouchLegItems_Off(model, show)) detail.turn.key = show.on;
			detail.turn.can = CheckAttribute(row, "offers.toggle");
			detail.turn.reason = row.reason;
		}
	}
	if (!CheckAttribute(data, "first." + group)) return;
	string first = TouchLegItems_First(model, data);
	if (first == "" || first == group) return;
	string node = data.first.node;
	detail.turn.node = node;
	detail.turn.mark = "first";
	detail.turn.key = data.first.(group);
	detail.turn.can = UiOffers(node, "press");
	detail.turn.reason = model.(node).reason;
}

// A slot of the window's: what it holds is the game's equipment of its group (an artefact slot: of that slot), drawn
// by its picture; a slot two kinds share (the pistol's and the musket's) holds it only where the window draws it.
void TouchLegItems_Slot(aref ui, aref out, aref slot, string node, string held, string days)
{
	aref model = TouchLegLib_Model(ui);
	aref slots;
	makearef(slots, out.slots);
	aref at = TouchLib_Add(slots, "s");
	at.id = node;
	at.label = UiText(slot.label);
	at.icon = slot.icon;
	at.group = slot.group;
	at.place = "";
	if (CheckAttribute(slot, "place")) at.place = slot.place;
	at.row = -1;
	at.days = "";
	at.charge = "";
	at.mark = "";
	if (!CheckAttribute(model, node + ".images.i0")) return;
	at.days = days;
	if (CheckAttribute(slot, "charge")) at.charge = UiOneLine(TouchLegLib_Label(model, slot.charge));
	aref picture;
	makearef(picture, model.(node));
	TouchLegItems_Picture(picture, at);
	at.mark = TouchLegItems_Mark(ui, slot.group);
	if (CheckAttribute(slot, "ammo"))
	{
		aref ammo;
		makearef(ammo, at.ammo);
		if (!TouchLegLib_NodeImage(model, slot.ammo, ammo)) DeleteAttribute(at, "ammo");
	}
	at.row = TouchLegItems_RowOf(out, held);
	if (sti(at.row) < 0) return;
	aref row = TouchLib_Item(model, "TABLE_ITEMS.rows", sti(at.row));
	aref cell;
	makearef(cell, row.cells.c0);
	if (TouchLegItems_PictureName(cell) != TouchLegItems_PictureName(picture)) at.row = -1;
}

void TouchLegItems_Slots(aref ui, ref chr, aref out)
{
	aref data = TouchLegItems_Data(ui);
	aref worn;
	makearef(worn, data.slots);
	for (int k = 0; k < GetAttributesNum(worn); k++)
	{
		aref slot = GetAttributeN(worn, k);
		TouchLegItems_Slot(ui, out, slot, slot.node, GetCharacterEquipByGroup(chr, slot.group), "");
	}
	if (!CheckAttribute(chr, "equip_item")) return;
	aref artefact, equip;
	makearef(artefact, data.artefact);
	makearef(equip, chr.equip_item);
	for (int n = 0; n < GetAttributesNum(equip); n++)
	{
		string name = GetAttributeName(GetAttributeN(equip, n));
		if (!CheckAttribute(artefact, "nodes." + name)) UiError("items: the window draws no artefact slot " + name);
		string held = GetCharacterEquipBySlot(chr, name);
		string days = "";
		if (held != "")
		{
			int index = GetItemIndex(held);
			if (index < 0) UiError("items: the slot " + name + " holds " + held + ", no item of the game");
			if (TouchLegItems_Timed(index)) days = GetCharacterSlotRemainTime(chr, name);
		}
		TouchLegItems_Slot(ui, out, artefact, artefact.nodes.(name), held, days);
	}
}

// What an item of a group with a slot is set against, the worn item of that group: its weight, and the figures of a
// group that has them.
void TouchLegItems_Figures(aref ui, ref chr, int index, aref out, aref detail)
{
	aref data = TouchLegItems_Data(ui);
	string group = TouchLegItems_Group(index);
	if (group == "" || detail.slot == "" || group == data.artefact.group) return;
	int against = -1;
	string worn = GetCharacterEquipByGroup(chr, group);
	if (worn != "" && worn != Items[index].id)
	{
		against = GetItemIndex(worn);
		if (against < 0) UiError("items: the hero wears " + worn + ", no item of the game");
		int shown = TouchLegItems_RowOf(out, worn);
		if (shown >= 0)
		{
			aref other = TouchLib_Item(out, "rows", shown);
			detail.against = other.label;
		}
		if (CheckAttribute(&Items[against], "Weight")) detail.weightAgainst = Items[against].Weight;
	}
	if (!CheckAttribute(data, "figures." + group)) return;
	aref figures, list;
	makearef(figures, data.figures.(group));
	makearef(list, detail.figures);
	for (int n = 0; n < GetAttributesNum(figures); n++)
	{
		aref figure = GetAttributeN(figures, n);
		string attr = figure.attr;
		if (CheckAttribute(&Items[index], attr))
		{
			aref at = TouchLib_Add(list, "f");
			at.key = figure.key;
			at.value = Items[index].(attr);
			at.digits = figure.digits;
			at.better = figure.better;
			at.unit = "";
			if (CheckAttribute(figure, "unit")) at.unit = figure.unit;
			if (against >= 0) { if (CheckAttribute(&Items[against], attr)) at.against = Items[against].(attr); }
			if (CheckAttribute(figure, "to"))
			{
				string end = figure.to;
				if (!CheckAttribute(&Items[index], end)) UiError("items: " + Items[index].id + " has " + attr + " without " + end);
				at.to = Items[index].(end);
				if (against >= 0) { if (CheckAttribute(&Items[against], end)) at.againstTo = Items[against].(end); }
			}
		}
	}
}

// The item's description: the text of the window's node describe.node where the window writes it alone, else the
// game's file of item texts describe.file with its potion's health (TEHO's window writes the description into one
// text with the figures and the weight).
string TouchLegItems_Text(aref ui, int index, bool described)
{
	aref describe;
	makearef(describe, ui.data.describe);
	if (CheckAttribute(describe, "node") && !described) return "";
	if (CheckAttribute(describe, "node")) return TouchLegLib_StockText(TouchLegLib_Text(TouchLegLib_Model(ui), describe.node));
	ref item = &Items[index];
	int file = LanguageOpenFile(describe.file);
	string text = GetAssembledString(LanguageConvertString(file, item.describe), item);
	if (CheckAttribute(item, "potion.health"))
	{
		string health = LanguageConvertString(file, "Potion parameters") + ": " + LanguageConvertString(file, "health value");
		if (stf(item.potion.health) >= 0) health += "+";
		text += TouchLib_Newline() + health + sti(item.potion.health);
	}
	LanguageCloseFile(file);
	return TouchLegLib_StockText(text);
}

// The figures of the item as the window's own table writes them, each under the game's picture of its kind.
void TouchLegItems_Stats(aref model, string node, aref detail)
{
	aref stats;
	makearef(stats, detail.stats);
	for (int k = 0; k < TouchLib_Count(model, node + ".rows"); k++)
	{
		aref row = TouchLib_Item(model, node + ".rows", k);
		aref cells;
		makearef(cells, row.cells);
		for (int n = 0; n < GetAttributesNum(cells); n++)
		{
			aref cell = GetAttributeN(cells, n);
			string value = TouchLib_Trim(UiOneLine(cell.text));
			if (value != "")
			{
				aref at = TouchLib_Add(stats, "s");
				at.value = value;
				aref image;
				makearef(image, at.image);
				if (!TouchLegLib_Image(cell, image)) UiError("items: a figure of " + node + " without its picture: " + value);
			}
		}
	}
}

// `described`: the game's window tells of row k now; else only what the items themselves hold is written.
void TouchLegItems_Detail(aref ui, ref chr, aref out, int k, bool described)
{
	aref model = TouchLegLib_Model(ui);
	aref data = TouchLegItems_Data(ui);
	aref at = TouchLib_Item(out, "rows", k);
	int index = sti(at.item);
	string group = at.group;
	aref detail;
	makearef(detail, out.detail);
	detail.row = k;
	detail.title = at.label;
	detail.image = "";
	aref image;
	makearef(image, detail.image);
	TouchLegLib_Picture(TouchLib_Item(model, "TABLE_ITEMS.rows", k), 0, image);
	if (described) TouchLegLib_NodeImage(model, "INFO_PIC", image);
	detail.slot = "";
	for (int s = 0; s < TouchLib_Count(out, "slots"); s++)
	{
		aref slot = TouchLib_Item(out, "slots", s);
		if (slot.group == group && detail.slot == "") detail.slot = slot.label;
	}
	detail.worn = at.worn;
	detail.told = described;
	detail.kind = "";
	if (CheckAttribute(data, "kinds." + group))
	{
		string attr = data.kinds.(group);
		if (CheckAttribute(&Items[index], attr)) detail.kind = XI_ConvertString(Items[index].(attr));
	}
	if (described && CheckAttribute(data, "type")) detail.kind = TouchLib_Trim(UiOneLine(TouchLegLib_Label(model, data.type)));
	detail.weight = "";
	if (CheckAttribute(&Items[index], "Weight")) detail.weight = Items[index].Weight;
	detail.against = "";
	TouchLegItems_Figures(ui, chr, index, out, detail);
	if (described && CheckAttribute(data, "stats")) TouchLegItems_Stats(model, data.stats, detail);
	detail.text = TouchLegItems_Text(ui, index, described);
	detail.term = "";
	detail.left = "";
	if (group == data.artefact.group && TouchLegItems_Timed(index))
	{
		detail.term = Items[index].time;
		if (IsEquipCharacterByArtefact(chr, Items[index].id))
			detail.left = GetCharacterSlotRemainTime(chr, GetCharacterEquipSlot(chr, Items[index].id));
	}
	aref action;
	makearef(action, detail.action);
	action.label = UiOneLine(TouchLegLib_Label(model, "EQUIP_BUTTON"));
	action.can = false;
	// Caribbean Legend hides the button for what its other buttons act on.
	if (described && CheckAttribute(model, "EQUIP_BUTTON")) action.can = UiOffers("EQUIP_BUTTON", "press");
	action.reason = "";
	if (CheckAttribute(model, "EQUIP_BUTTON.reason")) action.reason = model.EQUIP_BUTTON.reason;
	// Taking off a timed artefact uses it up (RemoveCharacterArtefactEquip); the game asks nothing, the screen warns.
	action.warn = sti(detail.worn) && detail.term != "";
	// The window's other buttons for the chosen item (data.more: Caribbean Legend's loading of a gun or a musket, its
	// map opened), as the game shows them.
	detail.more = "";
	if (sti(detail.worn)) TouchLegItems_Turn(ui, group, detail);
	if (!described) return;
	if (CheckAttribute(data, "discard")) TouchLegItems_Free(data, detail);
	if (!CheckAttribute(ui, "data.more")) return;
	object nodes;
	TouchLib_Words(ui.data.more, &nodes);
	aref more;
	makearef(more, detail.more);
	for (int m = 0; m < GetAttributesNum(&nodes); m++)
	{
		aref name = GetAttributeN(&nodes, m);
		string node = name.text;
		if (!CheckAttribute(model, node)) continue;
		aref button = TouchLib_Add(more, "m");
		button.id = node;
		button.label = UiOneLine(model.(node).label);
		button.can = UiOffers(node, "press");
		button.reason = model.(node).reason;
	}
}

// Whether the window lets the chosen item go, by the globals its own handler asks.
void TouchLegItems_Free(aref data, aref detail)
{
	detail.discard.can = false;
	detail.discard.reason = "";
	if (UiGameInt(data.discard.quest)) detail.discard.reason = XI_ConvertString(data.discard.questWords);
	else
	{
		if (UiGameInt(data.discard.free) > 0) detail.discard.can = true;
		else detail.discard.reason = XI_ConvertString(data.discard.wornWords);
	}
}

// The window of throwing away: with a field for several, a bare question for one.
void TouchLegItems_Discard(aref model, aref data, aref out)
{
	string ok = TouchLegLib_Exit(model, data.discard.ok);
	if (ok == "") return;
	out.discard.total = UiGameInt(data.discard.free);
	out.discard.field = CheckAttribute(model, "QTY_EDIT");
	out.discard.amount = 1;
	if (sti(out.discard.field))
	{
		// An empty field (the player cleared it) throws nothing.
		out.discard.amount = 0;
		if (UiHasAmount(model.QTY_EDIT.value)) out.discard.amount = UiAmount(model.QTY_EDIT.value, "QTY_EDIT");
	}
	out.discard.ok.can = UiOffers(ok, "press");
	out.discard.ok.reason = model.(ok).reason;
}

// "4.6 / 140": more is carried than the limit written beside it.
bool TouchLegItems_Over(string load)
{
	int at = findSubStr(load, "/", 0);
	if (at < 0) return false;
	return UiNumber(TouchLib_Cut(load, 0, at), "the weight carried") > UiNumber(TouchLib_Cut(load, at + 1, strlen(load)), "the weight limit");
}

void TouchAdpItems_State(aref ui, aref out)
{
	aref model = TouchLegLib_Model(ui);
	out.title = UiOneLine(TouchLegLib_Title(model));
	TouchLegLib_Sections(model, out);
	aref data = TouchLegItems_Data(ui);
	string load = UiOneLine(TouchLib_AfterColon(TouchLegLib_Label(model, data.load)));
	out.load = UiDecimal(load);
	out.over = TouchLegItems_Over(load);
	int listed = TouchLegLib_People(model, out);
	int shown = TouchLegItems_Shown(model, out, listed);
	out.shown = shown;
	out.picked = listed;
	out.waiting = listed >= 0 && listed != shown;
	if (sti(out.waiting))
	{
		// The game shows the person of the slot picked in its next frame (items.c ProcessFrame).
		string answer = UiAnswer();
		if (answer == "waiting" || answer == "applied") UiAwait();
	}
	aref person = TouchLib_Item(out, "people", shown);
	ref chr = GetCharacter(sti(person.character));
	object words;
	TouchLegLib_Tabs(model, &words, out);
	for (int n = 0; n < TouchLib_Count(out, "tabs"); n++)
	{
		aref tab = TouchLib_Item(out, "tabs", n);
		tab.icon = "";
		if (CheckAttribute(data, "tabs." + tab.id)) tab.icon = data.tabs.(tab.id);
	}
	TouchLegItems_Rows(ui, chr, out);
	TouchLegItems_Slots(ui, chr, out);
	for (int k = 0; k < TouchLib_Count(out, "rows"); k++)
	{
		aref at = TouchLib_Item(out, "rows", k);
		if (sti(at.selected)) TouchLegItems_Detail(ui, chr, out, k, true);
	}
	if (CheckAttribute(data, "discard")) TouchLegItems_Discard(model, data, out);
	if (CheckAttribute(data, "exchange")) TouchLegLib_ButtonAs(model, data.exchange, out, "exchange");
	if (CheckAttribute(model, "MAP_CAPTION") || CheckAttribute(model, "MAP_EXIT_BTN"))
	{
		out.map.title = UiOneLine(TouchLegLib_Label(model, "MAP_CAPTION"));
		out.map.text = UiOneLine(TouchLegLib_Label(model, "MAP_TEXT"));
		aref image;
		makearef(image, out.map.image);
		out.map.image = "";
		TouchLegLib_NodeImage(model, "MAP_PICTURE", image);
	}
}

void TouchAdpItems_Select(aref ui, int row)
{
	TouchLegLib_Choose(TouchLegLib_Model(ui), "TABLE_ITEMS", row);
}

void TouchAdpItems_Describe(aref ui, aref out, int row)
{
	DeleteAttribute(out, "detail");
	aref person = TouchLib_Item(out, "people", sti(out.shown));
	TouchLegItems_Detail(ui, GetCharacter(sti(person.character)), out, row, false);
}

void TouchAdpItems_Discard(aref ui, int row)
{
	TouchLegLib_Act(TouchLegLib_Model(ui), "TABLE_ITEMS", row, "activate");
}

void TouchAdpItems_DiscardAmount(aref ui, int amount)
{
	UiSend("QTY_EDIT", "edit", "" + amount);
}

void TouchAdpItems_DiscardEnd(aref ui, bool thrown)
{
	string nodes = ui.data.discard.cancel;
	if (thrown) nodes = ui.data.discard.ok;
	UiSend(TouchLegLib_Exit(TouchLegLib_Model(ui), nodes), "press", "");
}

// The game's button acts on the row it was answered for: the engine lets the press through only while that row is
// still the chosen one.
void TouchAdpItems_Act(aref ui)
{
	aref model = TouchLegLib_Model(ui);
	int k = TouchLegLib_Selected(model, "TABLE_ITEMS");
	if (k < 0) UiError("items: the game's action without a row chosen");
	aref row = TouchLib_Item(model, "TABLE_ITEMS.rows", k);
	UiSend("EQUIP_BUTTON", "press", row.id);
}

void TouchAdpItems_More(aref ui, string button)
{
	UiSend(button, "press", "");
}

// The hat's switch, or the picture that is the button of the weapon taken up first.
void TouchAdpItems_Turn(aref ui, string node)
{
	aref model = TouchLegLib_Model(ui);
	if (CheckAttribute(ui, "data.show.node")) { if (node == ui.data.show.node)
	{
		aref show;
		makearef(show, ui.data.show);
		TouchLegLib_OptionToggle(ui, node, 0, TouchLegItems_Off(model, show));
		return;
	} }
	UiSend(node, "press", "");
}

void TouchAdpItems_Exchange(aref ui)
{
	UiSend(ui.data.exchange, "press", "");
}

void TouchAdpItems_Tab(aref ui, int tab)
{
	aref model = TouchLegLib_Model(ui);
	object words, state;
	TouchLegLib_Tabs(model, &words, &state);
	aref at = TouchLib_Item(&state, "tabs", tab);
	UiSend(at.node, "press", "");
}

void TouchAdpItems_Person(aref ui, int person)
{
	aref model = TouchLegLib_Model(ui);
	object state;
	TouchLegLib_People(model, &state);
	TouchLegLib_PickPerson(model, &state, person);
}

void TouchAdpItems_CloseMap(aref ui)
{
	if (UiOffers("MAP_EXIT_BTN", "press")) UiSend("MAP_EXIT_BTN", "press", "");
}

void TouchAdpItems_Section(aref ui, string section)
{
	TouchLegLib_Section(TouchLegLib_Model(ui), section);
}

void TouchAdpItems_Leave(aref ui)
{
	if (CheckAttribute(ui, "model.EXIT_BTN")) { if (UiOffers("EXIT_BTN", "press")) { UiSend("EXIT_BTN", "press", ""); return; } }
	UiBack("");
}

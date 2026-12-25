// SPDX-License-Identifier: GPL-3.0-only
// Alchemy from the interface alchemy as Caribbean Legend has it: the known recipes stand four to a row of its table (a
// cell's itemIndex), the item shown and how many of it can be made are its own globals, the parts are the item's
// component.*, a part used as a tool is a thing the hero once found. The making is a work of a few seconds that the
// game plays in its window (xiOperationBusy). Implements contracts/alchemy.c.

object TouchClAlchemy; // .make: the batches given to the game's amount, its button not pressed yet

string TouchClAlchemy_Cell(int row, int column)
{
	return "TABLE_RECIPES.tr" + (row + 1) + ".td" + column + ".itemIndex";
}

// What a batch of `item` takes: .id, .have, .per, .tool (not used up) or .returns (comes back from the making).
void TouchClAlchemy_Parts(ref item, aref out)
{
	aref components;
	makearef(components, item.component);
	for (int n = 0; n < GetAttributesNum(components); n++)
	{
		aref component = GetAttributeN(components, n);
		object part = {id = component.id, have = 1, per = 1, tool = false, returns = false};
		if (component.use == "Component")
		{
			part.per = sti(component.qty);
			if (UiGameInt("IsShipSafeReachable")) part.have = PCharItemsTotal(component.id);
			else part.have = GetCharacterFreeItem(GetMainCharacter(), component.id);
		}
		else if (component.use == "AlchemyTool")
		{
			part.tool = true;
			part.have = ALCH_HasTool(component.id);
		}
		else part.returns = true;
		aref at = TouchLib_Add(out, "p");
		CopyAttributes(at, &part);
	}
}

void TouchClAlchemy_Item(int index, aref out)
{
	out.key = Items[index].id;
	out.label = GetConvertStr(Items[index].name, "ItemsDescribe.txt");
	out.image.kind = "atlas";
	out.image.group = Items[index].picTexture;
	out.image.image = "itm" + Items[index].picIndex;
}

// Every recipe the table names, with the row and the column of its cell.
void TouchClAlchemy_Recipes(aref model, aref out)
{
	for (int k = 0; k < TouchLib_Count(model, "TABLE_RECIPES.rows"); k++)
	{
		aref row = TouchLib_Item(model, "TABLE_RECIPES.rows", k);
		for (int column = 1; column <= 4; column++)
		{
			string cell = TouchClAlchemy_Cell(sti(row.index), column);
			if (!CheckAttribute(&GameInterface, cell)) continue; // a recipe not learned yet
			aref at = TouchLib_Add(out, "r");
			TouchClAlchemy_Item(sti(GameInterface.(cell)), at);
			at.kind = "";
			at.row = row.index;
			at.column = column;
			at.can = CheckAttribute(row, "offers.cell");
			at.selected = false;
		}
	}
}

// The tools of the craft, found or not, in the game's order.
void TouchClAlchemy_Tools(aref model, aref out)
{
	out.title = TouchLegLib_Label(model, "TITLE_TOOLS");
	aref tools = ALCH_GetTools();
	for (int k = 0; k < GetAttributesNum(tools); k++)
	{
		aref tool = GetAttributeN(tools, k);
		string id = GetAttributeName(tool);
		aref at = TouchLib_Add(out, "t");
		at.label = GetConvertStr(Items[GetItemIndex(id)].name, "ItemsDescribe.txt");
		at.have = ALCH_HasTool(id);
	}
}

void TouchAdpAlchemy_State(aref ui, aref out)
{
	aref model = TouchLegLib_Model(ui);
	DeleteAttribute(out, "");
	out.title = TouchLib_Trim(TouchLegLib_Label(model, "TITLE"));
	out.batches = 0;
	aref recipes, tools;
	makearef(recipes, out.recipes);
	TouchClAlchemy_Recipes(model, recipes);
	makearef(tools, out.tools);
	TouchClAlchemy_Tools(model, tools);
	TouchClAlchemy_Press();
	out.working = UiGameInt("xiOperationBusy") || CheckAttribute(&TouchClAlchemy, "make");
	out.work = TouchLegLib_Label(model, "OPERATION_TEXT");
	if (!CheckAttribute(model, "ITEM_NAME")) return; // the window shows no recipe
	int made = UiGameInt("currentItem.index");
	int k = TouchLib_Find(out, "recipes", "key", Items[made].id);
	if (k < 0) UiError("alchemy: the recipe shown (" + Items[made].id + ") is not in the game's table");
	aref shown = TouchLib_Item(out, "recipes", k);
	shown.selected = true;
	string about = "";
	for (int d = 1; CheckAttribute(model, "DESCRIPTOR_" + d + "_VALUE"); d++)
	{
		if (about != "") about = about + " · ";
		about = about + TouchLegLib_Label(model, "DESCRIPTOR_" + d + "_VALUE");
	}
	aref recipe;
	makearef(recipe, out.recipe);
	TouchClAlchemy_Item(made, recipe);
	recipe.yield = 1;
	if (CheckAttribute(&Items[made], "multiobject.qty")) recipe.yield = sti(Items[made].multiobject.qty);
	recipe.text = TouchLegLib_StockText(GetConvertStr(Items[made].describe, "ItemsDescribe.txt"));
	if (about != "") recipe.text = about + TouchLib_Newline() + TouchLib_Newline() + recipe.text;
	object taken;
	TouchClAlchemy_Parts(&Items[made], &taken);
	aref parts;
	makearef(parts, out.parts);
	for (int n = 0; n < GetAttributesNum(&taken); n++)
	{
		aref from = GetAttributeN(&taken, n);
		aref part = TouchLib_Add(parts, "p");
		TouchClAlchemy_Item(GetItemIndex(from.id), part);
		part.have = from.have;
		part.per = from.per;
		part.catalyst = from.tool;
		part.returns = from.returns;
	}
	out.batches = UiGameInt("maxQtyToCraft");
	if (sti(out.batches) < 0) out.batches = 0; // the game's "not counted": the recipe takes nothing it counts
}

void TouchAdpAlchemy_Choose(aref ui, int recipe)
{
	object recipes;
	aref model = TouchLegLib_Model(ui);
	TouchClAlchemy_Recipes(model, &recipes);
	if (recipe < 0 || recipe >= GetAttributesNum(&recipes)) UiError("alchemy: no recipe " + recipe);
	aref at = GetAttributeN(&recipes, recipe);
	object action = {node = "TABLE_RECIPES", row = at.row, verb = "cell", value = at.column};
	UiSendTo(&action);
}

int TouchAdpAlchemy_Most(aref ui, string recipe)
{
	object parts;
	TouchClAlchemy_Parts(&Items[GetItemIndex(recipe)], &parts);
	int most = -1;
	for (int n = 0; n < GetAttributesNum(&parts); n++)
	{
		aref part = GetAttributeN(&parts, n);
		int makes = sti(part.have) / sti(part.per);
		if (sti(part.tool) && makes > 0 || sti(part.returns)) continue; // sets no limit
		if (most < 0 || makes < most) most = makes;
	}
	if (most < 0) return 0;
	return most;
}

int TouchAdpAlchemy_Minutes(aref ui, int batches)
{
	return 0; // no time of the game's day
}

// The game's window opens its button only when the amount moves by its arrow: the box takes one less, the arrow the
// last, and the button is pressed once it is offered.
bool TouchAdpAlchemy_Make(aref ui, int batches)
{
	if (batches < 1) return false;
	object amount = {node = "QTY_EDIT", verb = "edit", value = "" + (batches - 1)};
	UiSendTo(&amount);
	object more = {node = "QTY_REMOVE_BUTTON", verb = "press", value = ""};
	UiSendTo(&more);
	TouchClAlchemy.make = batches;
	return true;
}

void TouchClAlchemy_Press()
{
	if (UiFirst()) DeleteAttribute(&TouchClAlchemy, "");
	if (!CheckAttribute(&TouchClAlchemy, "make")) return;
	if (UiAnswer() == "waiting") { UiAwait(); return; }
	int batches = sti(TouchClAlchemy.make);
	DeleteAttribute(&TouchClAlchemy, "make");
	if (UiGameInt("GameInterface.qty_edit.str") != batches || !UiOffers("CREATE_BUTTON", "press"))
		UiError("alchemy: the game did not take " + batches + " to make");
	UiSend("CREATE_BUTTON", "press", "");
	UiAwait();
}

void TouchAdpAlchemy_Leave(aref ui)
{
	UiBack(TouchLegLib_Exit(TouchLegLib_Model(ui), "EXIT_BTN"));
}

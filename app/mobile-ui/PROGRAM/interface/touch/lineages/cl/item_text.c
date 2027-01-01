// SPDX-License-Identifier: GPL-3.0-only
// Caribbean Legend's text of an item (utils/items/items.c), its words of the item's own filled in. Implements
// contracts/item_text.c.

string TouchAdpItemText_Of(int item)
{
	return TouchLegLib_StockText(UiPlainText(GetItemDescr(item)));
}

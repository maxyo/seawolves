// SPDX-License-Identifier: GPL-3.0-only
// The game's text of an item (utilite.c). Implements contracts/item_text.c.

string TouchAdpItemText_Of(int item)
{
	return TouchLegLib_StockText(GetItemDescribe(item));
}

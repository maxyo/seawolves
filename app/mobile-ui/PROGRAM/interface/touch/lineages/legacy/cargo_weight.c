// SPDX-License-Identifier: GPL-3.0-only
// Goods weigh whole hundredweights by the pack, shown as they are kept. Implements contracts/cargo_weight.c.

string TouchAdpCargoWeight_Of(int good, int pieces)
{
	return "" + GetGoodWeightByType(good, pieces);
}

string TouchAdpCargoWeight_Unit()
{
	return " " + UiText("transfer.cwt");
}

// "Вес 1 ц, пачка 20 шт.": the word is written into the game's scripts, the same in every language.
string TouchAdpCargoWeight_Line(int good, int pieces)
{
	if (pieces <= 1) return "";
	return ", пачка " + pieces;
}

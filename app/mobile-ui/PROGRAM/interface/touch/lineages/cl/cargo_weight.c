// SPDX-License-Identifier: GPL-3.0-only
// Caribbean Legend keeps its weights in tenths of what its windows show, and shows them without a unit (its
// numbers_formatter.c). Implements contracts/cargo_weight.c.

string TouchAdpCargoWeight_Of(int good, int pieces)
{
	return XI_CargoWeightExact(GetGoodWeightByType(good, pieces));
}

string TouchAdpCargoWeight_Unit()
{
	return "";
}

string TouchAdpCargoWeight_Line(int good, int pieces)
{
	return XI_ConvertString("weight") + " " + TouchAdpCargoWeight_Of(good, pieces);
}

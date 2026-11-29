// SPDX-License-Identifier: GPL-3.0-only
// The world map's own facts of the common set (contracts/map_facts.c): its games show none beside the engine's.

void TouchAdpMapFacts_Read(string island, aref out)
{
	out.area = "";
	out.date = "";
	out.coordinates = "";
	out.food = -1;
	out.rum = -1;
	out.medicine = -1;
}

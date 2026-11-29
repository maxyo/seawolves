// SPDX-License-Identifier: GPL-3.0-only
// Caribbean Legend's world map facts (replaces lineages/legacy/map_facts.c): what its map interface writes into its
// own HUD group wm_hud of BattleInterface: the area its ShipInArea names, the date in its month names (the engine's
// wind interface has none from it), the coordinates its wdmCoordUpdate writes (dashes for what the hero's instruments
// cannot tell; its first update comes a moment after the map opens), the days of food, rum and medicine its
// WM_SetSuppliesData counts (it answers none of the engine's supply events), the season's picture of its HUD. A text
// or picture the game has not written yet is none.

string TouchClMapFacts_Text(string name)
{
	if (!CheckAttribute(&BattleInterface, "dynamic.wm_hud.texts." + name + ".text")) return "";
	return BattleInterface.dynamic.wm_hud.texts.(name).text;
}

// Days of a supply as the game wrote them, -1 none.
int TouchClMapFacts_Days(string name)
{
	string days = TouchClMapFacts_Text(name);
	if (days == "") return -1;
	return UiAmount(days, "days of " + name);
}

void TouchAdpMapFacts_Read(string island, aref out)
{
	out.area = TouchClMapFacts_Text("area");
	out.date = TouchClMapFacts_Text("date");
	out.coordinates = TouchClMapFacts_Text("coord");
	out.food = TouchClMapFacts_Days("food");
	out.rum = TouchClMapFacts_Days("rum");
	out.medicine = TouchClMapFacts_Days("medicament");
	TouchClMapFacts_Season(out);
}

// The season the game's HUD shows (its picture only: the game names a season in no text of the map).
void TouchClMapFacts_Season(aref out)
{
	if (!CheckAttribute(&BattleInterface, "dynamic.wm_hud.images.season_cur.picture")) return;
	aref picture;
	makearef(picture, BattleInterface.dynamic.wm_hud.images.season_cur);
	if (picture.picture == "" || !CheckAttribute(picture, "group")) return;
	out.season.group = picture.group;
	out.season.image = picture.picture;
}

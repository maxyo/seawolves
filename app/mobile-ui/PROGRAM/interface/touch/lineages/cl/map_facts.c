// SPDX-License-Identifier: GPL-3.0-only
// Caribbean Legend's world map facts (replaces lineages/legacy/map_facts.c): what its map interface writes into its
// own HUD group wm_hud of BattleInterface: the area its ShipInArea names, the coordinates its wdmCoordUpdate writes
// (dashes for what the hero's instruments cannot tell), the days of medicine its WM_SetSuppliesData counts.

void TouchAdpMapFacts_Read(string island, aref out)
{
	string group = "BattleInterface.dynamic.wm_hud.texts.";
	out.area = UiGameText(group + "area.text");
	out.coordinates = UiGameText(group + "coord.text");
	out.medicine = UiGameInt(group + "medicament.text");
}

// SPDX-License-Identifier: GPL-3.0-only
// The exchange of Caribbean Legend's ship screen: what its ship.c ShipChange asks before it opens a window (a ship not
// at anchor, a companion's, the hero with a ship); its refusals are that window's text. Implements
// contracts/ship_change.c.

bool TouchAdpShipChange_Offered(ref chr)
{
	ref hero = GetMainCharacter();
	return !CheckAttribute(hero, "SystemInfo.ShowShip") && chr.id != hero.id && sti(hero.ship.type) != SHIP_NOTUSED;
}

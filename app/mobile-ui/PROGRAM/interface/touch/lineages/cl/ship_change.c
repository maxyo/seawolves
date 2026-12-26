// SPDX-License-Identifier: GPL-3.0-only
// The exchange of Caribbean Legend's ship screen: what its ship.c ShipChange asks before it opens a window (a ship not
// at anchor, a companion's, the hero with a ship); its refusals are that window's text. Implements
// contracts/ship_change.c.

bool TouchAdpShipChange_Offered(ref chr)
{
	ref hero = GetMainCharacter();
	return !CheckAttribute(hero, "SystemInfo.ShowShip") && chr.id != hero.id && sti(hero.ship.type) != SHIP_NOTUSED;
}

// ship.c XI_ShipChangeCaptainShow, a press of the captain's portrait: it only knocks for the hero, a captain who stays
// where they are and one who is no companion.
bool TouchAdpShipChange_Captain(ref chr)
{
	return !IsMainCharacter(chr) && GetRemovable(chr) && IsCompanion(chr);
}

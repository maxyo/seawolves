// SPDX-License-Identifier: GPL-3.0-only
// The standing as the game's nations window reads it: ChangeCharacterNationReputation with no change.
int TouchAdpNationsStanding_Score(int nation)
{
	return ChangeCharacterNationReputation(GetMainCharacter(), nation, 0);
}

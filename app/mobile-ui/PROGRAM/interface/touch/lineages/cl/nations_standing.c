// SPDX-License-Identifier: GPL-3.0-only
// Caribbean Legend's ChangeCharacterNationReputation takes whether to notify the change: no change, no notice.
int TouchAdpNationsStanding_Score(int nation)
{
	return ChangeCharacterNationReputation(GetMainCharacter(), nation, 0, false);
}

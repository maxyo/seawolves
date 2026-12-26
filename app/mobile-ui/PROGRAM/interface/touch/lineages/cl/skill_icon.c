// SPDX-License-Identifier: GPL-3.0-only
// Caribbean Legend has medicine under the id Defence and wits under the id Sneak. Implements contracts/skill_icon.c.

string TouchAdpSkillIcon_Of(string id)
{
	switch (id)
	{
		case "Defence": return "medicine";
		case "Sneak": return "thought";
	}
	return TouchLib_SkillIcon(id);
}

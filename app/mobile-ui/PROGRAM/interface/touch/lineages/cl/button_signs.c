// SPDX-License-Identifier: GPL-3.0-only
// Caribbean Legend's set: what its texts call the controls. The game writes the key bound to a control into its lessons,
// tasks and tips; the player here has the buttons of the screen, so the three functions the game asks (scripts.json,
// standsIn) answer with the sign of the button that does the same (design/signs.json), whatever key is bound.

// The signs of the control's button, or where it is reached; "" for a control the screen has no button for.
string TouchClButtonSigns_Button(string control)
{
	switch (control)
	{
		case "ChrForward": return UiSign("stick-up"); break;
		case "ChrBackward": return UiSign("stick-down"); break;
		case "ChrStrafeLeft": return UiSign("stick-left"); break;
		case "ChrStrafeRight": return UiSign("stick-right"); break;
		case "ChrSprint": return UiSign("run"); break;

		case "Ship_TurnLeft": return UiSign("wheel-left"); break;
		case "Ship_TurnRight": return UiSign("wheel-right"); break;
		case "Ship_SailUp": return UiSign("sail-full"); break;
		case "Ship_SailDown": return UiSign("sail-furled"); break;
		case "Ship_Fire": return UiSign("cannon"); break;
		case "FireCamera_Set": return UiSign("accuracy"); break;
		case "hk_charge1": return UiSign("ammo"); break;
		case "hk_charge2": return UiSign("grape"); break;
		case "hk_charge3": return UiSign("chain"); break;
		case "hk_charge4": return UiSign("bomb"); break;

		case "TimeScale": return UiSign("hourglass"); break;
		case "TimeScaleFasterBA": return UiSign("hourglass"); break;
		case "TimeScaleSlowerBA": return UiSign("hourglass"); break;

		case "ShowQuestTracker": return UiSign("quest"); break;
		case "Inventory": return UiSign("hero"); break;
		case "Abilities": return UiSign("hero"); break;
		case "Nations": return UiSign("hero"); break;
		case "ShipState": return UiSign("ship-screen"); break;
		case "QuestBook": return UiSign("hero") + " " + UiSign("journal"); break;
		case "Alchemy": return UiSign("hand") + " " + UiSign("retort"); break;
		case "MapView": return UiSign("hand") + " " + UiSign("map"); break;
		case "LICommandsActivate": return UiSign("hand"); break;
		case "BICommandsActivate": return UiSign("orders"); break;
		case "BOAL_DeadSearch": return UiSign("search"); break;
		case "WMapCancel": return UiSign("sea-exit"); break;

		case "ChrAttackFast": return UiSign("attack-fast"); break;
		case "ChrAltAttackBase": return UiSign("attack-fast"); break;
		case "ChrAttackForce": return UiSign("attack-heavy"); break;
		case "ChrAttackBase": return UiSign("attack-heavy"); break;
		case "ChrAttackBreak": return UiSign("attack-pierce"); break;
		case "ChrAttackBreakBase": return UiSign("attack-pierce"); break;
		case "ChrAttackRound": return UiSign("attack-round"); break;
		case "ChrParry": return UiSign("parry"); break;
		case "ChrBlock": return UiSign("block"); break;
		case "ChrFire": return UiSign("pistol"); break;
		case "ChrAiming": return UiSign("accuracy"); break;
		case "ChrAimingShot": return UiSign("fire"); break;
		case "ChrFightMode": return UiSign("sabre"); break;
		case "ChrSwitchFightMode": return UiSign("exchange"); break;
		case "BOAL_UsePotion": return UiSign("potion"); break;
		case "PotionChanger": return UiSign("potion"); break;
		case "BOAL_ActivateRush": return UiSign("flame"); break;
	}
	return "";
}

// Without a button, the control's own name as the game's key settings write it: «Обыск трупа».
string TouchClButtonSigns_Named(string control)
{
	string signs = TouchClButtonSigns_Button(control);
	if (signs != "") return signs;
	return "«" + GetConvertStr(control, "ControlsNames.txt") + "»";
}

string TouchClButtonSigns_InGroup(string control, string group)
{
	return TouchClButtonSigns_Named(control);
}

// The game's note «(hold)» is of its keys: a button is pressed as it is drawn.
bool TouchClButtonSigns_Held(string control, string group = "")
{
	if (TouchClButtonSigns_Button(control) != "") return false;
	return CI_IsControlHold(control, group);
}

// SPDX-License-Identifier: GPL-3.0-only
// What the HUD scenes share: a reading laid into a prop, the time acceleration button.

// Field `field` of `at` is a reading (one or several, space-separated, each with its format) the runtime lays in.
aref TouchLib_Reading(aref at, string field, string reading, string as)
{
	aref value;
	makearef(value, at.(field));
	value.reading = reading;
	value.as = as;
	return value;
}

// The list of tasks the game keeps over the gameplay (its tutorial's exercise), where the layout has its place; whether
// there is one now.
bool TouchLib_GameTask(aref view)
{
	object task;
	UiState("gameTask", &task);
	if (TouchLib_Count(&task, "steps") == 0) return false;
	aref card;
	makearef(card, view.elements.task);
	CopyAttributes(card, &task);
	DeleteAttribute(card, "tracked");
	return true;
}

// The task shown is a quest's: as long as the game wrote it, and there until the player puts it away.
bool TouchLib_TaskTracked()
{
	object task;
	UiState("gameTask", &task);
	return TouchLib_Count(&task, "steps") > 0 && sti(task.tracked);
}

// The game's time acceleration in four steps: the "time" button shows the scale the engine runs at (`scale`, the
// state's figure), a tap asks for the next of x1, x2, x4, x8 (the game's scripts clamp it to their limits), or, where
// it `slows`, for x0.5 and back. Offered when the gameplay binds all four; returns the control a tap sends, "" for no
// button.
string TouchLib_TimeScale(aref view, aref play, string scale, bool slows)
{
	if (scale == "") return "";
	string steps[4] = {"TimeScaleX1", "TimeScaleX2", "TimeScaleX4", "TimeScaleX8"};
	for (int i = 0; i < 4; i++)
		if (!CheckAttribute(play, "controls." + steps[i])) return "";
	float figure = stf(scale);
	int current = 3;
	if (figure < 6.0) current = 2;
	if (figure < 3.0) current = 1;
	if (figure < 1.5) current = 0;
	view.elements.time.badge = "×" + scale;
	view.elements.time.variant = "normal";
	if (current > 0 || figure < 1.0) view.elements.time.variant = "active";
	UiOn("time", "click");
	if (figure < 1.0) return "TimeScaleX1";
	if (slows)
	{
		if (current > 0) return "TimeScaleX1";
		return "TimeScaleHalf";
	}
	return steps[(current + 1) % 4];
}

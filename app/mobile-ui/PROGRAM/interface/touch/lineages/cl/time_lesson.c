// SPDX-License-Identifier: GPL-3.0-only
// Caribbean Legend's lesson of the time acceleration (replaces lineages/legacy/time_lesson.c): the prologue's
// exercise, whose step the game keeps in objTask.sea: 3_TimeScale waits for the switch off, 5_TimeScale for the usual
// speed after x6, by the slower key or the switch.

bool TouchClTimeLesson_At(string step)
{
	return CheckAttribute(&objTask, "sea") && objTask.sea == step;
}

bool TouchAdpTimeLesson_SwitchOff()
{
	return TouchClTimeLesson_At("3_TimeScale") || TouchClTimeLesson_At("5_TimeScale");
}

// «Press A to slow down, or B» names one button twice: the game's own words for the switch off say what is left to do.
void TouchAdpTimeLesson_Task(aref task)
{
	if (!TouchClTimeLesson_At("5_TimeScale")) return;
	int last = TouchLib_Count(task, "steps") - 1;
	if (last < 0) return;
	aref step = TouchLib_Item(task, "steps", last);
	step.text = StringFromKey("Tutorial_5", UiSign("hourglass"));
}

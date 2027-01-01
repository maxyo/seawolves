// SPDX-License-Identifier: GPL-3.0-only
// The running game's lesson of the time acceleration (provides "adapter:time_lesson", a part each game's set replaces).
// It is written for two keys, on/off and faster/slower; the screen has one button, which goes round. SwitchOff(): the
// lesson waits for the time to run as usual again, so the next tap is that. Task(task): its words in the HUD's list of
// tasks (.steps), where they speak of a key the screen has not.
extern bool TouchAdpTimeLesson_SwitchOff();
extern void TouchAdpTimeLesson_Task(aref task);

// SPDX-License-Identifier: GPL-3.0-only
// Rest from the interface tavernwait: the game's hour slider, its OK and its Cancel. Implements contracts/rest.c,
// which it does not include: a segment cannot define what it declares extern.

// A slider moved: the game answers in its next frame (its eSlideChange is a posted event, and iHourWait and the text
// follow it), so the build of the frame the move was applied in is not drawn.
object TouchLegRest;

int TouchLegRest_Range(aref slider)
{
	int range = sti(slider.max) - sti(slider.min);
	if (range < 1) UiError("rest: HOURS_SLIDE has no range");
	return range;
}

void TouchAdpRest_State(aref ui, aref out)
{
	DeleteAttribute(out, "");
	// the hours the game's slider handler made of its position (TavernWait.c), a global of the interface
	out.hours = UiGameInt("iHourWait");
	out.canGo = UiOffers("OK_BTN", "press");
	out.reason = ui.model.OK_BTN.reason;
	out.note = "";
	if (CheckAttribute(ui, "model.INFO_TEXT")) out.note = ui.model.INFO_TEXT.label;
	out.kind = "";
	if (CheckAttribute(ui, "model.TIME_CHECK")) TouchLegRest_Kinds(ui, out);
	string answer = UiAnswer();
	if (answer == "" || answer == "refused") TouchLegRest.slid = false;
	if (answer != "applied") return;
	// A kind of rest chosen moves the slider too, and the hours follow it another frame later.
	bool follows = out.kind == "hours" || out.kind == "days";
	if (follows) follows = sti(ui.model.HOURS_SLIDE.value) - sti(ui.model.HOURS_SLIDE.min) + 1 != sti(out.hours);
	if (sti(TouchLegRest.slid) || follows) UiAwait();
	TouchLegRest.slid = false;
}

// A window that also rests until night or morning and for days (its switch TIME_CHECK, in this order).
string TouchLegRest_KindIds[4] = {"night", "morning", "hours", "days"};

void TouchLegRest_Kinds(aref ui, aref out)
{
	aref model = TouchLegLib_Model(ui);
	string where = TouchLib_Trim(TouchLegLib_Label(model, "DAYS_INFO")); // "(only in a tavern)"
	if (TouchLib_StartsWith(where, "(") && TouchLib_EndsWith(where, ")")) where = TouchLib_Cut(where, 1, strlen(where) - 1);
	aref kinds;
	makearef(kinds, out.kinds);
	for (int k = 0; k < 4; k++)
	{
		aref row = TouchLib_Item(model, "TIME_CHECK.rows", k);
		object kind = {id = TouchLegRest_KindIds[k], can = sti(row.enabled), reason = ""};
		if (!sti(kind.can)) kind.reason = where;
		if (row.value == "1") out.kind = kind.id;
		aref at = TouchLib_Add(kinds, "k");
		CopyAttributes(at, &kind);
	}
	out.now = TouchLegLib_Label(model, "CURRENT_DATE_CAPTION");
	out.until = TouchLegLib_Label(model, "RESTTIME_TEXT");
}

void TouchAdpRest_Kind(aref ui, string kind)
{
	for (int k = 0; k < 4; k++)
		if (TouchLegRest_KindIds[k] == kind) TouchLegLib_OptionToggle(ui, "TIME_CHECK", k, true);
	TouchLegRest.slid = true;
}

// The slider spans a day: the smallest position of its share that still gives the hours (the game exposes no position
// for an hour count; State reads back what the game made of it). With the kinds it counts hours or days from one.
bool TouchAdpRest_Choose(aref ui, int hours)
{
	aref slider;
	makearef(slider, ui.model.HOURS_SLIDE);
	int at = (hours * TouchLegRest_Range(slider) + 23) / 24 + sti(slider.min);
	if (CheckAttribute(ui, "model.TIME_CHECK")) at = hours - 1 + sti(slider.min);
	if (at > sti(slider.max)) at = sti(slider.max);
	if (at == sti(slider.value)) return false;
	UiSend("HOURS_SLIDE", "set", "" + at);
	TouchLegRest.slid = true;
	return true;
}

void TouchAdpRest_Go(aref ui)
{
	UiSend("OK_BTN", "press", "");
}

void TouchAdpRest_Close(aref ui)
{
	UiBack(TouchLegLib_Exit(TouchLegLib_Model(ui), "CANCEL_BTN EXIT_BTN"));
}

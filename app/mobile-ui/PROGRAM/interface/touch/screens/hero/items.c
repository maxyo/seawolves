// SPDX-License-Identifier: GPL-3.0-only
// Items, a hero section: what is worn in every slot (a tap lists what fits there), the things carried as pictures under
// the game's categories, and one of them open: its figures against what is worn, its text, the game's action on it. One is
// always open while there is any; the game's map window and its window of throwing away come over them; the header
// switches between the people whose things the game shows.

#event_handler("UiBuild", "TouchItems_Build");
#event_handler("UiTap", "TouchItems_Tap");

// The adapter's state of the last build (.game), the slot whose items the list shows (.filter, its id; "" all) and
// whose things they were (.who), the people's list open (.open); the item last open (.last, its id) and its place among
// the rows (.place), the row the screen chose itself while the game is still to describe it (.asked, its id, "" none),
// in the answer to a tap (.chain).
object TouchItems;
object TouchItems_View;
object TouchItems_Header; // the section tapped while the game opens it (TouchLib_Section)

// A figure as the game's numbers are written: `digits` after the point.
string TouchItems_Number(float value, int digits)
{
	if (digits > 0) return UiDecimal(Sprintf("%.1f", value));
	return UiDecimal(Sprintf("%.0f", value));
}

// Whether row k is listed under the slot filter: what fits the slot, and of what is worn only what this slot holds.
bool TouchItems_Fits(aref game, aref at, int k)
{
	if (TouchItems.filter == "") return true;
	aref slot = TouchLib_Item(game, "slots", TouchLib_Find(game, "slots", "id", TouchItems.filter));
	if (at.group != slot.group) return false;
	if (slot.place != "" && at.place != "" && slot.place != at.place) return false;
	if (!sti(at.worn)) return true;
	return sti(slot.row) == k;
}

// The slot takes the open item: the one that holds it, or any its kind goes to.
bool TouchItems_Takes(aref slot, aref row, int k)
{
	if (sti(row.worn)) return sti(slot.row) == k;
	if (row.group == "" || slot.group != row.group) return false;
	return slot.place == "" || row.place == "" || slot.place == row.place;
}

void TouchItems_Slots(aref game, aref view)
{
	aref slots;
	makearef(slots, view.slots);
	int open = TouchLib_Selected(game, "rows");
	for (int k = 0; k < TouchLib_Count(game, "slots"); k++)
	{
		aref slot = TouchLib_Item(game, "slots", k);
		aref at = TouchLib_Add(slots, "s");
		at.id = slot.id;
		at.label = slot.label;
		at.days = "";
		if (slot.days != "") at.days = slot.days + " " + UiText("common.days_short");
		at.icon = slot.icon;
		at.selected = TouchItems.filter == slot.id;
		at.takes = false;
		if (open >= 0) at.takes = TouchItems_Takes(slot, TouchLib_Item(game, "rows", open), open);
		if (CheckAttribute(slot, "image")) TouchLib_Copy(at, "image", slot, "image");
	}
}

void TouchItems_Rows(aref game, aref view)
{
	aref rows;
	makearef(rows, view.rows);
	for (int k = 0; k < TouchLib_Count(game, "rows"); k++)
	{
		aref row = TouchLib_Item(game, "rows", k);
		if (TouchItems_Fits(game, row, k))
		{
			aref at = TouchLib_Add(rows, "r");
			at.id = row.id;
			at.selected = row.selected;
			at.label = row.label;
			TouchLib_Copy(at, "image", row, "image");
			at.badge = "";
			if (sti(row.worn)) at.badge = "check";
			else { if (sti(row.quest)) at.badge = "quest"; }
			at.count = "";
			if (sti(row.count) > 1) at.count = "×" + row.count;
		}
	}
	view.empty.icon = "chest";
	view.empty.text = UiText("items.none");
	if (TouchItems.filter == "") return;
	aref slot = TouchLib_Item(game, "slots", TouchLib_Find(game, "slots", "id", TouchItems.filter));
	view.empty.icon = slot.icon;
	view.empty.text = UiText("items.none_fits");
	view.filter.label = slot.label;
	view.filter.icon = slot.icon;
}

void TouchItems_Figure(aref figures, string key, string value)
{
	aref at = TouchLib_Add(figures, "f");
	at.k = key;
	at.v = value;
}

// The figures, each with its difference from the worn one: green where the item is better, red where worse; a figure
// with no better side keeps its difference plain.
void TouchItems_Compared(aref detail, aref figures)
{
	for (int n = 0; n < TouchLib_Count(detail, "figures"); n++)
	{
		aref figure = TouchLib_Item(detail, "figures", n);
		int digits = sti(figure.digits);
		float value = stf(figure.value);
		aref at = TouchLib_Add(figures, "f");
		at.k = UiText(figure.key);
		at.v = TouchItems_Number(value, digits);
		if (CheckAttribute(figure, "against"))
		{
			float change = value - stf(figure.against);
			string shown = TouchItems_Number(abs(change), digits);
			if (shown != TouchItems_Number(0.0, digits))
			{
				if (change > 0) at.d = "+" + shown;
				else at.d = "−" + shown;
				int better = sti(figure.better);
				if (better != 0)
				{
					at.dTone = "danger";
					if ((change > 0) == (better > 0)) at.dTone = "ok";
				}
			}
		}
	}
}

void TouchItems_Detail(aref game, aref view)
{
	if (!CheckAttribute(game, "detail")) return;
	aref detail;
	makearef(detail, game.detail);
	aref row = TouchLib_Item(game, "rows", sti(detail.row));
	aref at;
	makearef(at, view.detail);
	at.id = row.id; // another item's sheet starts at its top
	at.title = detail.title;
	// The game's own word for its kind says more than the slot's name.
	at.sub = detail.kind;
	if (at.sub == "") at.sub = detail.slot;
	at.worn = detail.worn;
	at.against = "";
	if (detail.against != "") at.against = UiFill(UiText("items.now"), detail.against);
	TouchLib_Copy(at, "image", detail, "image");
	aref figures;
	makearef(figures, at.figures);
	TouchItems_Compared(detail, figures);
	for (int n = 0; n < TouchLib_Count(detail, "stats"); n++)
	{
		aref stat = TouchLib_Item(detail, "stats", n);
		aref figure = TouchLib_Add(figures, "f");
		figure.k = "";
		figure.v = stat.value;
		TouchLib_Copy(figure, "image", stat, "image");
	}
	if (detail.weight != "") TouchItems_Figure(figures, UiText("items.weight"), TouchItems_Number(stf(detail.weight), 1));
	if (sti(row.count) > 1)
	{
		TouchItems_Figure(figures, UiText("items.count"), row.count);
		TouchItems_Figure(figures, UiText("items.weight_all"), row.weight);
	}
	if (detail.term != "")
	{
		string term = detail.term;
		if (detail.left != "") term = detail.left + " / " + detail.term;
		TouchItems_Figure(figures, UiText("items.term"), term);
	}
	at.text = detail.text;
	at.more = "";
	aref more;
	makearef(more, at.more);
	for (int m = 0; m < TouchLib_Count(detail, "more"); m++)
	{
		aref offered = TouchLib_Item(detail, "more", m);
		aref extra = TouchLib_Add(more, "m");
		extra.id = "item-more:" + offered.id;
		extra.label = offered.label;
		extra.disabled = !sti(offered.can);
		extra.reason = offered.reason;
		extra.busy = UiPending(extra.id);
		UiOn(extra.id, "");
	}
	at.discard = "";
	if (CheckAttribute(detail, "discard"))
	{
		at.discard.disabled = !sti(detail.discard.can);
		at.discard.reason = detail.discard.reason;
	}
	at.action = ""; // none: the game offers no action for this item
	if (detail.action.label == "") return;
	string reason = detail.action.reason;
	if (reason == "") reason = UiText("items.unavailable");
	bool warn = sti(detail.action.warn);
	string variant = "primary";
	if (warn) variant = "danger";
	object action = {id = "item-equip", label = detail.action.label, variant = variant, hold = warn,
	                 disabled = !sti(detail.action.can), reason = reason, busy = UiPending("item-equip")};
	aref button;
	makearef(button, at.action);
	CopyAttributes(button, &action);
}

// The game's window of throwing the open item away: how many of them, and the button held.
void TouchItems_Discard(aref game, aref view)
{
	if (!CheckAttribute(game, "discard")) return;
	aref row = TouchLib_Item(game, "rows", TouchLib_Current(game, "rows", "items: the item thrown away"));
	aref at;
	makearef(at, view.discard);
	at.title = row.label;
	int amount = sti(game.discard.amount);
	at.q = "";
	string label = UiText("items.discard");
	if (sti(game.discard.field))
	{
		object q = {value = amount, min = 0, max = sti(game.discard.total), all = true};
		aref to;
		makearef(to, at.q);
		CopyAttributes(to, &q);
		if (amount > 0) label += " " + amount;
	}
	aref actions, ok;
	makearef(actions, at.actions);
	makearef(ok, game.discard.ok);
	object close = {can = true, reason = ""};
	TouchLib_Button(actions, "discard-close", UiText("common.cancel"), "quiet", &close);
	aref press = TouchLib_Button(actions, "discard-ok", label, "danger", ok);
	press.hold = true;
	if (amount <= 0) press.disabled = true;
}

// An item is always open: the one the game describes, else the one open before (a use of it makes the game forget it),
// else the next in its place, else the first; under a slot filter one that fits. The game describes it in the answer to
// its choice; until then the sheet shows what the item itself holds.
void TouchItems_Open(aref ui, aref game)
{
	if (CheckAttribute(game, "map") || CheckAttribute(game, "discard") || sti(game.waiting)) return;
	int k = TouchLib_Selected(game, "rows");
	if (k >= 0)
	{
		aref open = TouchLib_Item(game, "rows", k);
		if (TouchItems_Fits(game, open, k))
		{
			TouchItems.last = open.id;
			TouchItems.place = k;
			TouchItems.asked = "";
			TouchItems.chain = false;
			return;
		}
		open.selected = false;
	}
	DeleteAttribute(game, "detail");
	k = TouchItems_Next(game);
	if (k < 0) return;
	aref row = TouchLib_Item(game, "rows", k);
	row.selected = true;
	TouchAdpItems_Describe(ui, game, k);
	string answer = UiAnswer();
	if (TouchItems.asked == row.id)
	{
		if (answer == "waiting" && sti(TouchItems.chain)) UiAwait();
		return; // asked for once: a game that does not choose it is not asked again until a tap
	}
	if (answer == "waiting") return;
	TouchItems.asked = row.id;
	TouchItems.chain = answer == "applied";
	TouchAdpItems_Select(ui, k);
	UiHold();
	if (sti(TouchItems.chain)) UiAwait();
}

// k of the row to open, -1 with none listed.
int TouchItems_Next(aref game)
{
	int k = TouchLib_Find(game, "rows", "id", TouchItems.last);
	if (k >= 0) { if (TouchItems_Fits(game, TouchLib_Item(game, "rows", k), k)) return k; }
	int found = -1;
	for (k = 0; k < TouchLib_Count(game, "rows"); k++)
	{
		if (TouchItems_Fits(game, TouchLib_Item(game, "rows", k), k))
		{
			found = k;
			if (k >= sti(TouchItems.place)) return k;
		}
	}
	return found;
}

// The list under the player's finger is another one: its first item opens.
void TouchItems_Afresh()
{
	TouchItems.last = "";
	TouchItems.place = 0;
	TouchItems.asked = "";
}

void TouchItems_Show(aref game)
{
	DeleteAttribute(&TouchItems_View, "");
	aref view;
	makearef(view, TouchItems_View);
	view.title = game.title;
	aref sections;
	makearef(sections, game.sections);
	TouchLib_SectionHead(view, &TouchItems_Header, "items", sections);
	if (CheckAttribute(game, "map"))
	{
		view.headerSection = "";
		view.map.title = game.map.title;
		view.map.text = game.map.text;
		TouchLib_Copy(view, "map.image", game, "map.image");
		return;
	}
	aref subject, people;
	makearef(subject, view.subject);
	makearef(people, game.people);
	// The header follows the person picked while the game is still to show them.
	int head = sti(game.shown);
	if (sti(game.waiting)) head = sti(game.picked);
	TouchLib_Subject(subject, people, head, sti(TouchItems.open));
	aref stats;
	makearef(stats, view.stats);
	if (game.load != "")
	{
		aref stat = TouchLib_Add(stats, "s");
		stat.icon = "weight";
		stat.value = game.load;
		if (sti(game.over)) stat.tone = "danger";
	}
	TouchItems_Slots(game, view);
	aref tabs;
	makearef(tabs, view.tabs);
	for (int n = 0; n < TouchLib_Count(game, "tabs"); n++)
	{
		aref tab = TouchLib_Item(game, "tabs", n);
		aref at = TouchLib_Add(tabs, "t");
		at.id = tab.id;
		at.label = tab.label;
		at.selected = tab.selected;
	}
	TouchItems_Rows(game, view);
	TouchItems_Detail(game, view);
	TouchItems_Discard(game, view);
}

void TouchItems_Build()
{
	aref ui = GetEventData();
	if (ui.screen != "items") return;
	if (UiFirst())
	{
		DeleteAttribute(&TouchItems, "");
		TouchItems.filter = "";
		TouchItems.who = "";
		TouchItems.open = false;
		TouchItems.chain = false;
		TouchItems_Afresh();
	}
	DeleteAttribute(&TouchItems, "game");
	aref game;
	makearef(game, TouchItems.game);
	TouchAdpItems_State(ui, game);
	// Another person's things: the slot filter was the last person's.
	aref person = TouchLib_Item(game, "people", sti(game.shown));
	if (person.label != TouchItems.who)
	{
		TouchItems.filter = "";
		TouchItems_Afresh();
	}
	TouchItems.who = person.label;
	TouchItems_Open(ui, game);
	TouchItems_Show(game);
	aref people;
	makearef(people, game.people);
	TouchLib_SubjectOn(people, sti(TouchItems.open));
	UiOn("header-back", "");
	UiOn("item-tabs", "select");
	UiOn("items", "row");
	UiOn("item-equip", "");
	UiOn("item-discard", "");
	UiOn("item-slots", "slot");
	if (TouchItems.filter != "") UiOn("filter-off", "");
	if (CheckAttribute(game, "discard"))
	{
		UiOn("discard-amount", "change");
		UiOn("discard-amount", "commit");
		UiOn("discard-ok", "");
		UiOn("discard-close", "");
		UiModal("discard", "discard-close");
	}
	// The game's map window is over the screen: back closes it, not the game's interface.
	if (CheckAttribute(game, "map"))
	{
		UiOn("map-close", "");
		UiModal("items-map", "map-close");
	}
	UiShow(&TouchItems_View);
}

void TouchItems_Tap()
{
	aref ui = GetEventData();
	if (ui.screen != "items") return;
	string id = GetEventData(), verb = GetEventData(), value = GetEventData();
	aref game;
	makearef(game, TouchItems.game);
	if (id == "map-close" || (id == "header-back" && CheckAttribute(game, "map")))
	{
		TouchAdpItems_CloseMap(ui);
		UiHold();
		return;
	}
	if (id == "header-back") { TouchAdpItems_Leave(ui); return; }
	if (id == "header" && verb == "section")
	{
		if (!TouchLib_SectionTap(&TouchItems_Header, &TouchItems_View, "items", value)) return;
		TouchAdpItems_Section(ui, value);
		UiHold();
		return;
	}
	aref people, subject;
	makearef(people, game.people);
	int person = TouchLib_SubjectTap(&TouchItems, id, verb, sti(game.shown), people);
	if (person >= 0)
	{
		// The person picked is named from this frame; the game shows their things a frame later.
		makearef(subject, TouchItems_View.subject);
		TouchLib_Subject(subject, people, person, false);
		UiPredict(&TouchItems_View);
		TouchAdpItems_Person(ui, person);
		UiHold();
		return;
	}
	if (id == "header" || TouchLib_StartsWith(id, "header-subject")) return;
	if (id == "filter-off" || (id == "item-slots" && TouchItems.filter == value))
	{
		TouchItems.filter = "";
		UiRebuild();
		return;
	}
	if (id == "item-slots")
	{
		int slot = TouchLib_Find(game, "slots", "id", value);
		if (slot < 0) return; // the person's slot tapped is gone with another person shown
		TouchItems.filter = value;
		// What the slot holds opens, or the first that fits it.
		aref held = TouchLib_Item(game, "slots", slot);
		int row = sti(held.row);
		TouchItems_Afresh();
		if (row < 0) row = TouchItems_Next(game);
		if (row >= 0)
		{
			aref at = TouchLib_Item(game, "rows", row);
			if (!sti(at.selected)) { TouchAdpItems_Select(ui, row); UiHold(); return; }
		}
		UiRebuild();
		return;
	}
	if (id == "item-tabs")
	{
		int tab = TouchLib_Find(game, "tabs", "id", value);
		if (tab < 0) return; // the category tapped is no longer offered
		aref chosen = TouchLib_Item(game, "tabs", tab);
		if (sti(chosen.selected) || !sti(chosen.can)) return;
		// A game category replaces the slot filter; the category is drawn chosen from this frame, its list comes with
		// the game's answer.
		TouchItems.filter = "";
		TouchItems_Afresh();
		for (int n = 0; n < TouchLib_Count(&TouchItems_View, "tabs"); n++)
		{
			aref shownTab = TouchLib_Item(&TouchItems_View, "tabs", n);
			shownTab.selected = shownTab.id == value;
		}
		UiPredict(&TouchItems_View);
		TouchAdpItems_Tab(ui, tab);
		UiHold();
		return;
	}
	if (id == "items")
	{
		// The row by its item: the list may have changed since the frame the player tapped; a row gone ends the tap.
		int k = TouchLib_Find(game, "rows", "id", value);
		if (k < 0) return;
		aref tapped = TouchLib_Item(game, "rows", k);
		// Choosing a row only describes it; the game's action is its own button.
		if (sti(tapped.selected)) return;
		for (int r = 0; r < TouchLib_Count(&TouchItems_View, "rows"); r++)
		{
			aref shownRow = TouchLib_Item(&TouchItems_View, "rows", r);
			shownRow.selected = shownRow.id == value;
		}
		UiPredict(&TouchItems_View);
		TouchAdpItems_Select(ui, k);
		UiHold();
		return;
	}
	if (id == "item-equip")
	{
		if (!CheckAttribute(game, "detail.action")) return;
		if (!sti(game.detail.action.can)) return;
		TouchItems.asked = "";
		TouchAdpItems_Act(ui);
		UiHold();
		return;
	}
	if (TouchLib_StartsWith(id, "item-more:"))
	{
		string button = TouchLib_Cut(id, 10, strlen(id));
		if (TouchLib_Find(game, "detail.more", "id", button) < 0) return;
		TouchItems.asked = "";
		TouchAdpItems_More(ui, button);
		UiHold();
		return;
	}
	if (id == "item-discard")
	{
		if (!CheckAttribute(game, "detail.discard")) return;
		if (!sti(game.detail.discard.can)) return;
		TouchAdpItems_Discard(ui, sti(game.detail.row));
		UiHold();
		return;
	}
	if (TouchLib_StartsWith(id, "discard-"))
	{
		if (!CheckAttribute(game, "discard")) return;
		if (id == "discard-amount") TouchAdpItems_DiscardAmount(ui, UiAmount(value, "the items thrown away"));
		else
		{
			TouchItems.asked = "";
			TouchAdpItems_DiscardEnd(ui, id == "discard-ok");
		}
		UiHold();
		return;
	}
	UiError("items: no tap of " + id);
}

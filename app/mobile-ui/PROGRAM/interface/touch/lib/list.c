// SPDX-License-Identifier: GPL-3.0-only
// Lists of the screens' views and of the adapters' states: entries named <prefix><n> in order, their head (columns
// to sort by, filters, figures) and the facts and buttons of an entry.

// The next entry of `list`, <prefix><n> after the n it has.
aref TouchLib_Add(aref list, string prefix)
{
	aref at;
	string slot = prefix + GetAttributesNum(list);
	makearef(at, list.(slot));
	return at;
}

// How many entries the list `path` of `at` has; an absent list has none.
int TouchLib_Count(aref at, string path)
{
	if (!CheckAttribute(at, path)) return 0;
	aref list;
	makearef(list, at.(path));
	return GetAttributesNum(list);
}

// Entry k of the list `path` of `at`; one it does not have is the caller's defect.
aref TouchLib_Item(aref at, string path, int k)
{
	if (k < 0 || k >= TouchLib_Count(at, path)) UiError("no entry " + k + " of " + path);
	aref list;
	makearef(list, at.(path));
	return GetAttributeN(list, k);
}

// The entries of `rows` copied to `out` with .k (their position in `rows`), in the order of their whole number
// `field` (stable; an entry without it counts as 0); `field` "" keeps the order.
void TouchLib_Order(aref rows, string field, bool descending, aref out)
{
	for (int k = 0; k < GetAttributesNum(rows); k++)
	{
		aref at = TouchLib_Add(out, "r");
		CopyAttributes(at, GetAttributeN(rows, k));
		at.k = k;
		at.by = 0;
		if (field != "") { if (CheckAttribute(at, field)) at.by = at.(field); }
	}
	if (field != "") UiOrder(out, "by", descending);
}

// k of the entry of the list `path` of `at` whose `selected` is set, -1 none: what none means is the caller's.
int TouchLib_Selected(aref at, string path)
{
	for (int k = 0; k < TouchLib_Count(at, path); k++)
	{
		aref entry = TouchLib_Item(at, path, k);
		if (sti(entry.selected)) return k;
	}
	return -1;
}

// k of the entry of the list `path` the game always marks one of (a scroll's current): -1 only for an empty list; a
// list with none marked is the adapter's defect, named by `what`.
int TouchLib_Current(aref at, string path, string what)
{
	int k = TouchLib_Selected(at, path);
	int count = TouchLib_Count(at, path);
	if (k < 0 && count > 0) UiError(what + ": the game marks none of " + count + " current");
	return k;
}

// k of the first entry of the list `path` of `at` whose `field` is `value`, -1 none: what none means is the caller's.
int TouchLib_Find(aref at, string path, string field, string value)
{
	for (int k = 0; k < TouchLib_Count(at, path); k++)
	{
		aref entry = TouchLib_Item(at, path, k);
		if (CheckAttribute(entry, field) && entry.(field) == value) return k;
	}
	return -1;
}

// The number a tap carries for an entry of a list of `count`: anything else is the view's defect.
int TouchLib_TapIndex(string value, int count, string what)
{
	int k = UiAmount(value, what);
	if (k < 0 || k >= count || "" + k != value) UiError(what + " " + value + " is not one of " + count);
	return k;
}

// `from`'s `fromPath` copied whole to `to`'s `toPath`; nothing is written without it (a picture the entry has none of).
void TouchLib_Copy(aref to, string toPath, aref from, string fromPath)
{
	if (!CheckAttribute(from, fromPath)) return;
	aref target, source;
	makearef(target, to.(toPath));
	makearef(source, from.(fromPath));
	CopyAttributes(target, source);
}

// A column of a list head, sortable: `sort` is the screen's {by (the column, -1 none), descending}.
void TouchLib_Column(aref list, string label, string icon, string iconTone, aref order)
{
	aref cols;
	makearef(cols, list.cols);
	int n = GetAttributesNum(cols);
	aref at = TouchLib_Add(cols, "c");
	at.label = label;
	at.icon = icon;
	at.iconTone = iconTone;
	at.sortable = true;
	at.sort = "";
	if (sti(order.by) != n) return;
	at.sort = "asc";
	if (sti(order.descending)) at.sort = "desc";
}

// A tap on column n: largest first, smallest first, the list's own order again.
void TouchLib_SortTap(aref order, int n)
{
	if (sti(order.by) != n)
	{
		order.by = n;
		order.descending = true;
		return;
	}
	if (sti(order.descending)) order.descending = false;
	else order.by = -1;
}

aref TouchLib_Filter(aref list, string label, bool selected)
{
	aref filters;
	makearef(filters, list.filters);
	aref at = TouchLib_Add(filters, "f");
	at.label = label;
	at.selected = selected;
	return at;
}

// A fact of an entry and a figure of a head; an empty icon, tone or label is none.
aref TouchLib_Fact(aref facts, string icon, string value, string tone)
{
	aref at = TouchLib_Add(facts, "f");
	if (icon != "") at.icon = icon;
	at.v = value;
	if (tone != "") at.tone = tone;
	return at;
}

aref TouchLib_Stat(aref stats, string label, string value, string icon)
{
	aref at = TouchLib_Add(stats, "s");
	if (label != "") at.label = label;
	at.value = value;
	if (icon != "") at.icon = icon;
	return at;
}

// The next button of `list` for an action the adapter offers (`offer` {can, reason}), busy while its tap waits, bound.
aref TouchLib_Button(aref list, string id, string label, string variant, aref offer)
{
	object button = {id = id, label = label, variant = variant, disabled = !sti(offer.can), reason = offer.reason,
	                 busy = UiPending(id)};
	aref at = TouchLib_Add(list, "a");
	CopyAttributes(at, &button);
	UiOn(id, "");
	return at;
}

// The secondary buttons of a view from {label, can, reason} entries, ids action-<k>.
void TouchLib_Actions(aref view, aref buttons)
{
	aref actions;
	makearef(actions, view.actions);
	for (int k = 0; k < GetAttributesNum(buttons); k++)
	{
		aref button = GetAttributeN(buttons, k);
		TouchLib_Button(actions, "action-" + k, button.label, "secondary", button);
	}
}

// k of a tapped id action-<k>, -1 for another id.
int TouchLib_Action(string id)
{
	if (!TouchLib_StartsWith(id, "action-")) return -1;
	return UiAmount(TouchLib_Cut(id, 7, strlen(id)), "the action " + id);
}

// The words of `text` between spaces, tabs and line breaks, as {text} entries w<n> of `out`.
void TouchLib_Words(string text, aref out)
{
	string separators = " 	" + TouchLib_LineEnds();
	int from = 0;
	for (int at = 0; at <= strlen(text); at++)
	{
		bool end = at == strlen(text);
		if (!end) end = findSubStr(separators, strcut(text, at, at), 0) >= 0;
		if (end)
		{
			if (at > from)
			{
				aref word = TouchLib_Add(out, "w");
				word.text = TouchLib_Cut(text, from, at);
			}
			from = at + 1;
		}
	}
}

// The hero section a screen's header shows: its own (`own`), or the one tapped (TouchLib_SectionAsk) while the game
// opens it. The press ends this interface and the next opens in a later game frame with no model of this one between:
// every build awaits it meanwhile; a refused press shows the own section again. `state` is the screen's, kept
// across its builds.
string TouchLib_Section(aref state, string own)
{
	if (UiFirst()) DeleteAttribute(state, "asked");
	if (!CheckAttribute(state, "asked")) return own;
	string answer = UiAnswer();
	if (answer == "refused" || answer == "")
	{
		DeleteAttribute(state, "asked");
		return own;
	}
	UiAwait();
	return state.asked;
}

// A section tapped in the header: true when the screen asks the game for it now. Its own section asks nothing; while
// another opens, the game refuses every press of this ending interface, so nothing more is asked.
bool TouchLib_SectionAsk(aref state, string own, string tapped)
{
	if (tapped == own || CheckAttribute(state, "asked")) return false;
	state.asked = tapped;
	return true;
}

// The hero sections of a screen's header: its own and those the game's window opens from here (`sections`.<id>; none:
// the header has no sections); the one TouchLib_Section shows, bound.
void TouchLib_SectionHead(aref view, aref state, string own, aref sections)
{
	view.headerSection = "";
	view.headerSections = "";
	int count = GetAttributesNum(sections);
	if (count == 0) return;
	string offered = " " + own + " ";
	for (int k = 0; k < count; k++)
	{
		string section = GetAttributeName(GetAttributeN(sections, k));
		if (section != own) offered = offered + section + " ";
	}
	view.headerSections = offered;
	view.headerSection = TouchLib_Section(state, own);
	UiOn("header", "section");
}

// A section tapped in the header, asked of the game when TouchLib_SectionAsk says so (true): it is drawn chosen from
// this frame; the caller has the game open it.
bool TouchLib_SectionTap(aref state, aref view, string own, string tapped)
{
	if (!TouchLib_SectionAsk(state, own, tapped)) return false;
	view.headerSection = tapped;
	UiPredict(view);
	return true;
}

// The header's arrows over the entries of `entries` a screen shows one of without a list of them (the ship of a crew
// or of a repair): k `shown` with its label and "k of n", each arrow where it leads somewhere and `can`; none for one
// entry. Bound; a tap is TouchLib_StepTap.
void TouchLib_Stepper(aref view, aref entries, int shown, bool can)
{
	int count = GetAttributesNum(entries);
	view.subject = "";
	if (count <= 1) return;
	aref entry = GetAttributeN(entries, shown);
	object subject = {label = entry.label, sub = (shown + 1) + " " + UiText("common.of") + " " + count,
	                  prev = shown > 0 && can, next = shown + 1 < count && can, list = false};
	aref at;
	makearef(at, view.subject);
	CopyAttributes(at, &subject);
	UiOn("header", "subject-prev");
	UiOn("header", "subject-next");
}

// k of the entry an arrow of TouchLib_Stepper leads to; past an end is the view's defect.
int TouchLib_StepTap(string verb, int shown, int count, string what)
{
	int k = shown + 1;
	if (verb == "subject-prev") k = shown - 1;
	return TouchLib_TapIndex("" + k, count, what);
}

// The header's way to the neighbouring window (an adapter's next), when there is one: header action "next".
void TouchLib_Next(aref view, aref game)
{
	if (!CheckAttribute(game, "next") || !sti(game.next.can)) return;
	object next = {id = "next", icon = game.next.icon, label = game.next.label};
	aref at;
	makearef(at, view.next);
	CopyAttributes(at, &next);
	UiOn("next", "");
}

// The header's switch over the people a screen shows one of: `people` entries {key (the game's identity of the
// person), label, meta, image ("" none: a picture {kind, group, image})}, k `shown`, its list open or not. Its events
// (TouchLib_SubjectOn in a build): header subject-prev, subject-next, subject-list, header-subject-<key>, the list's ✕
// header-subjects-close and its dismissal.
void TouchLib_Subject(aref view, aref people, int shown, bool open)
{
	int count = GetAttributesNum(people);
	if (shown < 0 || shown >= count) return;
	aref person = GetAttributeN(people, shown);
	view.label = person.label;
	view.sub = "";
	if (count > 1) view.sub = (shown + 1) + " " + UiText("common.of") + " " + count;
	view.prev = shown > 0;
	view.next = shown + 1 < count;
	// Tabs over the people (TouchLib_SubjectTabs, laid first) list one person too.
	bool listed = count > 1 || CheckAttribute(view, "tabs");
	view.list = listed;
	// The list is written closed too: a prediction is a change laid over later views, whose list may be either.
	view.open = open && listed;
	if (!listed) return;
	view.title = UiText("hero.subjects");
	DeleteAttribute(view, "rows");
	aref rows;
	makearef(rows, view.rows);
	for (int k = 0; k < count; k++)
	{
		person = GetAttributeN(people, k);
		aref at = TouchLib_Add(rows, "r");
		at.id = person.key;
		at.label = person.label;
		at.meta = person.meta;
		at.icon = "hero";
		at.image = "";
		if (CheckAttribute(person, "image.kind"))
		{
			aref image, from;
			makearef(image, at.image);
			makearef(from, person.image);
			CopyAttributes(image, from);
		}
		at.selected = k == shown;
	}
}

// The game's tabs over the people (entries {label, selected, can}) in the open list, laid before TouchLib_Subject:
// the list opens with one person too. Its event: header-subjects-tabs select <k>.
void TouchLib_SubjectTabs(aref view, aref tabs, bool open)
{
	DeleteAttribute(view, "tabs");
	int count = GetAttributesNum(tabs);
	if (count == 0) return;
	aref list, tab, at;
	makearef(list, view.tabs);
	for (int k = 0; k < count; k++)
	{
		tab = GetAttributeN(tabs, k);
		at = TouchLib_Add(list, "t");
		at.id = "" + k;
		at.label = tab.label;
		at.selected = sti(tab.selected);
		at.disabled = !sti(tab.can);
	}
	if (open) UiOn("header-subjects-tabs", "select");
}

void TouchLib_SubjectOn(aref people, bool open)
{
	UiOn("header", "subject-prev");
	UiOn("header", "subject-next");
	UiOn("header", "subject-list");
	int count = GetAttributesNum(people);
	if (!open) return;
	for (int k = 0; k < count; k++)
	{
		aref person = GetAttributeN(people, k);
		UiOn("header-subject-" + person.key, "");
	}
	UiOn("header-subjects-close", "");
	UiModal("header-subjects", "header-subjects-close");
}

// A tap on the switch over `people` (entries with a key): k of the person it picks, -1 none (a person no longer listed
// too); `state.open` follows the list opened and closed.
int TouchLib_SubjectTap(aref state, string id, string verb, int shown, aref people)
{
	int count = GetAttributesNum(people);
	if (id == "header" && verb == "subject-prev" && shown > 0) return shown - 1;
	if (id == "header" && verb == "subject-next" && shown + 1 < count) return shown + 1;
	if (id == "header" && verb == "subject-list") { state.open = true; UiRebuild(); return -1; }
	if (id == "header-subjects-close") { state.open = false; UiRebuild(); return -1; }
	if (!TouchLib_StartsWith(id, "header-subject-")) return -1;
	state.open = false;
	UiRebuild();
	string key = TouchLib_Cut(id, 15, strlen(id));
	for (int k = 0; k < count; k++)
	{
		aref person = GetAttributeN(people, k);
		if (person.key == key)
		{
			if (k == shown) return -1;
			return k;
		}
	}
	return -1;
}

// Our icon of a skill by what its id says, "" for one we do not know (a game's own meaning: contracts/skill_icon.c).
string TouchLib_SkillIcon(string id)
{
	object icons = {Leadership = "leadership", FencingL = "rapier", FencingS = "sabre", FencingH = "axe",
	                Pistol = "pistol", Fortune = "fortune", Sneak = "sneak", Sailing = "wheel", Accuracy = "accuracy",
	                Cannons = "cannon", Grappling = "grapple", Defence = "shield", Repair = "repair",
	                Commerce = "commerce"};
	if (CheckAttribute(&icons, id)) return icons.(id);
	return "";
}

// Our icon of a ship's figure by the id of its row in the game's tables, "" for one we do not know.
string TouchLib_ShipFigureIcon(string id)
{
	object icons = {Hull = "hull", Sails = "sail-full", Rig = "sail-full", Speed = "speed", MaxSpeed = "speed",
	                Maneuver = "maneuver", AgainstWind = "upwind", Capacity = "capacity", Crew = "crew",
	                sCannons = "caliber", CannonType = "cannon"};
	if (CheckAttribute(&icons, id)) return icons.(id);
	return "";
}

// The name of a ship's figure by the same id: ours where a ship's own screen has its word for it, so that one figure
// has one name in the yard and on that screen, else the game's.
string TouchLib_ShipFigureLabel(string id, string label)
{
	if (id == "Capacity") return UiText("ship.tab_cargo");
	if (id == "Crew") return UiText("ship.crew");
	if (id == "sCannons") return UiText("ship.caliber");
	return label;
}

// A captain's ship skills {key (the game's skill: "Sailing"), label, icon, value, tone} as a sheet lists them: {icon, k,
// v, tone}.
void TouchLib_ShipSkills(aref skills, aref out)
{
	for (int k = 0; k < GetAttributesNum(skills); k++)
	{
		aref skill = GetAttributeN(skills, k);
		if (skill.icon == "") UiError("a captain's table names an unknown ship skill " + skill.key);
		aref at = TouchLib_Add(out, "s");
		at.icon = skill.icon;
		at.k = skill.label;
		at.v = skill.value;
		at.tone = skill.tone;
	}
}

// UiCommand of a kind with one field, on one line.
void TouchLib_Command(string kind, string field, string value)
{
	object fields;
	fields.(field) = value;
	UiCommand(kind, &fields);
}

// The captain choice as a sheet (c-captain-picker: the candidates beside the chosen one's card) from `from` =
// {name ("" nobody chosen), candidates.c<k>.{key, label, image (absent none), selected, can, reason},
// facts.f<k>.{label, value}, skills (TouchLib_ShipSkills' input), appoint (absent none).{label, can, reason}}; taps
// candidate-<key> and sheet-ok (the appoint). The sheet's kind, title and way out are the caller's.
void TouchLib_Captains(aref from, aref sheet)
{
	sheet.width = 720;
	sheet.name = from.name;
	sheet.empty = "";
	aref candidates;
	makearef(candidates, sheet.candidates);
	for (int k = 0; k < TouchLib_Count(from, "candidates"); k++)
	{
		aref person = TouchLib_Item(from, "candidates", k);
		object row = {id = "candidate-" + person.key, title = person.label, image = "", selected = person.selected,
		              disabled = !sti(person.can), reason = person.reason};
		aref at = TouchLib_Add(candidates, "c");
		CopyAttributes(at, &row);
		TouchLib_Copy(at, "image", person, "image");
		UiOn(row.id, "");
	}
	if (GetAttributesNum(candidates) == 0)
	{
		sheet.candidates = "";
		sheet.empty = UiText("yard.no_captains");
	}
	sheet.facts = "";
	aref facts;
	makearef(facts, sheet.facts);
	for (k = 0; k < TouchLib_Count(from, "facts"); k++)
	{
		aref fact = TouchLib_Item(from, "facts", k);
		aref f = TouchLib_Add(facts, "f");
		f.k = fact.label;
		f.v = TouchLib_Quantity(fact.value);
	}
	sheet.skills = "";
	aref skills, own;
	makearef(skills, sheet.skills);
	if (CheckAttribute(from, "skills"))
	{
		makearef(own, from.skills);
		TouchLib_ShipSkills(own, skills);
	}
	sheet.actions = "";
	aref actions, appoint;
	makearef(actions, sheet.actions);
	if (!CheckAttribute(from, "appoint")) return;
	makearef(appoint, from.appoint);
	TouchLib_Button(actions, "sheet-ok", appoint.label, "primary", appoint);
}

// A deal's button while no amount is set: its word `way` alone, at rest.
void TouchLib_Rest(aref view, string way)
{
	object rest = {label = UiText(way), sub = "", disabled = true, reason = "", busy = false};
	aref primary;
	makearef(primary, view.primary);
	CopyAttributes(primary, &rest);
}

// The rows of c-compare for two crews {men, after (with the amount set on them), least, most (0 unknown), groups.g<k>.{
// label, value, word}, morale, moraleWord}: the men with the limits of their ship, red past either as the game paints
// them, then each quality with its bar.
void TouchLib_Crews(aref rows, aref ours, aref theirs)
{
	aref row = TouchLib_Add(rows, "r");
	row.icon = "crew";
	row.k = UiText("crew.title");
	TouchLib_Men(row, ours);
	TouchLib_Men(row, theirs);
	object icons = {Sailors = "sail-full", Cannoners = "cannon", Soldiers = "swords"};
	int count = TouchLib_Count(ours, "groups");
	if (TouchLib_Count(theirs, "groups") > count) count = TouchLib_Count(theirs, "groups");
	for (int k = 0; k < count; k++)
	{
		row = TouchLib_Add(rows, "r");
		TouchLib_Quality(row, ours, k, &icons);
		TouchLib_Quality(row, theirs, k, &icons);
	}
	row = TouchLib_Add(rows, "r");
	row.icon = "morale";
	row.k = UiText("ship.morale");
	TouchLib_Measure(row, ours.moraleWord, ours.morale, "brass");
	TouchLib_Measure(row, theirs.moraleWord, theirs.morale, "brass");
}

// A ship's lines (notes.n<k>.{of, text}) as {icon, text} entries of `view`.notes, "" for none.
void TouchLib_Notes(aref from, aref view)
{
	view.notes = "";
	aref notes;
	makearef(notes, view.notes);
	for (int k = 0; k < TouchLib_Count(from, "notes"); k++)
	{
		aref note = TouchLib_Item(from, "notes", k);
		aref line = TouchLib_Add(notes, "n");
		line.icon = note.of;
		line.text = note.text;
		if (note.of == "money") line.text = TouchLib_Sum(note.text); // beside the coins
	}
}

// The limits of a crew as the hiring screen writes them, "мин. 9, макс. 40" (0 not known).
string TouchLib_Limits(int least, int most)
{
	string limits = "";
	if (least > 0) limits = UiFill(UiText("crew.least"), TouchLib_Thousands(least));
	if (most > 0)
	{
		if (limits != "") limits += ", ";
		limits += UiFill(UiText("crew.most"), TouchLib_Thousands(most));
	}
	return limits;
}

void TouchLib_Men(aref row, aref crew)
{
	int men = sti(crew.men), after = sti(crew.after), least = sti(crew.least), most = sti(crew.most);
	string text = TouchLib_Thousands(men), limits = TouchLib_Limits(least, most);
	if (after != men) text += " › " + TouchLib_Thousands(after);
	object cell = {text = text, sub = limits, tone = "", kind = "", bar = 0};
	if (most > 0 && after > most) cell.tone = "danger";
	if (after < least) cell.tone = "danger";
	aref cells;
	makearef(cells, row.cells);
	aref at = TouchLib_Add(cells, "c");
	CopyAttributes(at, &cell);
}

// Group k of a crew's experience; a crew that names it no word (no men) has none.
void TouchLib_Quality(aref row, aref crew, int k, aref icons)
{
	if (k >= TouchLib_Count(crew, "groups"))
	{
		TouchLib_Measure(row, "", 0, "crew");
		return;
	}
	aref group = TouchLib_Item(crew, "groups", k);
	row.k = group.label;
	row.icon = "exp";
	string key = group.key;
	if (key != "") { if (CheckAttribute(icons, key)) row.icon = icons.(key); }
	TouchLib_Measure(row, group.word, group.value, "crew");
}

void TouchLib_Measure(aref row, string word, int value, string kind)
{
	object cell = {text = word, sub = "", tone = "", kind = kind, bar = value};
	if (word == "")
	{
		cell.text = "—";
		cell.tone = "dim";
		cell.kind = "";
		cell.bar = 0;
	}
	aref cells;
	makearef(cells, row.cells);
	aref at = TouchLib_Add(cells, "c");
	CopyAttributes(at, &cell);
}

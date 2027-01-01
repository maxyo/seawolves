// SPDX-License-Identifier: GPL-3.0-only
// The character windows (TEHO's lscchar_all: the hero's company, character: one person's card; Caribbean Legend's
// abilities): the skill tables, the character list CHARACTERS_SCROLL and the game's windows over them (the post
// chooser, the dismissal, a message). Implements contracts/character.c; what each game's window draws its own way
// (the card, the perks, the help) is its part's, contracts/character_window.c, whose provider binds the windows.
// data: groups.{self, ship} (the perk group tabs), value ("base" or "effective": the number a skill row ends in),
// full, postIcons, fighters.

// The move the game answers in several steps, until it is complete: kind "skill" (row id of table, then its arrow
// up), "post" (slot: selected, then opened), "assign" (candidate of the chooser for character on post: selected,
// then accepted), "section" (the window open closed first); stage "open" once the row was opened. added.c<person>.<row
// id>: the points put into that person in this visit.
object TouchLegCharacter;

string TouchLegCharacter_Node(string table)
{
	if (table == "special") return "TABLE_SPECIAL";
	if (table == "personal") return "TABLE_SKILL_1";
	if (table == "ship") return "TABLE_SKILL_2";
	UiError("character: no skill table " + table);
	return "";
}

void TouchLegCharacter_Step(string kind, string what, string stage)
{
	TouchAdpCharacterWindow_Drop();
	object step = {kind = kind, what = what, stage = stage, up = false, character = -1, post = -1};
	aref at;
	makearef(at, TouchLegCharacter.step);
	DeleteAttribute(at, "");
	CopyAttributes(at, &step);
}

// The row of `node` whose id (the game's UserData.ID) is `id`, "" none: the row's key r<index>.
string TouchLegCharacter_Row(aref model, string node, string id)
{
	for (int k = 0; k < TouchLib_Count(model, node + ".rows"); k++)
	{
		aref row = TouchLib_Item(model, node + ".rows", k);
		if (row.id == id) return GetAttributeName(row);
	}
	return "";
}

bool TouchLegCharacter_Selected(aref model, string node, string key)
{
	if (key == "") return false;
	return model.(node).rows.(key).value == "1";
}

void TouchLegCharacter_Send(aref model, string node, string key, string verb)
{
	aref row;
	makearef(row, model.(node).rows.(key));
	object action = {node = node, row = row.index, verb = verb, value = row.id};
	UiSendTo(&action);
}

// The game's window open over the screen: "perk", "remove", "assign", "message", "" none.
string TouchLegCharacter_Window(aref model)
{
	if (TouchAdpCharacterWindow_Open(model)) return "perk";
	if (CheckAttribute(model, "REMOVE_ACCEPT_OFFICER") || CheckAttribute(model, "REMOVE_CANCEL_OFFICER")) return "remove";
	if (CheckAttribute(model, "ACCEPT_ADD_OFFICER") || CheckAttribute(model, "CANCEL_ADD_OFFICER")) return "assign";
	object asked;
	if (CheckAttribute(model, "MSG_OK")) return "message";
	if (!TouchLegLib_Question(model, &asked)) return ""; // a later game asks and tells with its popups
	if (asked.no == "") return "message";
	return "remove";
}

// The button of the open window "remove" that takes the officer off the post.
string TouchLegCharacter_Remover(aref model)
{
	object asked;
	if (!CheckAttribute(model, "REMOVE_ACCEPT_OFFICER") && TouchLegLib_Question(model, &asked)) return asked.yes;
	return "REMOVE_ACCEPT_OFFICER";
}

// The open window closed by its own cancel (or its ✕); false when it offers neither.
bool TouchLegCharacter_CloseWindow(aref model)
{
	string window = TouchLegCharacter_Window(model);
	object cancels = {remove = "REMOVE_CANCEL_OFFICER", assign = "CANCEL_ADD_OFFICER", message = "MSG_OK"};
	object exits = {remove = "REMOVE_EXIT_BTN", assign = "OFFICER_EXIT_BTN", message = "MSG_EXIT_BTN"};
	if (window == "") return false;
	if (window == "perk") return TouchAdpCharacterWindow_Close(model);
	if (window == "remove" && TouchLegCharacter_Remover(model) != "REMOVE_ACCEPT_OFFICER")
	{
		UiSend(TouchLegLib_Reply(model, false), "press", "");
		return true;
	}
	if (window == "message" && !CheckAttribute(model, "MSG_OK"))
	{
		UiSend(TouchLegLib_Reply(model, true), "press", "");
		return true;
	}
	string node = cancels.(window);
	if (CheckAttribute(model, node) && UiOffers(node, "press")) { UiSend(node, "press", ""); return true; }
	node = exits.(window);
	if (CheckAttribute(model, node) && UiOffers(node, "press")) { UiSend(node, "press", ""); return true; }
	return false;
}

// The character the window shows: the hero's window names its person in HERO_NAME (one of its list) or, without that
// node (Caribbean Legend's), shows the one selected in its list. On a free post that window shows its xi_refCharacter:
// the captain, or the officer just taken off the post, who has no place in the list and is added to it here.
int TouchLegCharacter_Shown(aref model, aref out, int listed)
{
	if (!sti(out.full)) return -1;
	if (!CheckAttribute(model, "HERO_NAME"))
	{
		if (listed >= 0) return listed;
		int character = UiGameInt("xi_refCharacter.index");
		int at = TouchLib_Find(out, "people", "key", "" + character);
		if (at >= 0) return at;
		aref people;
		makearef(people, out.people);
		TouchLegLib_Person(TouchLib_Add(people, "p"), character, "", TouchLegLib_Selected(model, "CHARACTERS_SCROLL"));
		return GetAttributesNum(people) - 1;
	}
	string name = TouchLib_Trim(TouchLegLib_Label(model, "HERO_NAME"));
	for (int k = 0; k < TouchLib_Count(out, "people"); k++)
	{
		aref person = TouchLib_Item(out, "people", k);
		if (person.label == name) return k;
	}
	UiError("character: the game shows " + name + ", who is not in its character list");
	return -1;
}

// The caption node of a group tab: TABBTN_<x> is captioned by TABSTR_<x>.
string TouchLegCharacter_Caption(string tab)
{
	if (!TouchLib_StartsWith(tab, "TABBTN_")) UiError("character: the group tab " + tab + " is not a TABBTN_ node");
	return "TABSTR_" + TouchLib_Cut(tab, 7, strlen(tab));
}

// "Personal 1" (the game's caption with the group's free points): the caption alone.
string TouchLegCharacter_Group(aref model, string node)
{
	string text = TouchLib_Trim(TouchLegLib_Label(model, node));
	int at = strlen(text) - 1;
	while (at >= 0 && TouchLib_Digit(text, at)) at--;
	if (at < 0 || at == strlen(text) - 1) return text;
	return TouchLib_Trim(TouchLib_Cut(text, 0, at));
}

// The key skill shown for a post: of the skills the game lends the main character from that post (GetSkillOfficerPost,
// a script fix of TEHO 1.7.3), the one this person has best. A post that lends none (the fighters) shows the best
// blade; so does every post in a game that cannot say.
string TouchLegCharacter_PostSkill(aref ui, ref chr, string post)
{
	string best = "";
	if (sti(ui.data.optional.skill_post))
	{
		for (int k = 1; GetSkillNameByIdx(k) != ""; k++)
		{
			string skill = GetSkillNameByIdx(k);
			if (TouchAdpSkillPost_Of(skill) != post) continue;
			if (best == "" || GetSkillValue(chr, "Skill", skill) > GetSkillValue(chr, "Skill", best)) best = skill;
		}
	}
	if (best != "") return best;
	best = "FencingL";
	if (GetSkillValue(chr, "Skill", "FencingS") > GetSkillValue(chr, "Skill", best)) best = "FencingS";
	if (GetSkillValue(chr, "Skill", "FencingH") > GetSkillValue(chr, "Skill", best)) best = "FencingH";
	return best;
}

// A skill table's bonus column (FillSkillTables): "" when the value used is the base, else "(+N)" or "(-N)" (TEHO),
// or "+N" or "-N" (Caribbean Legend). Anything else the games never write.
int TouchLegCharacter_Bonus(string text, string what)
{
	text = TouchLib_Trim(text);
	if (text == "") return 0;
	int n = strlen(text);
	if (TouchLib_Cut(text, 0, 1) == "(" && TouchLib_Cut(text, n - 1, n) == ")") { text = TouchLib_Cut(text, 1, n - 1); n = n - 2; }
	string sign = TouchLib_Cut(text, 0, 1);
	if (n < 2 || (sign != "+" && sign != "-"))
		UiError("character: the bonus of " + what + " is '" + text + "', not +N or -N");
	int value = UiAmount(TouchLib_Cut(text, 1, n), what);
	if (sign == "-") return -value;
	return value;
}

// The base of a row whose number is `value`: the number itself, or (data.value "effective") the effective value the
// game wrote beside its bonus, which the bonus is the difference of.
int TouchLegCharacter_Base(aref ui, int value, int bonus)
{
	if (ui.data.value == "effective") return value - bonus;
	return value;
}

// The attribute holding the points put into the person shown, whoever the window shows next.
string TouchLegCharacter_PersonKey()
{
	return "c" + TouchLegCharacter.character;
}

// The points put into skill `id` of the person shown in this visit.
int TouchLegCharacter_Added(string id)
{
	string person = TouchLegCharacter_PersonKey();
	if (!CheckAttribute(&TouchLegCharacter, "added." + person + "." + id)) return 0;
	return sti(TouchLegCharacter.added.(person).(id));
}

// Whether the game offers its arrow `node` (B_SKILLUP, B_SKILLDOWN) over the row it holds: it hides the arrow, and the
// model has no such node, where the row can go no further.
bool TouchLegCharacter_ArrowOn(aref model, string node)
{
	return CheckAttribute(model, node) && UiOffers(node, "press");
}

void TouchLegCharacter_Table(aref ui, string table, aref out)
{
	aref model = TouchLegLib_Model(ui);
	string node = TouchLegCharacter_Node(table);
	bool special = table == "special";
	aref at;
	makearef(at, out.tables.(table));
	aref rows;
	makearef(rows, at.rows);
	for (int k = 0; k < TouchLib_Count(model, node + ".rows"); k++)
	{
		aref row = TouchLib_Item(model, node + ".rows", k);
		string id = row.id;
		aref entry = TouchLib_Add(rows, "r");
		entry.id = id;
		entry.name = TouchLib_Trim(TouchLegLib_Cell(row, 1));
		entry.icon = "";
		if (!special) entry.icon = TouchAdpSkillIcon_Of(id);
		entry.added = TouchLegCharacter_Added(id);
		// The game takes its arrows away where the row can go no further (no free point, the limit of the skill); they
		// are the answer for the row it holds.
		bool held = row.value == "1";
		entry.held = held;
		entry.up = held && TouchLegCharacter_ArrowOn(model, "B_SKILLUP");
		entry.down = held && TouchLegCharacter_ArrowOn(model, "B_SKILLDOWN");
		if (special)
		{
			entry.experience = "";
			entry.bonus = TouchLegCharacter_Bonus(TouchLegLib_Cell(row, 2), node + " " + id);
			entry.base = TouchLegCharacter_Base(ui, UiAmount(TouchLegLib_Cell(row, 3), node + " " + id), sti(entry.bonus));
			continue;
		}
		// A skill at its maximum has no experience left to gain: the game writes no number.
		entry.experience = TouchLib_Trim(TouchLegLib_Cell(row, 2));
		entry.bonus = TouchLegCharacter_Bonus(TouchLegLib_Cell(row, 3), node + " " + id);
		entry.base = TouchLegCharacter_Base(ui, UiAmount(TouchLegLib_Cell(row, 4), node + " " + id), sti(entry.bonus));
	}
}

// Our icon of the post: the binding's, a fighter's by its place (three fighters, three blades).
string TouchLegCharacter_PostIcon(aref ui, int slot, string post)
{
	if (CheckAttribute(ui, "data.postIcons." + post)) return ui.data.postIcons.(post);
	return ui.data.fighters.("f" + (slot - (slot / 3) * 3));
}

// The officers on their posts (CHARACTERS_SCROLL slots that are posts, character_all.h FillCharactersScroll: a free
// one has no character) and the passengers that hold none.
void TouchLegCharacter_Posts(aref ui, aref out)
{
	aref model = TouchLegLib_Model(ui);
	aref posts;
	makearef(posts, out.posts);
	for (int k = 0; k < TouchLib_Count(model, "CHARACTERS_SCROLL.rows"); k++)
	{
		aref row = TouchLib_Item(model, "CHARACTERS_SCROLL.rows", k);
		int slot = sti(row.index);
		string post = GetOfficerTypeByNum(slot);
		if (post == "") continue; // the captain, companions, passengers and prisoners
		string pic = "pic" + (slot + 1);
		aref at = TouchLib_Add(posts, "p");
		at.slot = slot;
		at.post = post;
		at.role = GameInterface.CHARACTERS_SCROLL.(pic).str1;
		if (TouchLib_StartsWith(at.role, "#")) at.role = TouchLib_Cut(at.role, 1, strlen(at.role));
		at.icon = TouchLegCharacter_PostIcon(ui, slot, post);
		at.character = sti(GameInterface.CHARACTERS_SCROLL.(pic).character);
		at.label = "";
		at.image = "";
		at.skillValue = "";
		if (sti(at.character) <= 0) { at.character = -1; continue; }
		ref chr = GetCharacter(sti(at.character));
		at.skillValue = GetSkillValue(chr, "Skill", TouchLegCharacter_PostSkill(ui, chr, post));
		at.label = GetFullName(chr);
		TouchLegLib_Face(chr, at);
	}
	aref passengers;
	makearef(passengers, out.passengers);
	ref mc = GetMainCharacter();
	for (int i = 0; i < GetPassengersQuantity(mc); i++)
	{
		int idx = GetPassenger(mc, i);
		if (idx < 0) continue;
		chr = GetCharacter(idx);
		if (CheckAttribute(chr, "prisoned") && sti(chr.prisoned)) continue;
		if (CheckAttribute(chr, "isfree") && sti(chr.isfree) > 0) continue;
		at = TouchLib_Add(passengers, "p");
		at.character = idx;
		at.label = GetFullName(chr);
		at.rank = chr.rank;
		TouchLegLib_Face(chr, at);
	}
}

// Whether the game holds `slot` as its current one of the list (character_all.c nCurScrollNum): it takes a selection
// in its next frame, and opens and dismisses that one.
bool TouchLegCharacter_GameOn(int slot)
{
	return UiGameInt("nCurScrollNum") == slot;
}

// Whether the game holds `row` of its chooser (character_all.c nCurScrollOfficerNum): taken in its next frame too, and
// ACCEPT_ADD_OFFICER appoints that one, whichever row the list shows chosen.
bool TouchLegCharacter_ChooserOn(aref row)
{
	return row.value == "1" && UiGameInt("nCurScrollOfficerNum") == sti(row.index);
}

// The selected post of the list (its slot), -1 none.
int TouchLegCharacter_PostShown(aref model)
{
	int k = TouchLegLib_Selected(model, "CHARACTERS_SCROLL");
	if (k < 0) return -1;
	aref row = TouchLib_Item(model, "CHARACTERS_SCROLL.rows", k);
	return sti(row.index);
}

void TouchLegCharacter_Windows(aref ui, aref out)
{
	aref model = TouchLegLib_Model(ui);
	out.window = TouchLegCharacter_Window(model);
	int slot = TouchLegCharacter_PostShown(model);
	string role = "";
	string post = "";
	if (slot >= 0)
	{
		string pic = "pic" + (slot + 1);
		role = GameInterface.CHARACTERS_SCROLL.(pic).str1;
		if (TouchLib_StartsWith(role, "#")) role = TouchLib_Cut(role, 1, strlen(role));
		post = GetOfficerTypeByNum(slot);
	}
	// The game opens both on the scroll's current post, which its list always has.
	if ((out.window == "remove" || out.window == "assign") && slot < 0)
		UiError("character: the officer window " + out.window + " is open on no post");
	if (out.window == "remove")
	{
		int idx = sti(GameInterface.CHARACTERS_SCROLL.(pic).character);
		ref chr = GetCharacter(idx);
		string skill = TouchLegCharacter_PostSkill(ui, chr, post);
		object remove = {slot = slot, label = GetFullName(chr), role = role, skill = XI_ConvertString(skill),
		                 skillValue = GetSkillValue(chr, "Skill", skill), loyalty = TouchAdpCharacterWindow_Loyalty(chr),
		                 salary = GetMoneyForOfficerFull(chr), can = UiOffers(TouchLegCharacter_Remover(model), "press")};
		aref at;
		makearef(at, out.remove);
		CopyAttributes(at, &remove);
		TouchLegLib_Face(chr, at);
	}
	if (out.window == "assign")
	{
		out.assign.role = role;
		out.assign.icon = TouchLegCharacter_PostIcon(ui, slot, post);
		aref rows;
		makearef(rows, out.assign.rows);
		for (int k = 0; k < TouchLib_Count(model, "PASSENGERSLIST.rows"); k++)
		{
			aref row = TouchLib_Item(model, "PASSENGERSLIST.rows", k);
			int character = TouchLegLib_ListCharacter("PASSENGERSLIST", row);
			chr = GetCharacter(character);
			skill = TouchLegCharacter_PostSkill(ui, chr, post);
			aref entry = TouchLib_Add(rows, "r");
			entry.key = "" + character;
			entry.label = GetFullName(chr);
			entry.rank = chr.rank;
			entry.salary = GetMoneyForOfficerFull(chr);
			entry.skill = XI_ConvertString(skill);
			entry.skillValue = GetSkillValue(chr, "Skill", skill);
			entry.busy = TouchLegCharacter.step.kind == "assign" && sti(TouchLegCharacter.step.character) == character;
			TouchLegLib_Face(chr, entry);
		}
	}
	if (out.window == "message")
	{
		out.message.title = TouchLib_Trim(TouchLegLib_Label(model, "MSG_WINDOW_CAPTION"));
		out.message.text = TouchLib_Trim(TouchLegLib_Label(model, "MSG_WINDOW_TEXT"));
		object asked;
		if (!CheckAttribute(model, "MSG_OK") && TouchLegLib_Question(model, &asked)) out.message.text = TouchLib_Trim(TouchLegLib_Text(model, asked.text));
	}
}

// The game's own answer buttons of its start window (the PIRATES points of a new hero).
void TouchLegCharacter_Actions(aref ui, aref out)
{
	aref model = TouchLegLib_Model(ui);
	aref actions;
	makearef(actions, out.actions);
	object nodes = {a0 = "GAME_CANCEL", a1 = "GAME_ACCEPT"};
	object ids = {a0 = "game-cancel", a1 = "game-accept"};
	for (int k = 0; k < 2; k++)
	{
		string key = "a" + k;
		string node = nodes.(key);
		if (!CheckAttribute(model, node)) continue;
		aref at = TouchLib_Add(actions, "a");
		at.id = ids.(key);
		at.label = UiOneLine(TouchLegLib_Label(model, node));
		at.primary = k == 1;
		at.can = UiOffers(node, "press");
	}
}

void TouchAdpCharacter_State(aref ui, aref out)
{
	aref model = TouchLegLib_Model(ui);
	if (UiFirst()) DeleteAttribute(&TouchLegCharacter, "");
	if (!CheckAttribute(&TouchLegCharacter, "step")) TouchLegCharacter_Step("", "", "");
	out.title = UiOneLine(TouchLegLib_Label(model, "TITLE"));
	out.full = sti(ui.data.full);
	if (sti(out.full)) TouchLegLib_Sections(model, out);
	// Salaries divide by the hero's skills, which the game keeps for a while with the posts of that moment: dropped
	// as the game's own windows drop it before they fill their tables (character_all.c FillSkillTables).
	DelBakSkillAttr(GetMainCharacter());
	int character;
	out.shown = -1;
	out.waiting = false;
	if (sti(out.full))
	{
		TouchLegCharacter_PeopleTabs(ui, out);
		int listed = TouchLegLib_People(model, out);
		out.shown = TouchLegCharacter_Shown(model, out, listed);
		aref person = TouchLib_Item(out, "people", sti(out.shown));
		character = sti(person.character);
		out.waiting = listed >= 0 && listed != sti(out.shown);
		if (sti(out.waiting))
		{
			// The game shows the person of the slot picked in its next frame.
			string answer = UiAnswer();
			if (answer == "waiting" || answer == "applied") UiAwait();
		}
	}
	else character = UiGameInt("xi_refCharacter.index");
	out.character = character;
	TouchLegCharacter.character = character;
	ref chr = GetCharacter(character);
	TouchAdpCharacterWindow_Card(ui, chr, out);
	TouchLegCharacter_Actions(ui, out);
	out.free.skill = 0;
	if (TouchLegLib_Label(model, "FREE_SKILL") != "") out.free.skill = UiAmount(TouchLegLib_Label(model, "FREE_SKILL"), "FREE_SKILL");
	out.free.special = 0;
	if (TouchLegLib_Label(model, "FREE_SPECIAL") != "")
		out.free.special = UiAmount(TouchLegLib_Label(model, "FREE_SPECIAL"), "FREE_SPECIAL");
	out.free.self = 0;
	out.free.ship = 0;
	if (CheckAttribute(chr, "perks.FreePoints_self")) out.free.self = sti(chr.perks.FreePoints_self);
	if (CheckAttribute(chr, "perks.FreePoints_ship")) out.free.ship = sti(chr.perks.FreePoints_ship);
	out.next.self.exp = 0;
	out.next.ship.exp = 0;
	if (CheckAttribute(chr, "perks.FreePoints_self_exp")) out.next.self.exp = sti(chr.perks.FreePoints_self_exp);
	if (CheckAttribute(chr, "perks.FreePoints_ship_exp")) out.next.ship.exp = sti(chr.perks.FreePoints_ship_exp);
	out.next.self.rate = GetFreePoints_SelfRate(chr);
	out.next.ship.rate = GetFreePoints_ShipRate(chr);
	string self = ui.data.groups.self;
	string ship = ui.data.groups.ship;
	out.groups.self = TouchLegCharacter_Group(model, TouchLegCharacter_Caption(self));
	out.groups.ship = "";
	if (CheckAttribute(model, ship)) out.groups.ship = TouchLegCharacter_Group(model, TouchLegCharacter_Caption(ship));
	out.groupShip = CheckAttribute(model, ship) && model.(ship).value == "1";
	TouchLegCharacter_Table(ui, "special", out);
	TouchLegCharacter_Table(ui, "personal", out);
	TouchLegCharacter_Table(ui, "ship", out);
	// Characteristics take points in the start window only, while the game offers its rows.
	out.specialPoints = false;
	if ((sti(out.free.special) > 0 || CheckAttribute(model, "GAME_ACCEPT")) && TouchLib_Count(model, "TABLE_SPECIAL.rows") > 0)
	{
		aref first = TouchLib_Item(model, "TABLE_SPECIAL.rows", 0);
		out.specialPoints = CheckAttribute(first, "offers.select");
	}
	TouchAdpCharacterWindow_Perks(ui, chr, out);
	TouchLegCharacter_Posts(ui, out);
	TouchLegCharacter_Windows(ui, out);
	if (TouchAdpCharacterWindow_Follow(ui, out)) UiAwait();
	else { if (TouchLegCharacter_Follow(ui, out)) UiAwait(); }
}

// The next step of the move asked for, in this model; true when one was sent (its answer comes in a later frame).
bool TouchLegCharacter_Follow(aref ui, aref out)
{
	aref model = TouchLegLib_Model(ui);
	string answer = UiAnswer();
	if (answer == "" || answer == "refused") TouchLegCharacter_Step("", "", "");
	string kind = TouchLegCharacter.step.kind;
	string what = TouchLegCharacter.step.what;
	string window = out.window;
	if (kind == "") return false;
	if (answer == "waiting") return false;
	string key;
	if (kind == "skill")
	{
		string node = TouchLegCharacter_Node(TouchLegCharacter.step.table);
		key = TouchLegCharacter_Row(model, node, what);
		if (key == "") UiError("character: the skill row " + what + " is gone");
		if (!TouchLegCharacter_Selected(model, node, key)) return false;
		bool up = sti(TouchLegCharacter.step.up);
		TouchLegCharacter_Step("", "", "");
		return TouchLegCharacter_Arrow(model, what, up);
	}
	if (kind == "post")
	{
		// A window of the post opened is the game's answer, its refusal ("message") too: the player's to read.
		bool opened = TouchLegCharacter.step.stage == "open";
		if (window == "remove" || window == "assign" || (opened && window != "")) { TouchLegCharacter_Step("", "", ""); return false; }
		if (window != "") return TouchLegCharacter_CloseWindow(model);
		if (TouchLegCharacter_PostShown(model) != sti(what) || opened) return false;
		// The game opens the post it holds, which it takes from the list in its next frame (ProcessFrame), a change
		// no model shows: built again until it has.
		if (!TouchLegCharacter_GameOn(sti(what)))
		{
			UiRebuild();
			return true;
		}
		TouchLegCharacter.step.stage = "open";
		TouchLegCharacter_Send(model, "CHARACTERS_SCROLL", "r" + what, "activate");
		return true;
	}
	if (kind == "assign")
	{
		// The chooser closed (assigned, or the game cancelled it), or its rows are now of another post or person: a
		// tap of then is not carried to someone else.
		if (window != "assign" || TouchLegCharacter_PostShown(model) != sti(TouchLegCharacter.step.post))
		{
			TouchLegCharacter_Step("", "", "");
			return false;
		}
		aref row = TouchLib_Item(model, "PASSENGERSLIST.rows", sti(what));
		if (TouchLegLib_ListCharacter("PASSENGERSLIST", row) != sti(TouchLegCharacter.step.character))
		{
			TouchLegCharacter_Step("", "", "");
			return false;
		}
		if (row.value != "1") return false;
		if (!TouchLegCharacter_ChooserOn(row))
		{
			UiRebuild();
			return true;
		}
		TouchLegCharacter_Step("", "", "");
		if (!UiOffers("ACCEPT_ADD_OFFICER", "press")) UiError("character: the post chooser refuses its row " + what);
		UiSend("ACCEPT_ADD_OFFICER", "press", "");
		return true;
	}
	if (kind == "section")
	{
		if (window != "") return TouchLegCharacter_CloseWindow(model);
		TouchLegCharacter_Step("", "", "");
		TouchLegLib_Section(model, what);
		return true;
	}
	return false;
}

// The game's arrow of the selected skill row pressed; false where it offers none (the limit is the game's).
bool TouchLegCharacter_Arrow(aref model, string id, bool up)
{
	string node = "B_SKILLDOWN";
	if (up) node = "B_SKILLUP";
	if (!TouchLegCharacter_ArrowOn(model, node)) return false;
	UiSend(node, "press", "");
	int added = TouchLegCharacter_Added(id);
	if (up) added++;
	else added--;
	string person = TouchLegCharacter_PersonKey();
	TouchLegCharacter.added.(person).(id) = added;
	return true;
}

void TouchAdpCharacter_Person(aref ui, int person)
{
	aref model = TouchLegLib_Model(ui);
	object state;
	TouchLegLib_People(model, &state);
	TouchLegCharacter_Step("", "", "");
	TouchLegLib_PickPerson(model, &state, person);
}

// The game's tabs over its people list (the binding's peopleTabs.t<k>.{button, caption}), the shown one as the game
// draws it.
void TouchLegCharacter_PeopleTabs(aref ui, aref out)
{
	if (!CheckAttribute(ui, "data.peopleTabs")) return;
	aref model = TouchLegLib_Model(ui);
	aref tabs, tab, at, list;
	makearef(tabs, ui.data.peopleTabs);
	makearef(list, out.peopleTabs);
	for (int k = 0; k < GetAttributesNum(tabs); k++)
	{
		tab = GetAttributeN(tabs, k);
		at = TouchLib_Add(list, "t");
		at.label = UiOneLine(TouchLegLib_Label(model, tab.caption));
		at.selected = TouchLegLib_TabShown(model, tab.button);
		at.can = UiOffers(tab.button, "press");
	}
}

void TouchAdpCharacter_PeopleTab(aref ui, int tab)
{
	aref button = TouchLib_Item(ui, "data.peopleTabs", tab);
	TouchLegCharacter_Step("", "", "");
	TouchAdpCharacterWindow_Drop();
	UiSend(button.button, "press", "");
}

void TouchAdpCharacter_Group(aref ui, bool ship)
{
	string node = ui.data.groups.self;
	if (ship) node = ui.data.groups.ship;
	TouchAdpCharacterWindow_Drop();
	UiSend(node, "press", "");
}

void TouchAdpCharacter_Skill(aref ui, string table, int k, bool up)
{
	aref model = TouchLegLib_Model(ui);
	string node = TouchLegCharacter_Node(table);
	aref row = TouchLib_Item(model, node + ".rows", k);
	if (row.value == "1")
	{
		TouchLegCharacter_Arrow(model, row.id, up);
		return;
	}
	TouchLegCharacter_Step("skill", row.id, "");
	TouchLegCharacter.step.table = table;
	TouchLegCharacter.step.up = up;
	TouchLegCharacter_Send(model, node, GetAttributeName(row), "select");
}

void TouchAdpCharacter_Learn(aref ui, string perk)
{
	TouchLegCharacter_Step("", "", "");
	TouchAdpCharacterWindow_Learn(ui, perk);
}

void TouchAdpCharacter_Help(aref ui, string table, int k, aref out)
{
	aref row = TouchLib_Item(TouchLegLib_Model(ui), TouchLegCharacter_Node(table) + ".rows", k);
	TouchAdpCharacterWindow_Help(ui, table, row.id, GetCharacter(sti(TouchLegCharacter.character)), out);
}

void TouchAdpCharacter_Post(aref ui, int slot)
{
	aref model = TouchLegLib_Model(ui);
	string key = "r" + slot;
	if (!CheckAttribute(model, "CHARACTERS_SCROLL.rows." + key)) UiError("character: the character list has no slot " + slot);
	if (TouchLegCharacter_PostShown(model) == slot && TouchLegCharacter_GameOn(slot))
	{
		TouchLegCharacter_Step("post", slot, "open");
		TouchLegCharacter_Send(model, "CHARACTERS_SCROLL", key, "activate");
		return;
	}
	TouchLegCharacter_Step("post", slot, "");
	TouchLegCharacter_Send(model, "CHARACTERS_SCROLL", key, "select");
}

void TouchAdpCharacter_Assign(aref ui, int candidate)
{
	aref model = TouchLegLib_Model(ui);
	aref row = TouchLib_Item(model, "PASSENGERSLIST.rows", candidate);
	TouchLegCharacter_Step("assign", candidate, "");
	TouchLegCharacter.step.character = TouchLegLib_ListCharacter("PASSENGERSLIST", row);
	TouchLegCharacter.step.post = TouchLegCharacter_PostShown(model);
	if (TouchLegCharacter_ChooserOn(row))
	{
		TouchLegCharacter_Step("", "", "");
		UiSend("ACCEPT_ADD_OFFICER", "press", "");
		return;
	}
	TouchLegCharacter_Send(model, "PASSENGERSLIST", GetAttributeName(row), "select");
}

void TouchAdpCharacter_Dismiss(aref ui)
{
	UiSend(TouchLegCharacter_Remover(TouchLegLib_Model(ui)), "press", "");
}

void TouchAdpCharacter_Close(aref ui)
{
	TouchLegCharacter_Step("", "", "");
	TouchLegCharacter_CloseWindow(TouchLegLib_Model(ui));
}

void TouchAdpCharacter_Act(aref ui, string action)
{
	if (action == "game-accept") UiSend("GAME_ACCEPT", "press", "");
	else UiSend("GAME_CANCEL", "press", "");
}

void TouchAdpCharacter_Section(aref ui, string section)
{
	aref model = TouchLegLib_Model(ui);
	if (TouchLegCharacter_CloseWindow(model))
	{
		TouchLegCharacter_Step("section", section, "");
		return;
	}
	TouchLegCharacter_Step("", "", "");
	TouchLegLib_Section(model, section);
}

void TouchAdpCharacter_Leave(aref ui)
{
	if (CheckAttribute(ui, "model.EXIT_BTN")) { if (UiOffers("EXIT_BTN", "press")) { UiSend("EXIT_BTN", "press", ""); return; } }
	UiBack("");
}

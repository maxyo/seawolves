// SPDX-License-Identifier: GPL-3.0-only
// The character, a hero section (and the card of one person): the person with the game's figures, the characteristics
// and skills with the points to spend and the game's description of each, the game's two perk groups as a tree each with the
// chosen perk described and learned by the game, and the officers on their posts with the game's chooser and
// dismissal; the header switches between the people of the company.

#event_handler("UiBuild", "TouchCharacter_Build");
#event_handler("UiTap", "TouchCharacter_Tap");

// The adapter's state of the last build (.game), the tab (skills, perks, officers), the perk described (.perk), the
// skill row described (.help.{table, row (its id)}, absent none; the table "trait": one of the person's traits), the one points go into (.skill.{table, row}), the group asked for until the game shows it
// (.wanted, -1 none, 0 personal, 1 ship), the post tapped (.posted, -1), the people's list open (.open), a refused learn tapped
// (.nudge: its build shows what is missing), the person the HUD asked for (.asked, -1).
object TouchCharacter;
object TouchCharacter_View;
object TouchCharacter_Header; // the section tapped while the game opens it (TouchLib_Section)

string TouchCharacter_FillThree(string text, string first, string second, string third)
{
	int at = findSubStr(text, "{3}", 0);
	if (at >= 0) text = TouchLib_Cut(text, 0, at) + third + TouchLib_Cut(text, at + 3, strlen(text));
	return TouchLib_FillTwo(text, first, second);
}

string TouchCharacter_Signed(int value)
{
	if (value < 0) return "−" + (-value);
	return "+" + value;
}

void TouchCharacter_Tab(aref tabs, string id, string label, bool selected, int badge)
{
	aref at = TouchLib_Add(tabs, "t");
	at.id = id;
	at.label = label;
	at.selected = selected;
	at.badge = "";
	if (badge > 0) at.badge = badge;
}

void TouchCharacter_Tabs(aref game, aref view)
{
	aref tabs;
	makearef(tabs, view.tabs);
	string tab = TouchCharacter.tab;
	bool ship = sti(game.groupShip);
	TouchCharacter_Tab(tabs, "skills", UiText("hero.tab_skills"), tab == "skills", sti(game.free.skill));
	string label = game.groups.self;
	if (label == "") label = UiText("hero.tab_perks");
	TouchCharacter_Tab(tabs, "perks1", label, tab == "perks" && !ship, sti(game.free.self));
	if (game.groups.ship != "") TouchCharacter_Tab(tabs, "perks2", game.groups.ship, tab == "perks" && ship, sti(game.free.ship));
	if (sti(game.full)) TouchCharacter_Tab(tabs, "officers", UiText("hero.tab_officers"), tab == "officers", 0);
}

void TouchCharacter_Bar(aref bar, aref figure)
{
	bar.value = 100;
	if (sti(figure.max) > 0) bar.value = makeint(sti(figure.now) * 100 / sti(figure.max));
	if (sti(bar.value) > 100) bar.value = 100;
	if (sti(bar.value) < 0) bar.value = 0;
	bar.text = figure.now;
}

aref TouchCharacter_Line(aref lines, string k, string v, string tone)
{
	aref line = TouchLib_Add(lines, "l");
	line.k = k;
	line.v = v;
	if (tone != "") line.tone = tone;
	return line;
}

void TouchCharacter_Card(aref game, aref view)
{
	aref from, card;
	makearef(from, game.card);
	makearef(card, view.card);
	card.title = from.name;
	card.sub = "";
	if (from.rank != "") card.sub = from.rank + " " + from.rankValue;
	card.roles = "";
	if (sti(game.shown) >= 0)
	{
		aref person = TouchLib_Item(game, "people", sti(game.shown));
		card.roles = person.meta;
	}
	TouchLib_Copy(card, "portrait", from, "portrait");
	aref bar, figure;
	makearef(bar, card.health);
	makearef(figure, from.health);
	TouchCharacter_Bar(bar, figure);
	makearef(bar, card.energy);
	makearef(figure, from.energy);
	TouchCharacter_Bar(bar, figure);
	aref lines, facts;
	makearef(lines, card.lines);
	if (from.healthWord != "")
	{
		string tone = "ok";
		if (sti(from.healthBad)) tone = "danger";
		aref health = TouchCharacter_Line(lines, from.healthCaption, from.healthWord, tone);
		health.casing = "lower"; // the game's word is in capitals (GetHealthName); the pack lowers it in the line
	}
	if (from.standing.value != "")
	{
		string standing = TouchLib_Quantity(from.standing.value);
		if (sti(from.standing.authority)) standing = standing + " / 100";
		TouchCharacter_Line(lines, from.standing.caption, standing, "");
	}
	if (sti(from.salary) > 0)
	{
		aref line = TouchCharacter_Line(lines, UiText("hero.salary"), TouchLib_Thousands(sti(from.salary)), "gold");
		line.after = " " + UiText("hero.per_month");
	}
	makearef(facts, card.facts);
	for (int k = 0; k < TouchLib_Count(game, "card.facts"); k++)
	{
		aref fact = TouchLib_Item(game, "card.facts", k);
		if (fact.caption == from.rank) continue; // stands under the name
		aref known = TouchLib_Add(facts, "f");
		known.k = fact.caption;
		known.v = TouchLib_Quantity(fact.value);
	}
	if (from.reputation != "")
	{
		known = TouchLib_Add(facts, "f");
		known.k = UiText("hero.reputation");
		known.v = from.reputation;
	}
	aref actions;
	makearef(actions, card.actions);
	for (k = 0; k < TouchLib_Count(game, "actions"); k++)
	{
		aref action = TouchLib_Item(game, "actions", k);
		aref at = TouchLib_Add(actions, "a");
		at.id = action.id;
		at.label = action.label;
		at.variant = "secondary";
		if (sti(action.primary)) at.variant = "primary";
		at.disabled = !sti(action.can);
		at.reason = "";
		at.busy = UiPending(action.id);
	}
}

// The rest of the game's figures with the reputation, for the portrait's sheet.
string TouchCharacter_Facts(aref game)
{
	string text = "";
	string newline = TouchLib_Newline();
	for (int k = 0; k < TouchLib_Count(game, "card.facts"); k++)
	{
		aref fact = TouchLib_Item(game, "card.facts", k);
		text += fact.caption + ": " + TouchLib_Quantity(fact.value) + newline;
	}
	if (game.card.reputation != "") text += UiText("hero.reputation") + ": " + game.card.reputation + newline;
	return text;
}

// The skills of the table take points now: the characteristics in a new hero's window, else the others while a point is
// free or one put in this visit may be taken back.
bool TouchCharacter_Spends(aref game, string table)
{
	if (table == "special") return sti(game.specialPoints);
	if (sti(game.specialPoints)) return false;
	if (sti(game.free.skill) > 0) return true;
	for (int t = 0; t < 2; t++)
	{
		string of = "personal";
		if (t == 1) of = "ship";
		for (int k = 0; k < TouchLib_Count(game, "tables." + of + ".rows"); k++)
		{
			aref row = TouchLib_Item(game, "tables." + of + ".rows", k);
			if (sti(row.added) != 0) return true;
		}
	}
	return false;
}

// Green above the base, red below it.
string TouchCharacter_BonusTone(int bonus)
{
	if (bonus > 0) return "ok";
	if (bonus < 0) return "danger";
	return "";
}

// The game names blade and gun skills by pairs ("Rapiers/Swords"): the first word, the whole stands over the description.
string TouchCharacter_Short(string name)
{
	int slash = findSubStr(name, "/", 0);
	if (slash <= 0) return name;
	return TouchLib_Trim(TouchLib_Cut(name, 0, slash));
}

// A figure of the game's group `table` (special, personal, ship): the value the game uses. Its id names the group too.
void TouchCharacter_Figure(aref cells, string table, aref row)
{
	aref cell = TouchLib_Add(cells, "c");
	cell.id = table + ":" + row.id;
	cell.name = TouchCharacter_Short(row.name);
	cell.value = sti(row.base) + sti(row.bonus);
	cell.tone = TouchCharacter_BonusTone(sti(row.bonus));
	cell.added = "";
	if (sti(row.added) > 0) cell.added = TouchCharacter_Signed(sti(row.added));
	cell.selected = TouchCharacter.skill.table == table && TouchCharacter.skill.row == row.id;
	if (table == "special") return;
	cell.icon = row.icon;
	cell.experience = 100;
	if (row.experience != "") cell.experience = UiAmount(row.experience, "a skill's experience");
}

// The points to spend: the skill they go into (the one tapped, else the first that takes them), the base they raise.
void TouchCharacter_Spend(aref game, aref view)
{
	string first = "personal";
	int free = sti(game.free.skill);
	if (sti(game.specialPoints)) { first = "special"; free = sti(game.free.special); }
	int k = -1;
	if (!TouchCharacter_Spends(game, first)) { TouchCharacter.skill.table = ""; TouchCharacter.skill.row = ""; return; }
	if (CheckAttribute(&TouchCharacter, "skill.table") && TouchCharacter_Spends(game, TouchCharacter.skill.table))
		k = TouchLib_Find(game, "tables." + TouchCharacter.skill.table + ".rows", "id", TouchCharacter.skill.row);
	if (k < 0)
	{
		k = 0;
		if (TouchLib_Count(game, "tables." + first + ".rows") == 0) UiError("character: the game has points and no skill to put them in");
		aref top = TouchLib_Item(game, "tables." + first + ".rows", 0);
		TouchCharacter.skill.table = first;
		TouchCharacter.skill.row = top.id;
	}
	string table = TouchCharacter.skill.table;
	aref row = TouchLib_Item(game, "tables." + table + ".rows", k);
	aref spend;
	makearef(spend, view.spend);
	spend.icon = row.icon;
	spend.name = TouchCharacter_Short(row.name);
	spend.free = free;
	spend.value = row.base;
	spend.tone = "";
	if (sti(row.added) > 0) spend.tone = "ok";
	spend.bonus = "";
	if (sti(row.bonus) != 0) spend.bonus = TouchCharacter_Signed(sti(row.bonus));
	spend.bonusTone = TouchCharacter_BonusTone(sti(row.bonus));
	spend.up = free > 0;
	spend.down = sti(row.added) > 0 || (table == "special" && TouchLib_Count(game, "actions") > 0);
	// The row the game holds shows the arrows it offers: it takes them away at the last free point and at a limit.
	if (sti(row.held))
	{
		spend.up = sti(row.up);
		spend.down = sti(spend.down) && sti(row.down);
	}
	UiOn("skill-about", "");
	UiOn("skill-points", "inc");
	UiOn("skill-points", "dec");
}

void TouchCharacter_Skills(aref game, aref view)
{
	TouchCharacter_Spend(game, view);
	aref words, columns, column, cells;
	makearef(words, view.skills.words);
	makearef(columns, view.skills.columns);
	for (int k = 0; k < TouchLib_Count(game, "tables.special.rows"); k++)
		TouchCharacter_Figure(words, "special", TouchLib_Item(game, "tables.special.rows", k));
	for (int t = 0; t < 2; t++)
	{
		string table = "personal";
		if (t == 1) table = "ship";
		for (k = 0; k < TouchLib_Count(game, "tables." + table + ".rows"); k++)
		{
			if (k < TouchLib_Count(view, "skills.columns")) column = TouchLib_Item(view, "skills.columns", k);
			else column = TouchLib_Add(columns, "k");
			makearef(cells, column.cells);
			TouchCharacter_Figure(cells, table, TouchLib_Item(game, "tables." + table + ".rows", k));
		}
	}
	aref traits;
	makearef(traits, view.skills.traits);
	for (k = 0; k < TouchLib_Count(game, "traits"); k++)
	{
		aref trait = TouchLib_Item(game, "traits", k);
		aref at = TouchLib_Add(traits, "t");
		at.id = "trait:" + trait.id;
		at.kind = trait.kind;
		at.name = trait.name;
		TouchLib_Copy(at, "image", trait, "image");
	}
	UiOn("skills", "row");
}

// k of the perk with that id in game.perks.nodes, -1 none (ids compare without case, as the game's do).
int TouchCharacter_Perk(aref game, string id)
{
	if (id == "" || !CheckAttribute(game, "perkAt." + id)) return -1;
	return sti(game.perkAt.(id));
}

// What the perks' tree asks over and over, found once a build: where each perk is (perkAt.<id>) and which lack one they
// need (a node's .locked).
void TouchCharacter_PerksFound(aref game)
{
	aref node;
	for (int k = 0; k < TouchLib_Count(game, "perks.nodes"); k++)
	{
		node = TouchLib_Item(game, "perks.nodes", k);
		string key = node.id;
		game.perkAt.(key) = k;
	}
	for (int e = 0; e < TouchLib_Count(game, "perks.edges"); e++)
	{
		aref edge = TouchLib_Item(game, "perks.edges", e);
		if (sti(edge.met)) continue;
		int to = TouchCharacter_Perk(game, edge.to);
		if (to < 0) continue;
		node = TouchLib_Item(game, "perks.nodes", to);
		node.locked = true;
	}
}

string TouchCharacter_State(aref game, int k)
{
	aref node = TouchLib_Item(game, "perks.nodes", k);
	if (sti(node.learned)) return "learned";
	if (CheckAttribute(node, "locked")) return "locked";
	return "open";
}

void TouchCharacter_Image(aref node, string state, aref out)
{
	aref image;
	makearef(image, node.image);
	CopyAttributes(out, image);
	if (CheckAttribute(out, "kind") && out.kind == "token")
	{
		out.enamel = "red";
		if (state != "learned" && state != "open") out.enamel = "iron";
	}
}

string TouchCharacter_GroupIcon(bool ship)
{
	if (ship) return "ship";
	return "hero";
}

// A perk named in the description: what it needs or opens.
void TouchCharacter_Link(aref game, aref rows, int k, bool met, bool ship)
{
	aref node = TouchLib_Item(game, "perks.nodes", k);
	string state = TouchCharacter_State(game, k);
	aref at = TouchLib_Add(rows, "r");
	at.perk = node.id;
	at.name = node.label;
	aref image;
	makearef(image, at.image);
	TouchCharacter_Image(node, state, image);
	if (!sti(node.learned) && CheckAttribute(image, "kind") && image.kind == "token") image.enamel = "iron";
	at.met = met;
	at.nudge = false;
	at.state = state;
	at.other = sti(node.ship) != ship;
	at.groupIcon = "";
	if (sti(at.other)) at.groupIcon = TouchCharacter_GroupIcon(sti(node.ship));
}

// What is still missing first, then this tab's perks before the other group's.
void TouchCharacter_Links(aref game, aref out, aref links)
{
	for (int pass = 0; pass < 4; pass++)
	{
		for (int k = 0; k < GetAttributesNum(links); k++)
		{
			aref link = GetAttributeN(links, k);
			int rank = 0;
			if (sti(link.met)) rank += 2;
			if (sti(link.other)) rank += 1;
			if (rank != pass) continue;
			aref at = TouchLib_Add(out, "r");
			CopyAttributes(at, link);
		}
	}
}

void TouchCharacter_Perks(aref ui, aref game, aref view)
{
	bool ship = sti(game.groupShip);
	string group = "self";
	if (ship) group = "ship";
	int free = sti(game.free.(group));
	view.perksEmpty = UiText("hero.no_perks");
	if (free < 0) free = 0;
	int count = TouchLib_Count(game, "perks.nodes");
	bool table = false;
	for (int k = 0; k < count; k++)
	{
		aref node = TouchLib_Item(game, "perks.nodes", k);
		if (sti(node.table)) table = true;
	}
	if (!table) return;
	object layout;
	aref nodes, edges;
	makearef(nodes, game.perks.nodes);
	makearef(edges, game.perks.edges);
	UiTreeLayout(nodes, edges, &layout);
	if (!sti(layout.valid)) UiError("character: the game's perks link in a circle or to a perk it has not");
	// The perk described: the one asked for, else the group's first in reading order (the top row, from the left).
	int selected = TouchCharacter_Perk(game, TouchCharacter.perk);
	if (selected < 0)
	{
		for (k = 0; k < count; k++)
		{
			node = TouchLib_Item(game, "perks.nodes", k);
			if (!sti(node.table)) continue;
			aref place = TouchLib_Item(&layout, "places", k);
			if (selected < 0) { selected = k; continue; }
			aref best = TouchLib_Item(&layout, "places", selected);
			if (sti(place.top) < sti(best.top) || (sti(place.top) == sti(best.top) && sti(place.left) < sti(best.left))) selected = k;
		}
	}
	aref chosen = TouchLib_Item(game, "perks.nodes", selected);
	TouchCharacter.perk = chosen.id;
	// The links as <ui-links> draws them: 2 the selected perk's (on top), 1 from a learned perk, 0 the others.
	string links = "";
	for (int j = 0; j < TouchLib_Count(&layout, "links"); j++)
	{
		aref link = TouchLib_Item(&layout, "links", j);
		int from = TouchCharacter_Perk(game, link.from);
		int to = TouchCharacter_Perk(game, link.to);
		aref source = TouchLib_Item(game, "perks.nodes", from);
		int kind = 0;
		if (sti(source.learned)) kind = 1;
		if (from == selected || to == selected) kind = 2;
		if (links != "") links += ";";
		links += kind + " " + link.points;
	}
	aref tree, list;
	makearef(tree, view.tree);
	makearef(list, tree.nodes);
	tree.links = links;
	tree.width = layout.width;
	tree.height = layout.height;
	for (k = 0; k < count; k++)
	{
		node = TouchLib_Item(game, "perks.nodes", k);
		place = TouchLib_Item(&layout, "places", k);
		string state = TouchCharacter_State(game, k);
		aref at = TouchLib_Add(list, "n");
		at.id = node.id;
		at.name = node.label;
		aref image;
		makearef(image, at.image);
		TouchCharacter_Image(node, state, image);
		at.state = state;
		at.selected = k == selected;
		at.other = sti(node.ship) != ship;
		at.groupIcon = TouchCharacter_GroupIcon(sti(node.ship));
		at.left = place.left;
		at.top = place.top;
		at.reveal = "";
		if (k == selected) at.reveal = group + ":" + node.id;
		at.revealTop = sti(place.top) - 16;
	}
	UiOn("perks", "row");
	TouchCharacter_Detail(game, view, selected, free);
}

// The panel of the perk described: what it needs and what it opens, each a row that describes that perk.
void TouchCharacter_Detail(aref game, aref view, int selected, int free)
{
	bool full = sti(game.full);
	bool ship = sti(game.groupShip);
	string group = "self";
	if (ship) group = "ship";
	aref node = TouchLib_Item(game, "perks.nodes", selected);
	bool learned = sti(node.learned);
	bool external = !sti(node.table);
	bool shipPerk = sti(node.ship);
	bool can = full && !external && !learned && sti(node.can) && game.refused != node.id;
	object needs, opens;
	for (int e = 0; e < TouchLib_Count(game, "perks.edges"); e++)
	{
		aref edge = TouchLib_Item(game, "perks.edges", e);
		if (TouchCharacter_Perk(game, edge.to) == selected)
			TouchCharacter_Link(game, &needs, TouchCharacter_Perk(game, edge.from), sti(edge.met), ship);
		if (TouchCharacter_Perk(game, edge.from) == selected)
		{
			int to = TouchCharacter_Perk(game, edge.to);
			aref target = TouchLib_Item(game, "perks.nodes", to);
			TouchCharacter_Link(game, &opens, to, sti(target.learned), ship);
		}
	}
	aref detail, rows;
	makearef(detail, view.detail);
	detail.id = "detail:" + group + ":" + node.id;
	detail.title = node.label;
	detail.text = node.text;
	aref image;
	makearef(image, detail.image);
	TouchCharacter_Image(node, TouchCharacter_State(game, selected), image);
	detail.group = "";
	if (external || shipPerk != ship) detail.group = game.groups.(TouchCharacter_Group(shipPerk));
	detail.groupIcon = TouchCharacter_GroupIcon(shipPerk);
	makearef(rows, detail.requires);
	TouchCharacter_Links(game, rows, &needs);
	makearef(rows, detail.opens);
	TouchCharacter_Links(game, rows, &opens);
	detail.note = "";
	if (!external && sti(node.officer)) detail.note = UiText("hero.officer_has");
	detail.why = "";
	if (full && !external && !learned) detail.why = node.why;
	detail.points = "";
	detail.learn = "";
	detail.go = "";
	UiOn("perk-detail", "go");
	if (external)
	{
		// A perk of the other group is read here; it is learned in its own tab.
		detail.go.id = "perk-open-group";
		detail.go.label = UiText("hero.open_group");
		UiOn("perk-open-group", "");
	}
	else if (full)
	{
		// Learned by a hold (what cannot be undone); the game decides, its refusal turns the button off.
		detail.learn.id = "perk-learn";
		detail.learn.label = UiText("hero.learn");
		if (learned) detail.learn.label = UiText("hero.learned");
		detail.learn.disabled = !can;
		detail.learn.busy = sti(game.learning);
		UiOn("perk-learn", "click");
		UiOn("perk-learn", "refused");
		int rate = sti(game.next.(group).rate);
		detail.points.free = free;
		detail.points.price = "";
		if (!learned) detail.points.price = node.price;
		detail.points.next = "";
		detail.points.value = 0;
		detail.points.nudge = false;
		if (rate > 0)
		{
			int gained = sti(game.next.(group).exp);
			detail.points.next = TouchLib_Thousands(gained) + " / " + TouchLib_Thousands(rate);
			detail.points.value = makeint(gained * 100 / rate);
		}
	}
	// What a refused learn points at, in the build after its tap: the missing perks, or the free points.
	bool nudge = full && !external && !learned && !can && sti(TouchCharacter.nudge);
	if (!nudge) return;
	for (int k = 0; k < TouchLib_Count(detail, "requires"); k++)
	{
		aref need = TouchLib_Item(detail, "requires", k);
		need.nudge = !sti(need.met);
	}
	detail.points.nudge = free <= 0 || (node.price != "" && sti(node.price) > free);
}

string TouchCharacter_Group(bool ship)
{
	if (ship) return "ship";
	return "self";
}

// The person's place in the game's list of people, -1 when the list shown has them not.
int TouchCharacter_Listed(aref game, string character)
{
	return TouchLib_Find(game, "people", "character", character);
}

void TouchCharacter_Officers(aref game, aref view)
{
	aref posts, passengers;
	makearef(posts, view.posts);
	makearef(passengers, view.passengers);
	for (int k = 0; k < TouchLib_Count(game, "posts"); k++)
	{
		aref post = TouchLib_Item(game, "posts", k);
		aref at = TouchLib_Add(posts, "p");
		at.id = post.slot;
		at.icon = post.icon;
		at.taken = sti(post.character) >= 0;
		at.name = post.role;
		at.meta = "";
		at.value = "";
		at.image = "";
		if (sti(at.taken))
		{
			at.name = post.label;
			at.meta = post.role;
			at.value = post.skillValue;
			TouchLib_Copy(at, "image", post, "image");
		}
		at.selected = sti(TouchCharacter.posted) == sti(post.slot);
		UiOn("post-" + post.slot, "");
	}
	int count = TouchLib_Count(game, "passengers");
	for (k = 0; k < count; k++)
	{
		aref passenger = TouchLib_Item(game, "passengers", k);
		at = TouchLib_Add(passengers, "p");
		at.id = passenger.character;
		at.name = passenger.label;
		at.meta = UiText("hero.rank_short") + " " + passenger.rank;
		TouchLib_Copy(at, "image", passenger, "image");
		at.shown = TouchCharacter_Listed(game, passenger.character) >= 0;
		if (sti(at.shown)) UiOn("passenger-" + passenger.character, "");
	}
	view.passengersCount = count;
}

void TouchCharacter_Help(aref ui, aref game, aref view)
{
	string table = TouchCharacter.help.table;
	aref dialog, steps;
	makearef(dialog, view.dialog);
	makearef(steps, dialog.steps);
	dialog.kind = "skill";
	if (table == "trait")
	{
		aref trait = TouchLib_Item(game, "traits", TouchLib_Find(game, "traits", "id", TouchCharacter.help.row));
		dialog.title = trait.name;
		dialog.subtitle = trait.kind;
		dialog.text = trait.text;
		return;
	}
	int k = TouchLib_Find(game, "tables." + table + ".rows", "id", TouchCharacter.help.row);
	object help;
	TouchAdpCharacter_Help(ui, table, k, &help);
	aref row = TouchLib_Item(game, "tables." + table + ".rows", k);
	dialog.title = row.name;
	dialog.text = help.text;
	if (help.base != "" && TouchLib_Count(&help, "steps") > 0)
	{
		aref line = TouchCharacter_Line(steps, UiText("hero.step_base"), help.base, "dim");
		for (int n = 0; n < TouchLib_Count(&help, "steps"); n++)
		{
			aref step = TouchLib_Item(&help, "steps", n);
			string label = "";
			if (step.kind == "item") label = step.label;
			if (step.kind == "officer") label = UiFill(UiText("hero.step_officer"), step.label);
			if (step.kind == "navy") label = TouchCharacter_FillThree(UiText("hero.step_navy"), step.a1, step.a2, step.a3);
			if (step.kind == "health") label = UiFill(UiText("hero.step_health"), UiText("hero.health_" + step.a1));
			if (label == "") label = UiText("hero.step_" + step.kind);
			string tone = "ok";
			if (sti(step.value) < 0) tone = "danger";
			TouchCharacter_Line(steps, label, TouchCharacter_Signed(sti(step.value)), tone);
		}
		int bonus = sti(row.bonus);
		string total = "";
		if (bonus < 0) total = "danger";
		if (bonus > 0) total = "ok";
		TouchCharacter_Line(steps, UiText("hero.step_result"), "" + (sti(row.base) + bonus), total);
	}
}

void TouchCharacter_Dialog(aref ui, aref game, aref view)
{
	if (CheckAttribute(&TouchCharacter, "help.table") && game.window == "" && TouchCharacter.tab == "skills")
	{
		TouchCharacter_Help(ui, game, view);
		UiOn("dialog-close", "");
		UiModal("dialog", "dialog-close");
		return;
	}
	aref dialog, list;
	makearef(dialog, view.dialog);
	aref at;
	if (game.window == "remove")
	{
		aref remove;
		makearef(remove, game.remove);
		dialog.kind = "officer";
		dialog.title = remove.label;
		dialog.subtitle = remove.role;
		TouchLib_Copy(dialog, "image", remove, "image");
		makearef(list, dialog.facts);
		TouchCharacter_Line(list, remove.skill, remove.skillValue, "");
		TouchCharacter_Line(list, UiText("hero.loyalty"), remove.loyalty, "");
		if (sti(remove.salary) > 0)
			TouchCharacter_Line(list, UiText("hero.salary"), TouchLib_Thousands(sti(remove.salary)) + " " + UiText("hero.per_month"), "");
		makearef(list, dialog.actions);
		object dismiss = {id = "officer-remove", label = UiText("hero.dismiss"), variant = "secondary",
		                  disabled = !sti(remove.can), busy = UiPending("officer-remove")};
		at = TouchLib_Add(list, "a");
		CopyAttributes(at, &dismiss);
		object skills = {id = "officer-skills", label = UiText("hero.tab_skills"), variant = "primary"};
		at = TouchLib_Add(list, "a");
		CopyAttributes(at, &skills);
		UiOn("officer-remove", "");
		UiOn("officer-skills", "");
	}
	if (game.window == "assign")
	{
		dialog.kind = "assign";
		dialog.title = game.assign.role;
		dialog.icon = game.assign.icon;
		dialog.empty = UiText("hero.no_candidates");
		makearef(list, dialog.rows);
		for (int k = 0; k < TouchLib_Count(game, "assign.rows"); k++)
		{
			aref candidate = TouchLib_Item(game, "assign.rows", k);
			at = TouchLib_Add(list, "r");
			at.id = candidate.key;
			at.name = candidate.label;
			at.meta = UiText("hero.rank_short") + " " + candidate.rank;
			if (sti(candidate.salary) > 0)
				at.meta = at.meta + " · " + TouchLib_Thousands(sti(candidate.salary)) + " " + UiText("hero.per_month");
			at.value = candidate.skill + " " + candidate.skillValue;
			TouchLib_Copy(at, "image", candidate, "image");
			at.busy = candidate.busy;
			UiOn("candidate-" + candidate.key, "");
		}
	}
	if (game.window == "message")
	{
		dialog.kind = "message";
		dialog.title = game.message.title;
		dialog.text = game.message.text;
		makearef(list, dialog.actions);
		object ok = {id = "msg-ok", label = UiText("common.close"), variant = "primary"};
		at = TouchLib_Add(list, "a");
		CopyAttributes(at, &ok);
		UiOn("msg-ok", "");
	}
	if (game.window == "" || game.window == "perk") return;
	UiOn("dialog-close", "");
	UiModal("dialog", "dialog-close");
}

// The person the HUD asked for (a party portrait, an event line), shown once the game can switch.
void TouchCharacter_Asked(aref ui, aref game)
{
	object subject;
	if (UiTake("character", &subject))
	{
		if (subject.tab == "perks") TouchCharacter.tab = "perks";
		TouchCharacter.asked = subject.character;
	}
	int asked = sti(TouchCharacter.asked);
	if (asked < 0 || !sti(game.full) || game.window != "" || sti(game.waiting)) return;
	TouchCharacter.asked = -1;
	for (int k = 0; k < TouchLib_Count(game, "people"); k++)
	{
		aref person = TouchLib_Item(game, "people", k);
		if (sti(person.character) != asked) continue;
		if (k != sti(game.shown)) TouchAdpCharacter_Person(ui, k);
		return;
	}
	UiError("character: the person " + asked + " the HUD asked for is not in the character list");
}

void TouchCharacter_Build()
{
	aref ui = GetEventData();
	if (ui.screen != "character") return;
	if (UiFirst())
	{
		DeleteAttribute(&TouchCharacter, "");
		TouchCharacter.tab = "skills";
		TouchCharacter.perk = "";
		TouchCharacter.wanted = -1;
		TouchCharacter.posted = -1;
		TouchCharacter.open = false;
		TouchCharacter.nudge = false;
		TouchCharacter.asked = -1;
	}
	DeleteAttribute(&TouchCharacter, "game");
	aref game;
	makearef(game, TouchCharacter.game);
	TouchAdpCharacter_State(ui, game);
	TouchCharacter_PerksFound(game);
	TouchCharacter_Asked(ui, game);
	if (!sti(game.full) && TouchCharacter.tab == "officers") TouchCharacter.tab = "skills";
	if (game.window != "") TouchCharacter.posted = -1;
	if (sti(TouchCharacter.wanted) == sti(game.groupShip)) TouchCharacter.wanted = -1;
	DeleteAttribute(&TouchCharacter_View, "");
	aref view;
	makearef(view, TouchCharacter_View);
	view.title = game.title;
	view.tab = TouchCharacter.tab;
	aref sections;
	makearef(sections, game.sections);
	TouchLib_SectionHead(view, &TouchCharacter_Header, "hero", sections);
	TouchCharacter_Tabs(game, view);
	UiOn("header-tabs", "select");
	UiOn("header", "tab");
	if (sti(game.full))
	{
		aref subject, people;
		makearef(subject, view.subject);
		makearef(people, game.people);
		if (CheckAttribute(game, "peopleTabs"))
		{
			aref tabs;
			makearef(tabs, game.peopleTabs);
			TouchLib_SubjectTabs(subject, tabs, sti(TouchCharacter.open));
		}
		TouchLib_Subject(subject, people, sti(game.shown), sti(TouchCharacter.open));
		TouchLib_SubjectOn(people, sti(TouchCharacter.open));
	}
	TouchCharacter_Card(game, view);
	UiOn("card", "portrait");
	for (int k = 0; k < TouchLib_Count(game, "actions"); k++)
	{
		aref action = TouchLib_Item(game, "actions", k);
		UiOn(action.id, "");
	}
	if (TouchCharacter.tab == "skills") TouchCharacter_Skills(game, view);
	if (TouchCharacter.tab == "perks") TouchCharacter_Perks(ui, game, view);
	if (TouchCharacter.tab == "officers") TouchCharacter_Officers(game, view);
	TouchCharacter_Dialog(ui, game, view);
	TouchCharacter.nudge = false;
	UiOn("header-back", "");
	UiShow(&TouchCharacter_View);
}

// A tab of the header: a perk group's is the game's group shown, pressed for it.
void TouchCharacter_Select(aref ui, aref game, string id)
{
	bool perks = id == "perks1" || id == "perks2";
	string tab = "skills";
	if (perks) tab = "perks";
	if (id == "officers") tab = "officers";
	bool ship = id == "perks2";
	bool shown = sti(game.groupShip);
	if (sti(TouchCharacter.wanted) >= 0) shown = sti(TouchCharacter.wanted);
	if (tab == TouchCharacter.tab && (!perks || ship == shown)) return;
	TouchCharacter.tab = tab;
	DeleteAttribute(&TouchCharacter, "help");
	if (game.window != "" && game.window != "message")
	{
		TouchAdpCharacter_Close(ui);
		UiHold();
		return;
	}
	if (perks && ship != sti(game.groupShip))
	{
		TouchCharacter.perk = "";
		TouchCharacter.wanted = ship;
		TouchAdpCharacter_Group(ui, ship);
		UiHold();
		return;
	}
	UiRebuild();
}

// A perk named in the panel: described here when it is in this tree, else the game shows its group.
void TouchCharacter_Jump(aref ui, aref game, string id)
{
	int k = TouchCharacter_Perk(game, id);
	if (k < 0) return;
	aref node = TouchLib_Item(game, "perks.nodes", k);
	TouchCharacter.perk = node.id;
	bool ship = sti(node.ship);
	if (!sti(node.table) && ship != sti(game.groupShip) && game.window == "" && !sti(game.learning))
	{
		TouchCharacter.wanted = ship;
		TouchAdpCharacter_Group(ui, ship);
		UiHold();
		return;
	}
	UiRebuild();
}

// The person picked is named from this frame; the game shows them a frame later.
void TouchCharacter_Show(aref ui, aref people, int person)
{
	aref subject;
	makearef(subject, TouchCharacter_View.subject);
	TouchLib_Subject(subject, people, person, false);
	UiPredict(&TouchCharacter_View);
	TouchAdpCharacter_Person(ui, person);
	UiHold();
}

void TouchCharacter_Tap()
{
	aref ui = GetEventData();
	if (ui.screen != "character") return;
	string id = GetEventData(), verb = GetEventData(), value = GetEventData();
	aref game;
	makearef(game, TouchCharacter.game);
	if (id == "header" && verb == "section")
	{
		if (!TouchLib_SectionTap(&TouchCharacter_Header, &TouchCharacter_View, "hero", value)) return;
		TouchAdpCharacter_Section(ui, value);
		UiHold();
		return;
	}
	if (id == "header-tabs") { TouchCharacter_Select(ui, game, value); return; }
	if (id == "header" && verb == "tab")
	{
		int tab = TouchLib_TapIndex(value, TouchLib_Count(&TouchCharacter_View, "tabs"), "the tab");
		aref chosen = TouchLib_Item(&TouchCharacter_View, "tabs", tab);
		TouchCharacter_Select(ui, game, chosen.id);
		return;
	}
	if (id == "header-back")
	{
		if (CheckAttribute(&TouchCharacter, "help.table")) { DeleteAttribute(&TouchCharacter, "help"); UiRebuild(); return; }
		if (game.window != "") { TouchAdpCharacter_Close(ui); UiHold(); return; }
		TouchAdpCharacter_Leave(ui);
		return;
	}
	if (sti(game.full))
	{
		aref people;
		makearef(people, game.people);
		if (id == "header-subjects-tabs")
		{
			// The game refills its list with the tab's people; the list stays open on them.
			TouchAdpCharacter_PeopleTab(ui, UiAmount(value, "the people tab"));
			UiHold();
			return;
		}
		int person = TouchLib_SubjectTap(&TouchCharacter, id, verb, sti(game.shown), people);
		if (person >= 0)
		{
			TouchCharacter_Show(ui, people, person);
			return;
		}
		if (id == "header" || TouchLib_StartsWith(id, "header-subject")) return;
	}
	if (TouchLib_StartsWith(id, "passenger-"))
	{
		int passenger = TouchCharacter_Listed(game, TouchLib_Cut(id, 10, strlen(id)));
		if (passenger < 0) return; // the person tapped is no longer listed
		TouchCharacter.tab = "skills";
		if (passenger == sti(game.shown)) UiRebuild();
		else TouchCharacter_Show(ui, people, passenger);
		return;
	}
	if (id == "card") { UiRead(game.card.name, TouchCharacter_Facts(game)); return; }
	if (id == "skills")
	{
		int colon = findSubStr(value, ":", 0);
		string group = TouchLib_Cut(value, 0, colon);
		string skill = TouchLib_Cut(value, colon + 1, strlen(value));
		string listed = "tables." + group + ".rows";
		if (group == "trait") listed = "traits";
		if (TouchLib_Find(game, listed, "id", skill) < 0) return; // the skill or trait tapped is no longer listed
		string kind = "help";
		if (group != "trait" && TouchCharacter_Spends(game, group)) kind = "skill"; // chosen for the points; described by the foot's own button
		TouchCharacter.(kind).table = group;
		TouchCharacter.(kind).row = skill;
		UiRebuild();
		return;
	}
	if (id == "skill-about")
	{
		TouchCharacter.help.table = TouchCharacter.skill.table;
		TouchCharacter.help.row = TouchCharacter.skill.row;
		UiRebuild();
		return;
	}
	if (id == "skill-points")
	{
		string table = TouchCharacter.skill.table;
		int row = TouchLib_Find(game, "tables." + table + ".rows", "id", TouchCharacter.skill.row);
		if (row < 0) return; // the skill chosen is no longer listed
		TouchAdpCharacter_Skill(ui, table, row, verb == "inc");
		UiHold();
		return;
	}
	if (id == "dialog-close" && CheckAttribute(&TouchCharacter, "help.table"))
	{
		DeleteAttribute(&TouchCharacter, "help");
		UiRebuild();
		return;
	}
	if (id == "perks")
	{
		// The description only: the game is asked nothing.
		if (TouchCharacter_Perk(game, value) < 0) return;
		TouchCharacter.perk = value;
		UiRebuild();
		return;
	}
	if (id == "perk-detail") { TouchCharacter_Jump(ui, game, value); return; }
	if (id == "perk-open-group") { TouchCharacter_Jump(ui, game, TouchCharacter.perk); return; }
	if (id == "perk-learn" && verb == "refused") { TouchCharacter.nudge = true; UiRebuild(); return; }
	if (id == "perk-learn")
	{
		if (sti(game.learning) || game.refused == TouchCharacter.perk) return;
		TouchAdpCharacter_Learn(ui, TouchCharacter.perk);
		UiHold();
		return;
	}
	if (TouchLib_StartsWith(id, "post-"))
	{
		int slot = UiAmount(TouchLib_Cut(id, 5, strlen(id)), "the post");
		TouchCharacter.posted = slot;
		TouchAdpCharacter_Post(ui, slot);
		UiHold();
		return;
	}
	if (TouchLib_StartsWith(id, "candidate-"))
	{
		int candidate = TouchLib_Find(game, "assign.rows", "key", TouchLib_Cut(id, 10, strlen(id)));
		if (candidate < 0) return; // the person tapped is no longer offered for the post
		TouchAdpCharacter_Assign(ui, candidate);
		UiHold();
		return;
	}
	if (id == "officer-remove") { TouchAdpCharacter_Dismiss(ui); UiHold(); return; }
	if (id == "officer-skills")
	{
		TouchCharacter.tab = "skills";
		TouchAdpCharacter_Close(ui);
		UiHold();
		return;
	}
	if (id == "dialog-close" || id == "msg-ok") { TouchAdpCharacter_Close(ui); UiHold(); return; }
	if (id == "game-accept" || id == "game-cancel") { TouchAdpCharacter_Act(ui, id); UiHold(); return; }
	UiError("character: no tap of " + id);
}

// SPDX-License-Identifier: GPL-3.0-only
// Alchemy: the known recipes on the left, those that can be made now first, with how many batches of each; on the right
// the shown recipe, what a batch takes beside what the hero has, how many batches to make (up to what the game counts)
// and the making, with the time the game gives it (pack screen s-alchemy).

#event_handler("UiBuild", "TouchAlchemy_Build");
#event_handler("UiTap", "TouchAlchemy_Tap");

// The adapter's state of the last build (.game), the recipe the batches were set for (.shown), the batches the player
// set (.batches, -1 not yet: one when the game can make one), how many batches of each recipe can be made (.most.<key>,
// asked of the game on opening and after a making) and that a recipe was chosen on opening (.opened).
object TouchAlchemy;
object TouchAlchemy_View;

int TouchAlchemy_Batches(aref game)
{
	int most = sti(game.batches);
	int batches = sti(TouchAlchemy.batches);
	if (batches < 0) batches = 1;
	if (batches > most) batches = most;
	return batches;
}

void TouchAlchemy_Count(aref ui, aref game)
{
	aref most;
	makearef(most, TouchAlchemy.most);
	if (GetAttributesNum(most) > 0) return;
	for (int k = 0; k < TouchLib_Count(game, "recipes"); k++)
	{
		aref recipe = TouchLib_Item(game, "recipes", k);
		string key = recipe.key;
		most.(key) = TouchAdpAlchemy_Most(ui, key);
	}
}

// Opened on a recipe that cannot be made while another can: the first of those is chosen, once; the shown
// frame stays while the game answers.
void TouchAlchemy_Open(aref ui, aref game)
{
	if (CheckAttribute(&TouchAlchemy, "opened"))
	{
		if (TouchAlchemy.opened == "asked" && UiAnswer() == "waiting") UiAwait();
		else TouchAlchemy.opened = "shown";
		return;
	}
	TouchAlchemy.opened = "shown";
	if (!CheckAttribute(game, "recipe") || sti(game.batches) > 0) return;
	for (int k = 0; k < TouchLib_Count(game, "recipes"); k++)
	{
		aref recipe = TouchLib_Item(game, "recipes", k);
		string key = recipe.key;
		if (sti(TouchAlchemy.most.(key)) == 0 || !sti(recipe.can)) continue;
		TouchAlchemy.opened = "asked";
		TouchAdpAlchemy_Choose(ui, k);
		UiHold();
		UiAwait();
		return;
	}
}

// The recipes of a group: those that can be made now, or those something is short for.
void TouchAlchemy_Recipes(aref game, aref view, string group, bool can)
{
	aref rows;
	makearef(rows, view.(group));
	for (int k = 0; k < TouchLib_Count(game, "recipes"); k++)
	{
		aref recipe = TouchLib_Item(game, "recipes", k);
		string key = recipe.key;
		int most = sti(TouchAlchemy.most.(key));
		bool some = most > 0;
		if (some != can) continue;
		string id = "recipe-" + key;
		object row = {id = id, title = recipe.label, meta = "", value = "", selected = sti(recipe.selected),
		              disabled = !sti(recipe.selected) && !sti(recipe.can)};
		if (recipe.kind != "") row.meta = UiText(recipe.kind);
		if (can) row.value = most;
		aref at = TouchLib_Add(rows, "r");
		CopyAttributes(at, &row);
		TouchLib_Copy(at, "image", recipe, "image");
		UiOn(id, "");
	}
	if (GetAttributesNum(rows) == 0) view.(group) = "";
}

// What a batch takes and what the hero has of it, what is short first; the name of the first of those, "" none.
string TouchAlchemy_Parts(aref game, aref view)
{
	aref parts;
	makearef(parts, view.parts);
	string missing = TouchAlchemy_Lines(game, parts, true);
	TouchAlchemy_Lines(game, parts, false);
	if (GetAttributesNum(parts) == 0) view.parts = "";
	return missing;
}

string TouchAlchemy_Lines(aref game, aref parts, bool short)
{
	string missing = "";
	for (int k = 0; k < TouchLib_Count(game, "parts"); k++)
	{
		aref part = TouchLib_Item(game, "parts", k);
		bool lacks = sti(part.have) < sti(part.per);
		if (lacks != short) continue;
		aref at = TouchLib_Add(parts, "p");
		at.name = part.label;
		TouchLib_Copy(at, "image", part, "image");
		at.meta = "";
		if (sti(part.catalyst)) at.meta = UiText("alchemy.catalyst");
		at.need = part.per;
		at.have = part.have;
		if (sti(part.returns))
		{
			at.meta = UiText("alchemy.returns");
			at.need = "";
			at.have = "+1";
		}
		at.short = short;
		if (short && missing == "") missing = part.label;
	}
	return missing;
}

// The tools the craft needs once: how many of them the hero has found; the tap names them.
void TouchAlchemy_Tools(aref game, aref view)
{
	view.tools = "";
	int count = TouchAlchemy_ToolCount(game, false);
	if (count == 0) return;
	view.tools.title = game.tools.title;
	view.tools.value = TouchAlchemy_ToolCount(game, true) + " / " + count;
	UiOn("tools", "");
}

int TouchAlchemy_ToolCount(aref game, bool found)
{
	int count = 0;
	for (int k = 0; k < TouchLib_Count(game, "tools"); k++)
	{
		string slot = "tools.t" + k;
		if (CheckAttribute(game, slot) && (!found || sti(game.(slot).have))) count++;
	}
	return count;
}

string TouchAlchemy_ToolNames(aref game, bool found)
{
	string names = "";
	for (int k = 0; k < TouchLib_Count(game, "tools"); k++)
	{
		string slot = "tools.t" + k;
		if (!CheckAttribute(game, slot) || sti(game.(slot).have) != found) continue;
		if (names != "") names = names + ", ";
		names = names + game.(slot).label;
	}
	return names;
}

void TouchAlchemy_ReadTools(aref game)
{
	string text = "";
	string found = TouchAlchemy_ToolNames(game, true);
	string missing = TouchAlchemy_ToolNames(game, false);
	if (found != "") text = UiFill(UiText("alchemy.tools_found"), found);
	if (missing != "")
	{
		if (text != "") text = text + TouchLib_Newline() + TouchLib_Newline();
		text = text + UiFill(UiText("alchemy.tools_missing"), missing);
	}
	UiRead(game.tools.title, text);
}

void TouchAlchemy_Build()
{
	aref ui = GetEventData();
	if (ui.screen != "alchemy") return;
	if (UiFirst()) DeleteAttribute(&TouchAlchemy, "");
	aref game;
	makearef(game, TouchAlchemy.game);
	TouchAdpAlchemy_State(ui, game);
	string shown = "";
	if (CheckAttribute(game, "recipe")) shown = game.recipe.key;
	if (!CheckAttribute(&TouchAlchemy, "shown") || TouchAlchemy.shown != shown)
	{
		TouchAlchemy.shown = shown;
		TouchAlchemy.batches = -1;
	}
	// what the making left is counted once it is done
	if (CheckAttribute(&TouchAlchemy, "working") && !sti(game.working)) DeleteAttribute(&TouchAlchemy, "most");
	DeleteAttribute(&TouchAlchemy, "working");
	if (sti(game.working)) TouchAlchemy.working = true;
	TouchAlchemy_Count(ui, game);
	int batches = TouchAlchemy_Batches(game);
	int most = sti(game.batches);
	aref view;
	makearef(view, TouchAlchemy_View);
	DeleteAttribute(view, "");
	view.title = game.title;
	if (view.title == "") view.title = UiText("alchemy.title");
	TouchAlchemy_Recipes(game, view, "ready", true);
	TouchAlchemy_Recipes(game, view, "short", false);
	TouchAlchemy_Open(ui, game);
	view.recipe = "";
	if (shown != "")
	{
		view.recipe.title = game.recipe.label;
		view.recipe.sub = "× " + game.recipe.yield + " " + UiText("alchemy.yield");
		// the button says the time of the batches set
		if (batches < 1 && TouchAdpAlchemy_Minutes(ui, 1) > 0)
			view.recipe.sub = view.recipe.sub + " · " + TouchAdpAlchemy_Minutes(ui, 1) + " " + UiText("alchemy.minutes");
		TouchLib_Copy(view, "recipe.image", game, "recipe.image");
		view.recipe.info = game.recipe.text != "";
	}
	string missing = TouchAlchemy_Parts(game, view);
	int top = most;
	if (top < 1) top = 1;
	object q = {value = batches, min = 0, max = top, label = UiText("alchemy.batches"), summary = "", all = false,
	            disabled = most == 0 || sti(game.working)};
	if (most == 0) q.summary = "-";
	q.steps.s0 = 1;
	q.steps.s1 = 10;
	aref to;
	makearef(to, view.q);
	CopyAttributes(to, &q);
	object primary = {label = UiText("alchemy.craft"), sub = "", disabled = shown == "" || batches < 1, reason = missing,
	                  busy = UiPending("primary")};
	if (missing != "") primary.reason = UiFill(UiText("alchemy.short"), missing);
	if (batches > 0 && TouchAdpAlchemy_Minutes(ui, batches) > 0)
		primary.sub = TouchAdpAlchemy_Minutes(ui, batches) + " " + UiText("alchemy.minutes");
	if (sti(game.working))
	{
		primary.busy = true;
		primary.sub = game.work;
	}
	makearef(to, view.primary);
	CopyAttributes(to, &primary);
	TouchAlchemy_Tools(game, view);
	UiOn("info", "");
	UiOn("batches", "change");
	UiOn("batches", "commit");
	UiOn("primary", "");
	UiOn("header-back", "");
	UiShow(view);
}

void TouchAlchemy_Tap()
{
	aref ui = GetEventData();
	if (ui.screen != "alchemy") return;
	string id = GetEventData(), verb = GetEventData(), value = GetEventData();
	aref game;
	makearef(game, TouchAlchemy.game);
	if (id == "header-back") { TouchAdpAlchemy_Leave(ui); return; }
	if (id == "info") { UiRead(game.recipe.label, game.recipe.text); return; }
	if (id == "tools") { TouchAlchemy_ReadTools(game); return; }
	if (id == "batches")
	{
		int batches = UiAmount(value, "the batches");
		if (batches < 0) batches = 0;
		TouchAlchemy.batches = batches;
		UiRebuild();
		return;
	}
	if (id == "primary")
	{
		// The game makes them in this tap; the next build shows what it left.
		if (!TouchAdpAlchemy_Make(ui, TouchAlchemy_Batches(game))) UiError("alchemy: the game made no batches");
		TouchAlchemy.batches = -1;
		DeleteAttribute(&TouchAlchemy, "most");
		UiRebuild();
		return;
	}
	if (!TouchLib_StartsWith(id, "recipe-")) UiError("alchemy: no tap of " + id);
	string key = TouchLib_Cut(id, 7, strlen(id));
	for (int k = 0; k < TouchLib_Count(game, "recipes"); k++)
	{
		aref recipe = TouchLib_Item(game, "recipes", k);
		if (recipe.key != key) continue;
		if (sti(recipe.selected) || !sti(recipe.can)) return;
		TouchAdpAlchemy_Choose(ui, k);
		UiHold();
		return;
	}
	UiError("alchemy: no recipe " + key);
}

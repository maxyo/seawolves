// SPDX-License-Identifier: GPL-3.0-only
// The encyclopedia: the sections on a rail, the search over the articles of the one chosen, the article on parchment,
// short first and in full on asking (pack screen s-encyclopedia).

#event_handler("UiBuild", "TouchEncyclopedia_Build");
#event_handler("UiTap", "TouchEncyclopedia_Tap");

object TouchEncyclopedia;      // .game: the adapter's state of the last build
object TouchEncyclopedia_View;

void TouchEncyclopedia_Lists(aref game, aref view)
{
	aref sections, articles, at, from;
	makearef(sections, view.sections);
	for (int k = 0; k < TouchLib_Count(game, "sections"); k++)
	{
		from = TouchLib_Item(game, "sections", k);
		at = TouchLib_Add(sections, "s");
		at.id = "section-" + k;
		at.label = from.label;
		at.selected = from.selected;
		TouchLib_Copy(at, "image", from, "image");
		if (CheckAttribute(at, "image")) at.image.kind = "plain"; // the game's sign, not a thing in a slot
		UiOn("section-" + k, "");
	}
	makearef(articles, view.articles);
	for (k = 0; k < TouchLib_Count(game, "articles"); k++)
	{
		from = TouchLib_Item(game, "articles", k);
		at = TouchLib_Add(articles, "r");
		at.id = k;
		at.selected = from.selected;
		at.cells.c0.text = from.label;
		at.cells.c0.lines = 2;
	}
	if (k > 0) UiOn("articles", "row");
}

void TouchEncyclopedia_Build()
{
	aref ui = GetEventData();
	if (ui.screen != "encyclopedia") return;
	DeleteAttribute(&TouchEncyclopedia, "");
	aref game;
	makearef(game, TouchEncyclopedia.game);
	TouchAdpEncyclopedia_State(ui, game);
	DeleteAttribute(&TouchEncyclopedia_View, "");
	aref view;
	makearef(view, TouchEncyclopedia_View);
	view.title = game.title;
	view.query = game.query;
	view.hint = UiText("encyclopedia.search");
	view.found = "";
	if (game.query != "") view.found = game.heading;
	TouchEncyclopedia_Lists(game, view);
	TouchLib_Copy(view, "article", game, "article");
	if (CheckAttribute(view, "article.image")) view.article.image.kind = "plain";
	view.article.more = "";
	if (CheckAttribute(game, "more"))
	{
		view.article.more = game.more.label;
		UiOn("more", "");
	}
	UiOn("search", "focus");
	if (game.query != "") UiOn("search-clear", "");
	UiOn("header-back", "");
	UiShow(&TouchEncyclopedia_View);
}

void TouchEncyclopedia_Tap()
{
	aref ui = GetEventData();
	if (ui.screen != "encyclopedia") return;
	string id = GetEventData(), verb = GetEventData(), value = GetEventData();
	aref game;
	makearef(game, TouchEncyclopedia.game);
	int k;
	if (id == "search") { TouchAdpEncyclopedia_Search(ui, UiText("encyclopedia.search")); return; }
	if (id == "header-back") { TouchAdpEncyclopedia_Leave(ui); UiHold(); return; }
	if (id == "search-clear") { TouchAdpEncyclopedia_Clear(ui); UiHold(); return; }
	if (id == "more") { TouchAdpEncyclopedia_More(ui); UiHold(); return; }
	if (TouchLib_StartsWith(id, "section-"))
	{
		k = TouchLib_TapIndex(TouchLib_Cut(id, 8, strlen(id)), TouchLib_Count(game, "sections"), "a section");
		if (sti(TouchLib_Item(game, "sections", k).selected)) return;
		TouchAdpEncyclopedia_Section(ui, k);
		UiHold();
		return;
	}
	if (id == "articles")
	{
		k = TouchLib_TapIndex(value, TouchLib_Count(game, "articles"), "an article");
		if (sti(TouchLib_Item(game, "articles", k).selected)) return;
		TouchAdpEncyclopedia_Article(ui, k);
		UiHold();
		return;
	}
	UiError("encyclopedia: no tap of " + id);
}

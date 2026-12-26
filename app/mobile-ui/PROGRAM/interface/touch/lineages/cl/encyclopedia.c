// SPDX-License-Identifier: GPL-3.0-only
// The encyclopedia of Caribbean Legend (interface encyclopedia): picture tabs CATEGORY_TAB_<n> with an icon and a
// caption beside, the table of articles, the article's text with its heads marked by the engine's text node. Implements
// contracts/encyclopedia.c.

void TouchClEncyclopedia_Sections(aref model, aref out)
{
	for (int n = 1; CheckAttribute(model, "CATEGORY_TAB_" + n); n++)
	{
		string tab = "CATEGORY_TAB_" + n;
		aref at = TouchLib_Add(out, "s");
		at.label = TouchLegLib_Label(model, tab + "_STR");
		at.selected = TouchLegLib_TabShown(model, tab);
		aref image;
		makearef(image, at.image);
		if (!TouchLegLib_NodeImage(model, tab + "_ICON", image)) DeleteAttribute(at, "image");
	}
}

void TouchAdpEncyclopedia_State(aref ui, aref out)
{
	aref model = TouchLegLib_Model(ui);
	DeleteAttribute(out, "");
	out.title = TouchLegLib_Label(model, "ENC_TITLE");
	out.query = model.SEARCH_INPUT.value;
	out.heading = TouchLegLib_Label(model, "ARTICLES_LABEL");
	aref sections, articles, image, parts;
	makearef(sections, out.sections);
	TouchClEncyclopedia_Sections(model, sections);
	makearef(articles, out.articles);
	TouchLegLib_Choices(model, "ARTICLES_TABLE", articles);
	out.article.title = TouchLegLib_Label(model, "ARTICLE_TITLE");
	out.article.tags = TouchLegLib_Label(model, "ARTICLE_TAGS");
	makearef(image, out.article.image);
	if (!TouchLegLib_NodeImage(model, "ARTICLE_IMAGE", image)) DeleteAttribute(out, "article.image");
	makearef(parts, out.article.parts);
	TouchLegLib_Parts(model, "ARTICLE_TEXT", parts);
	TouchLegLib_ButtonAs(model, "PAGE_TOGGLE", out, "more");
}

void TouchAdpEncyclopedia_Section(aref ui, int section)
{
	UiSend("CATEGORY_TAB_" + (section + 1), "press", "");
}

void TouchAdpEncyclopedia_Article(aref ui, int article)
{
	TouchLegLib_Choose(TouchLegLib_Model(ui), "ARTICLES_TABLE", article);
}

void TouchAdpEncyclopedia_Search(aref ui, string title)
{
	UiEditText("SEARCH_INPUT", title);
}

void TouchAdpEncyclopedia_Clear(aref ui)
{
	UiSend("CLEAR_BUTTON", "press", "");
}

void TouchAdpEncyclopedia_More(aref ui)
{
	UiSend("PAGE_TOGGLE", "press", "");
}

void TouchAdpEncyclopedia_Leave(aref ui)
{
	UiBack(TouchLegLib_Exit(TouchLegLib_Model(ui), "BACK_BUTTON"));
}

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

// The text's paragraphs: an empty line parts them; a head is a line of its own, by the numbers of the node's `heads`.
void TouchClEncyclopedia_Parts(aref model, aref out)
{
	string text = TouchLegLib_Text(model, "ARTICLE_TEXT");
	object heads;
	if (CheckAttribute(model, "ARTICLE_TEXT.context.heads"))
		TouchLib_Numbers(model.ARTICLE_TEXT.context.heads, &heads);
	string line = TouchLib_Newline();
	string part = "";
	int from = 0;
	int next = 0; // the head awaited
	for (int n = 0; from <= strlen(text); n++)
	{
		int end = findSubStr(text, line, from);
		if (end < 0) end = strlen(text);
		string words = TouchLib_Trim(TouchLib_Cut(text, from, end));
		from = end + 1;
		string at = "n" + next;
		bool head = false;
		if (CheckAttribute(&heads, at)) head = sti(heads.(at)) == n;
		if (words == "" || head)
		{
			TouchClEncyclopedia_Part(part, false, out);
			part = "";
		}
		if (head) { TouchClEncyclopedia_Part(words, true, out); next++; continue; }
		if (part != "") part = part + line;
		part = part + words;
	}
	TouchClEncyclopedia_Part(part, false, out);
}

void TouchClEncyclopedia_Part(string text, bool head, aref out)
{
	if (text == "") return;
	aref at = TouchLib_Add(out, "p");
	at.text = text;
	at.head = head;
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
	TouchClEncyclopedia_Parts(model, parts);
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

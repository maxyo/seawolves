// SPDX-License-Identifier: GPL-3.0-only
// Text helpers of the touch interface's screens: figures of the game's captions and numbers as the screens write
// them. Strings are bytes here; what these look for is ASCII.

// A line break, and the bytes that end a line: the language's strings have no escapes.
string TouchLib_Newline()
{
	return "
";
}

string TouchLib_LineEnds()
{
	return "

 ";
}

// The bytes [from, to) of `text`, "" for an empty range (strcut takes none).
string TouchLib_Cut(string text, int from, int to)
{
	if (to <= from) return "";
	return strcut(text, from, to - 1);
}

// The parts of `text` between its commas ("0,0,2048,2048"): out.n0, n1, ...
void TouchLib_Numbers(string text, aref out)
{
	int from = 0;
	for (int k = 0; from <= strlen(text); k++)
	{
		int comma = findSubStr(text, ",", from);
		if (comma < 0) comma = strlen(text);
		string at = "n" + k;
		out.(at) = TouchLib_Cut(text, from, comma);
		from = comma + 1;
	}
}

bool TouchLib_StartsWith(string text, string start)
{
	int size = strlen(start);
	if (size > strlen(text)) return false;
	return TouchLib_Cut(text, 0, size) == start;
}

bool TouchLib_Digit(string text, int at)
{
	return findSubStr("0123456789", strcut(text, at, at), 0) >= 0;
}

// The first position at or after `from` of a byte that is (`digit`) or is not a digit, -1 for none.
int TouchLib_FindDigit(string text, int from, bool digit)
{
	for (int i = from; i < strlen(text); i++)
	{
		if (TouchLib_Digit(text, i) == digit) return i;
	}
	return -1;
}

// The figure in a text, "1 240 pesos" -> "1 240": from its first digit to its last; the whole text without one.
string TouchLib_FigureOf(string text)
{
	int from = TouchLib_FindDigit(text, 0, true);
	if (from < 0) return text;
	int to = strlen(text);
	while (!TouchLib_Digit(text, to - 1)) to--;
	return TouchLib_Cut(text, from, to);
}

// A sum of money without the one word its text ends with, "Upkeep: 1 240 pesos" -> "Upkeep: 1 240"; a text that says
// more after its figure ("1 240 pesos a month") as it is.
string TouchLib_Sum(string text)
{
	int to = strlen(text);
	while (to > 0 && !TouchLib_Digit(text, to - 1)) to--;
	if (to == 0 || findSubStr(TouchLib_Trim(TouchLib_Cut(text, to, strlen(text))), " ", 0) >= 0) return text;
	return TouchLib_Cut(text, 0, to);
}

// The thousands separator: a thin no-break space, as the templates' num writes it.
string TouchLib_Thin()
{
	return " ";
}

// "1500" -> "1 500": the digits of a whole number grouped by thousands.
string TouchLib_Group(string digits)
{
	string out = "";
	int size = strlen(digits);
	for (int i = 0; i < size; i++)
	{
		if (i > 0 && (size - i) % 3 == 0) out += TouchLib_Thin();
		out += strcut(digits, i, i);
	}
	return out;
}

// 1500 -> "1 500".
string TouchLib_Thousands(int value)
{
	if (value < 0) return "-" + TouchLib_Group("" + abs(value));
	return TouchLib_Group("" + value);
}

// The length in bytes of the space at `at` (plain, no-break, narrow no-break: the games write their thousands with any),
// 0 for none.
int TouchLib_Gap(string text, int at)
{
	string gaps[3] = {" ", " ", " "};
	for (int n, string gap: gaps)
	{
		int size = strlen(gap);
		if (at + size <= strlen(text) && TouchLib_Cut(text, at, at + size) == gap) return size;
	}
	return 0;
}

// The same for the space that ends at `end`.
int TouchLib_GapBefore(string text, int end)
{
	for (int size = 1; size <= 3 && size <= end; size++)
		if (TouchLib_Gap(text, end - size) == size) return size;
	return 0;
}

// Where the group of thousands at `at` ends, a gap (of one space or two) and exactly three digits ("1" then " 579"), -1 for none.
int TouchLib_GroupEnd(string text, int at)
{
	int gap = TouchLib_Gap(text, at);
	int from = at + gap;
	int next = TouchLib_Gap(text, from);
	if (gap > 0) from += next; // a game may write two narrow spaces between the groups of a sum
	int size = strlen(text);
	if (gap == 0 || from + 3 > size) return -1;
	if (!TouchLib_Digit(text, from) || !TouchLib_Digit(text, from + 1) || !TouchLib_Digit(text, from + 2)) return -1;
	if (from + 3 < size && TouchLib_Digit(text, from + 3)) return -1;
	return from + 3;
}

// The quantities of a game text grouped by thousands, whatever way the game wrote them: "2553 / 1579" -> "2 553 / 1 579",
// "23 824" in our space: every whole number of four digits or more, but not the tail of a decimal. For a text of
// figures: a year or a date written in it is a number too.
string TouchLib_Grouped(string text)
{
	string out = "";
	int size = strlen(text);
	int i = 0;
	while (i < size)
	{
		if (!TouchLib_Digit(text, i))
		{
			out += strcut(text, i, i);
			i++;
			continue;
		}
		int end = i;
		while (end < size && TouchLib_Digit(text, end)) end++;
		string digits = TouchLib_Cut(text, i, end);
		int next = TouchLib_GroupEnd(text, end);
		while (next >= 0)
		{
			digits += TouchLib_Cut(text, next - 3, next);
			end = next;
			next = TouchLib_GroupEnd(text, end);
		}
		bool tail = i > 1 && findSubStr(".,", strcut(text, i - 1, i - 1), 0) >= 0 && TouchLib_Digit(text, i - 2);
		if (tail) out += TouchLib_Cut(text, i, end);
		else out += TouchLib_Group(digits);
		i = end;
	}
	return out;
}

// A quantity of a game text as the screens write it: grouped by thousands, the decimal mark of the language, a dash
// for the game's "-" of a value it has none of.
string TouchLib_Quantity(string text)
{
	if (TouchLib_Trim(text) == "-") return "—";
	return UiDecimal(TouchLib_Grouped(text));
}

// The guns as the game writes them here: "6 фунт / 12", the calibre, then the count. Another "a / b" (a calibre against its
// largest, a count against its room) is not this.
bool TouchLib_IsGuns(string text)
{
	int slash = findSubStr(text, "/", 0);
	if (slash < 0) return false;
	string count = TouchLib_Trim(TouchLib_Cut(text, slash + 1, strlen(text)));
	return count != "" && count == "" + sti(count);
}

// Such guns with the count first, "12 × 6 фунт"; any other text as it is.
string TouchLib_Guns(string text)
{
	if (!TouchLib_IsGuns(text)) return text;
	int slash = findSubStr(text, "/", 0);
	return TouchLib_FillTwo(UiText("common.guns"), TouchLib_Trim(TouchLib_Cut(text, slash + 1, strlen(text))),
	                        TouchLib_Trim(TouchLib_Cut(text, 0, slash)));
}

// What the ship takes, "до 12 × 6 фунт": the count of the guns ("" not known) of the biggest calibre.
string TouchLib_GunsUpTo(string caliber, string count)
{
	if (count == "") return UiFill(UiText("common.caliber_up_to"), caliber);
	return TouchLib_FillTwo(UiText("common.guns_up_to"), count, caliber);
}

// The game's limit of the guns, "6 фунт / 12" (the biggest calibre, the count of ports), as the screens write it.
string TouchLib_GunsLimit(string text)
{
	int slash = findSubStr(text, "/", 0);
	return TouchLib_GunsUpTo(TouchLib_Trim(TouchLib_Cut(text, 0, slash)), TouchLib_Trim(TouchLib_Cut(text, slash + 1, strlen(text))));
}

// A crew as the game writes it for a ship, "40 : 9 / 40" (aboard : the least / the most) as out.{men, least, most}; false
// for another text.
bool TouchLib_CrewFigure(string text, aref out)
{
	int colon = findSubStr(text, ":", 0);
	int slash = findSubStr(text, "/", 0);
	if (colon < 0 || slash < colon) return false;
	out.men = TouchLib_Trim(TouchLib_Cut(text, 0, colon));
	out.least = TouchLib_Trim(TouchLib_Cut(text, colon + 1, slash));
	out.most = TouchLib_Trim(TouchLib_Cut(text, slash + 1, strlen(text)));
	return true;
}

// "now / most" of the game as out.now and out.rest (" из most"); a text without a slash is all `now`, its rest "".
void TouchLib_OfMost(string text, aref out)
{
	out.now = text;
	out.rest = "";
	int slash = findSubStr(text, "/", 0);
	if (slash < 0) return;
	out.now = TouchLib_Bare(TouchLib_Cut(text, 0, slash));
	out.rest = " " + UiText("common.of") + " " + TouchLib_Bare(TouchLib_Cut(text, slash + 1, strlen(text)));
}

// A part of a game's figure without the spaces around it, plain or no-break, as the game writes them round its slash.
string TouchLib_Bare(string text)
{
	int from = 0, end = strlen(text);
	while (from < end && TouchLib_Gap(text, from) > 0) from += TouchLib_Gap(text, from);
	while (end > from && TouchLib_GapBefore(text, end) > 0) end -= TouchLib_GapBefore(text, end);
	return TouchLib_Cut(text, from, end);
}

// The separator of a line of items: a no-break space, the dot and a space, so that no line begins with the dot.
string TouchLib_Bullet()
{
	return " · ";
}

// A factor the game writes with a latin x, "x1.5", as "×1.5"; any other text as it is.
string TouchLib_Multiplier(string text)
{
	if (strlen(text) > 1 && strcut(text, 0, 0) == "x" && TouchLib_Digit(text, 1)) return "×" + TouchLib_Cut(text, 1, strlen(text));
	return text;
}

// 64 -> "64%": the percent as the language writes it.
string TouchLib_Percent(int value)
{
	return UiFill(UiText("common.percent"), "" + value);
}

// A caption with a figure, "Трюм:\n189 / 199" or "Дедвейт: 189 / 700": out.label (without its colon) and out.value
// (on one line), or the figure alone, "189 / 199" or "<1 / 40", its label ""; false for a text without a separated
// value ("Магазин").
bool TouchLib_Figure(string text, aref out)
{
	if (text != "" && (TouchLib_Digit(text, 0) || strcut(text, 0, 0) == "<"))
	{
		out.label = "";
		out.value = UiOneLine(text);
		return true;
	}
	int line = findSubStr(text, TouchLib_Newline(), 0);
	if (line < 0)
	{
		line = findSubStr(text, ":", 0);
		if (line < 0 || TouchLib_FindDigit(text, line, true) < 0) return false;
	}
	int end = line;
	while (end > 0 && findSubStr(": ", strcut(text, end - 1, end - 1), 0) >= 0) end--;
	out.label = TouchLib_Cut(text, 0, end);
	int value = line + 1;
	while (value < strlen(text) && strcut(text, value, value) == " ") value++;
	out.value = UiOneLine(TouchLib_Cut(text, value, strlen(text)));
	return true;
}

// The text without the spaces and line ends around it.
string TouchLib_Trim(string text)
{
	int begin = 0;
	int end = strlen(text);
	while (begin < end && findSubStr(TouchLib_LineEnds(), strcut(text, begin, begin), 0) >= 0) begin++;
	while (end > begin && findSubStr(TouchLib_LineEnds(), strcut(text, end - 1, end - 1), 0) >= 0) end--;
	return TouchLib_Cut(text, begin, end);
}

// `text` without the runs of `mark` that start and end its lines (the dots a game ends a heading with).
string TouchLib_Unpad(string text, string mark)
{
	string newline = TouchLib_Newline();
	string out = "";
	int from = 0;
	while (from <= strlen(text))
	{
		int end = findSubStr(text, newline, from);
		if (end < 0) end = strlen(text);
		int begin = from;
		int last = end;
		while (begin < last && strcut(text, begin, begin) == mark) begin++;
		while (last > begin && strcut(text, last - 1, last - 1) == mark) last--;
		if (from > 0) out += newline;
		out += TouchLib_Cut(text, begin, last);
		from = end + 1;
	}
	return out;
}

// What a caption says after its colon, "Мораль: Хорошая" -> "Хорошая"; the whole text without one.
string TouchLib_AfterColon(string text)
{
	int colon = findSubStr(text, ":", 0);
	if (colon < 0) return TouchLib_Trim(text);
	return TouchLib_Trim(TouchLib_Cut(text, colon + 1, strlen(text)));
}

bool TouchLib_EndsWith(string text, string end)
{
	int size = strlen(end);
	if (size > strlen(text)) return false;
	return TouchLib_Cut(text, strlen(text) - size, strlen(text)) == end;
}

// A string of two places, {1} and {2}: UiFill fills the first.
string TouchLib_FillTwo(string text, string first, string second)
{
	int at = findSubStr(text, "{2}", 0);
	if (at >= 0) text = TouchLib_Cut(text, 0, at) + second + TouchLib_Cut(text, at + 3, strlen(text));
	return UiFill(text, first);
}

// "2 окт. 1654"; "" for a month that is none.
string TouchLib_Day(int day, int month, int year)
{
	if (month < 1 || month > 12) return "";
	return "" + day + " " + UiText("common.month_" + month) + " " + year;
}

// "3 кубика": a count with the word of `stem` (stem_one, stem_few, stem_many) in the form the language takes for it;
// the language's rule is its text plural.form ("slavic": 1, 2-4, the rest, the teens many; else 1 and the rest).
string TouchLib_Counted(int n, string stem)
{
	string form = "_many";
	if (UiText("plural.form") == "slavic")
	{
		int tens = n % 100;
		int units = n % 10;
		if (tens < 11 || tens > 14)
		{
			if (units == 1) form = "_one";
			if (units >= 2 && units <= 4) form = "_few";
		}
	}
	else
	{
		if (n == 1) form = "_one";
	}
	return "" + n + " " + UiText(stem + form);
}

// Where the last number of a figure stands ("610 / 610": 610, "14.59", "40 : 9 / 40": 40) as out.{from, to}; false
// without one.
bool TouchLib_LastNumber(string text, aref out)
{
	int end = strlen(text);
	while (end > 0 && !TouchLib_Digit(text, end - 1)) end--;
	if (end == 0) return false;
	int begin = end - 1;
	while (begin > 0 && (TouchLib_Digit(text, begin - 1) || strcut(text, begin - 1, begin - 1) == ".")) begin--;
	out.from = begin;
	out.to = end;
	return true;
}

// The last number of a figure, -1 without one.
float TouchLib_Last(string text)
{
	object at;
	if (!TouchLib_LastNumber(text, &at)) return -1.0;
	return UiNumber(TouchLib_Cut(text, sti(at.from), sti(at.to)), "a figure");
}

// How many digits the last number of a figure has after its point.
int TouchLib_LastDigits(string text)
{
	object at;
	if (!TouchLib_LastNumber(text, &at)) return 0;
	string number = TouchLib_Cut(text, sti(at.from), sti(at.to));
	int point = findSubStr(number, ".", 0);
	if (point < 0) return 0;
	return strlen(number) - point - 1;
}

// How far the last number of `text` is from that of `other`, "+3", "−2,3" ("" where they are equal or one has none).
string TouchLib_Difference(string text, string other)
{
	float now = TouchLib_Last(text);
	float was = TouchLib_Last(other);
	if (now < 0.0 || was < 0.0 || now == was) return "";
	string shown;
	int digits = TouchLib_LastDigits(text);
	if (TouchLib_LastDigits(other) > digits) digits = TouchLib_LastDigits(other);
	if (digits == 0) shown = Sprintf("%.0f", abs(now - was));
	else if (digits == 1) shown = Sprintf("%.1f", abs(now - was));
	else shown = Sprintf("%.2f", abs(now - was));
	if (digits > 0)
	{
		while (TouchLib_EndsWith(shown, "0")) shown = TouchLib_Cut(shown, 0, strlen(shown) - 1);
		if (TouchLib_EndsWith(shown, ".")) shown = TouchLib_Cut(shown, 0, strlen(shown) - 1);
	}
	if (now > was) return "+" + TouchLib_Quantity(shown);
	return "−" + TouchLib_Quantity(shown);
}

// A location in one line: the games write a place in a town or an island as "Town - place", beside a "·" it is
// "Town, place".
string TouchLib_Place(string text)
{
	int at = findSubStr(text, " - ", 0);
	if (at < 1) return text;
	return TouchLib_Cut(text, 0, at) + ", " + TouchLib_Cut(text, at + 3, strlen(text));
}

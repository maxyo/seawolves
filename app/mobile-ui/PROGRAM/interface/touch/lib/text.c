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

// 1500 -> "1 500".
string TouchLib_Thousands(int value)
{
	string digits = "" + abs(value);
	string out = "";
	int size = strlen(digits);
	for (int i = 0; i < size; i++)
	{
		if (i > 0 && (size - i) % 3 == 0) out += " ";
		out += strcut(digits, i, i);
	}
	if (value < 0) return "-" + out;
	return out;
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

// `text` without the runs of `mark` that start and end its lines: a game's padding of its paragraphs and buttons (Caribbean
// Legend's "~~~~"), which its own font draws as nothing.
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
	if (now > was) return "+" + UiDecimal(shown);
	return "−" + UiDecimal(shown);
}

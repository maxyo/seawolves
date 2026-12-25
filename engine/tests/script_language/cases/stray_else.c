// if (x); { ... } else ...: the block always runs, and the else tests what the last statement of it that computes a
// value left. The games' scripts have such a semicolon, and their dialogues show what comes of it.
object gLink;

int Seven()
{
	return 7;
}

void Compare(int n)
{
	if (n > 5) gLink.seen = "yes";
}

string AfterText(bool condition, string text)
{
	string log = "";
	if (condition);
	{
		gLink.go = text;
	}
	else
	{
		log = "else";
	}
	return log;
}

int test_text_of_an_attribute()
{
	return AfterText(true, "exit") == "else" && AfterText(false, "exit") == "else" && AfterText(false, "1") == "";
}

int test_condition_itself()
{
	string log = "";
	int n = 3;
	if (n > 2); { n = 1; } else log = log + "a";
	if (n > 2); { n = 1; } else log = log + "b";
	return log == "b";
}

int test_after_a_call()
{
	string log = "";
	int n = 0;
	if (n > 2); { n = Seven(); } else log = log + "a";
	if (n > 2); { Compare(3); } else log = log + "b";
	if (n > 20); { Compare(9); } else log = log + "c";
	return log == "b";
}

int test_converted_value()
{
	string log = "";
	float f = 0.0;
	int n = 0;
	if (n > 2); { f = 7; } else log = log + "a";
	if (n < 2); { f = 0; } else log = log + "b";
	return log == "b";
}

int test_after_a_loop()
{
	string log = "";
	int n = 0;
	while (n < 3) { n++; } else log = log + "a";
	return log == "a";
}

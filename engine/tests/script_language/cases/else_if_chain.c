// if / else if / else: one branch runs, whatever the statements before it left behind
string Pick(int n, bool nested)
{
	string log = "";
	int last = -1;
	if (n == 1)
	{
		if (nested) { if (last >= 0) log = log + "x"; }
		last = n;
		log = log + "a";
	}
	else if (n == 2 && last < 0) log = log + "b";
	else log = log + "c";
	return log;
}

int test_one_branch_runs()
{
	return Pick(1, true) == "a" && Pick(1, false) == "a" && Pick(2, true) == "b" && Pick(3, false) == "c";
}

int test_longer_chain()
{
	string log = "";
	for (int n = 0; n < 5; n++)
	{
		if (n == 0) { int zero = 0; if (zero > 0) log = log + "x"; log = log + "0"; }
		else if (n == 1) { int one = 0; while (one < 0) one++; log = log + "1"; }
		else if (n == 2) { bool no = false; if (no) log = log + "x"; log = log + "2"; }
		else if (n == 3) log = log + "3";
		else log = log + "4";
	}
	return log == "01234";
}

int test_conditions_of_every_type()
{
	string log = "";
	float zero = 0.0;
	float half = 0.5;
	string text = "a";
	if (text == "a") { if (text == "b") log = log + "x"; log = log + "s"; } else if (half > 0.0) log = log + "y"; else log = log + "z";
	if (half > zero) { if (half < zero) log = log + "x"; log = log + "f"; } else if (half > 0.0) log = log + "y"; else log = log + "z";
	return log == "sf";
}

int test_without_braces()
{
	string log = "";
	for (int n = 0; n < 3; n++)
		if (n == 0) log = log + "a";
		else if (n == 1) log = log + "b";
		else log = log + "c";
	return log == "abc";
}

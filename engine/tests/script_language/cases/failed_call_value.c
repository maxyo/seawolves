// a function that a runtime error ended still leaves its type's zero: the caller goes on with its own variables
int gCount;
int gLog;

int Bad()
{
	string name = "NoSuchFunctionAtAll";
	call name();
	return 1;
}

string BadText()
{
	string name = "NoSuchFunctionAtAll";
	call name();
	return "text";
}

// no arguments, no variables: nothing of the caller's lies on the stack
int ReturnsBad()
{
	return Bad();
}

int ChoosesBad()
{
	return Bad() ? 2 : 3;
}

void TestsBad()
{
	if (Bad()) gLog = 1;
	while (Bad()) gLog = 2;
	for (gCount = 0; Bad(); gCount++) gLog = 3;
	if (gCount == 0 && Bad()) gLog = 4;
	gLog = gLog + 10;
}

// expect-runtime-error: function 'NoSuchFunctionAtAll' not found
int fail_return_of_a_failed_call()
{
	return !(ReturnsBad() == 0 && ChoosesBad() == 3);
}

// expect-runtime-error: function 'NoSuchFunctionAtAll' not found
int fail_conditions_of_a_failed_call()
{
	gLog = 0;
	TestsBad();
	return !(gLog == 10);
}

// expect-runtime-error: function 'NoSuchFunctionAtAll' not found
int fail_keeps_the_variables()
{
	int held = 7;
	object g;
	g.a.x = "3";
	aref a;
	makearef(a, g.a);
	Bad();
	string text = BadText() + "!";
	return !(held == 7 && a.x == "3" && text == "!");
}

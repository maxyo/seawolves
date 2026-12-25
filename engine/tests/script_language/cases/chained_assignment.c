// a = b = x: the first variable takes the value, the second one keeps its own, as the games' engines have it
int LeaveOnTheStack(int n)
{
	int a = n;
	int b = n;
	return a + b;
}

int test_first_variable_takes_the_value()
{
	int a = 5;
	int b = 7;
	a = b = 8;
	return a == 8 && b == 7;
}

int test_uninitialised_locals()
{
	LeaveOnTheStack(31);
	int a, b;
	a = b = 0;
	return a == 0;
}

int gFirst;
float gSecond = 0.5;

int test_global_variables()
{
	gFirst = gSecond = 3;
	return gFirst == 3 && gSecond == 0.5;
}

int test_three_in_a_chain()
{
	string a = "a";
	string b = "b";
	string c = "c";
	a = b = c = "x";
	return a == "x" && b == "b" && c == "c";
}

int test_value_of_an_expression()
{
	int a = 1;
	int b = 2;
	int c = 3;
	a = b = c + b;
	return a == 5 && b == 2;
}

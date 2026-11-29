// profile: Caribbean Legend
// A text variable followed by '(' calls the function the text names, as a statement and in an expression
int calltext_total = 0;
int CallThroughTextAdd(int n)
{
	calltext_total = calltext_total + n;
	return calltext_total;
}

int test_text_variable_is_called()
{
	string name = "CallThroughTextAdd";
	name(2);
	int result = name(5);
	return calltext_total == 7 && result == 7;
}

// expect-runtime-error: function 'CallThroughTextMissing' not found
int fail_text_names_no_function()
{
	string name = "CallThroughTextMissing";
	name();
	return 0;
}

// The narrow model (To Each His Own) calls nothing for a text variable followed by '(' (the compiler warns), as the
// original engine did; the bracket's content still runs
int calltext_total = 0;
int CallThroughTextAdd(int n)
{
	calltext_total = calltext_total + n;
	return calltext_total;
}

int test_text_variable_is_not_called()
{
	string name = "CallThroughTextAdd";
	name(CallThroughTextAdd(2));
	return calltext_total == 2;
}

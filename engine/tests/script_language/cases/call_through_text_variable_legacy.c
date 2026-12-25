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

// `call name()` with a global variable, in a function with locals of its own
string calledGlobal;
int calledTimes;
void CalledThroughGlobal() { calledTimes = calledTimes + 1; }
int test_global_text_variable_in_a_call_statement()
{
	string local = "CallThroughTextMissing";
	calledTimes = 0;
	calledGlobal = "CalledThroughGlobal";
	call calledGlobal();
	return calledTimes == 1 && local == "CallThroughTextMissing";
}

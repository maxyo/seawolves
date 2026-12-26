// profile: Caribbean Legend
// A function no loaded segment declares yet is looked up by its name when the call runs: a window whose shared file
// calls a function of a file only other windows include opens all the same
int undeclaredcall_seen;
void UndeclaredCallHint()
{
	undeclaredcall_seen = UndeclaredCallNowhere(1);
}

object undeclaredcall_filled;
int test_function_of_a_later_segment()
{
	if (!LoadSegment("undeclared_call_part.h")) return 0;
	int got = 1 + UndeclaredCallLoaded(3) * 2;
	UndeclaredCallLoadedFill(&undeclaredcall_filled);
	string text = "a " + UndeclaredCallLoadedText() + "!";
	UnloadSegment("undeclared_call_part.h");
	return got == 9 && undeclaredcall_filled.kind == "export" && text == "a word!";
}

// a statement drops the function's result: more calls than the stack holds leave it as it was
int test_statement_results_are_dropped()
{
	if (!LoadSegment("undeclared_call_part.h")) return 0;
	int local = 100;
	for (int i = 0; i < 70000; i++) UndeclaredCallLoaded(i);
	UnloadSegment("undeclared_call_part.h");
	return local == 100;
}

// expect-runtime-error: call: function 'UndeclaredCallNowhere' not found
int fail_still_undeclared_when_called()
{
	UndeclaredCallHint();
	return 0;
}

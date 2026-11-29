// "Name"(args) calls the function of that name, looked up when the call runs
int callbyname_count = 0;
object callbyname_filled;
void CallByNameStep(int n) { callbyname_count = callbyname_count + n; }
int CallByNameTwice(int n) { return n * 2; }

int test_statement_and_expression()
{
	"CallByNameStep"(3);
	int doubled = "CallByNameTwice"(4);
	return callbyname_count == 3 && doubled == 8;
}

// a statement drops the function's result: more calls than the stack holds leave it as it was
int test_statement_results_are_dropped()
{
	int i;
	int local = 100;
	for (i = 0; i < 70000; i++) "CallByNameTwice"(i);
	return local == 100;
}

// the function lives in a segment loaded after this one compiled
int test_function_of_a_later_segment()
{
	if (!LoadSegment("call_by_name_part.h")) return 0;
	int got = "CallByNameLoaded"();
	"CallByNameLoadedFill"(&callbyname_filled);
	UnloadSegment("call_by_name_part.h");
	return got == 7 && callbyname_filled.kind == "export";
}

// expect-runtime-error: call: function 'CallByNameMissing' not found
int fail_missing_function()
{
	"CallByNameMissing"();
	return 0;
}


// "Name"(args) calls the function of that name, looked up when the call runs
int callbyname_count = 0;
void CallByNameStep(int n) { callbyname_count = callbyname_count + n; }
int CallByNameTwice(int n) { return n * 2; }

int test_statement_and_expression()
{
	"CallByNameStep"(3);
	int doubled = "CallByNameTwice"(4);
	return callbyname_count == 3 && doubled == 8;
}

// the function lives in a segment loaded after this one compiled
int test_function_of_a_later_segment()
{
	if (!LoadSegment("call_by_name_part.h")) return 0;
	int got = "CallByNameLoaded"();
	UnloadSegment("call_by_name_part.h");
	return got == 7;
}

// expect-runtime-error: call: function 'CallByNameMissing' not found
int fail_missing_function()
{
	"CallByNameMissing"();
	return 0;
}


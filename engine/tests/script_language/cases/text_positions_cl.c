// profile: Caribbean Legend
// findSubStr refuses a start before the text with an error and -1 (a 1 here fails the check)
native int findSubStr(ref text, string part, int start);

// expect-runtime-error: findSubStr: negative start -1
int fail_findsubstr_start_before_the_text()
{
	string text = "a text of more than sixteen bytes";
	return findSubStr(&text, "z", -1) != -1;
}

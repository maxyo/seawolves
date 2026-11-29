// To Each His Own: findSubStr refuses a start before the text with an error and -1 (a 1 here fails the check)
// expect-runtime-error: findSubStr: negative start -1
int fail_findsubstr_start_before_the_text()
{
	return findSubStr("a text of more than sixteen bytes", "z", -1) != -1;
}

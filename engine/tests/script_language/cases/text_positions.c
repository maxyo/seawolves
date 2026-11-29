// To Each His Own: strlen, strcut and findSubStr count bytes; GetSymbol counts characters
int test_positions_are_bytes()
{
	string word = "Привет";
	return strlen(word) == 12 && strcut(word, 2, 3) == "р" && findSubStr("Привет, мир", "мир", 0) == 14 &&
	       findSubStr("Hello", "LL", 0) == 2 && GetSymbol(word, 1) == "р" && word[0 .. 2] == "П" && word[-2 ..] == "т";
}

// a slice bound outside the text clamps to it, without an error (Caribbean Legend's refusals are its profile's only)
int test_slices_outside_the_text_clamp()
{
	string word = "abc";
	return word[.. -99] == "" && word[9 ..] == "" && word[1 .. 99] == "bc";
}

// expect-runtime-error: Invalid range
int fail_strcut_before_the_text()
{
	string cut = strcut("a text", -1, 0);
	return 0;
}

// findSubStr refuses a start before the text with an error and -1 (a 1 here fails the check)
// expect-runtime-error: findSubStr: negative start -1
int fail_findsubstr_start_before_the_text()
{
	return findSubStr("a text of more than sixteen bytes", "z", -1) != -1;
}

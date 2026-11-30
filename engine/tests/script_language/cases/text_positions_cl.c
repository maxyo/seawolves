// profile: Caribbean Legend
// strlen, strcut and findSubStr count UTF-8 characters; findSubStr ignores the case of Latin and Cyrillic letters
int test_strlen_counts_characters()
{
	return strlen("Привет") == 6 && strlen("abc") == 3 && strlen("") == 0;
}

int test_strcut_cuts_characters()
{
	string word = "Привет";
	string lower = "п" + strcut(word, 1, strlen(word) - 1);
	return strcut(word, 1, 3) == "рив" && lower == "привет" && strcut(word, -2, 0) == "При";
}

// Caribbean Legend counts end - start + 1 in 32 bits: a count past the int range is negative and cuts nothing
int test_strcut_count_past_the_int_range()
{
	return strcut("a text of more than sixteen bytes", -2147483648, 0) == "";
}

int test_findsubstr_finds_characters_in_any_case()
{
	return findSubStr("Привет, мир", "МИР", 0) == 8 && findSubStr("Привет, мир", "мир", 9) == -1 &&
	       findSubStr("Hello", "LL", 0) == 2 && findSubStr("ÀÉ", "àé", 0) == 0 && findSubStr("ab", "abc", 0) == -1 &&
	       findSubStr("Ёж", "ЁЖ", 0) == 0 && findSubStr("ĀŁŊ", "āłŋ", 0) == 0;
}

// slices and indexing count characters too
int test_slices_count_characters()
{
	string word = "Привет";
	return word[1 .. 3] == "ри" && word[-1 ..] == "т" && word[.. 2] == "Пр" && word[0] == "П" && word[5] == "т";
}

// a slice bound outside the text is an error and the text stays whole (a 1 here fails the check)
// expect-runtime-error: String out of bounds
int fail_slice_bound_before_the_text()
{
	string word = "Привет";
	string cut = word[.. -7];
	string from = word[-7 ..];
	string reversed = word[4 .. 2];
	return cut != word || from != word || reversed != word || word[.. -6] != "" || word[-6 ..] != word;
}

// expect-runtime-error: Right index should be greater or equals that left index.
int fail_slice_right_before_left()
{
	string word = "Привет";
	string cut = word[5 .. -3];
	string mixed = word[-2 .. 3];
	return cut != word || mixed != word || word[2 .. 99] != "ивет" || word[9 ..] != "";
}

// expect-runtime-error: Wrong index 6 for string
int fail_index_outside_the_text()
{
	string word = "Привет";
	string past = word[6];
	string before = word[-7];
	return past != "" || before != "" || word[-6] != "П" || word[-1] != "т";
}

int test_findsubstr_start_at_the_int_limit()
{
	return findSubStr("a text of more than sixteen bytes", "z", 2147483647) == -1;
}

// expect-runtime-error: Invalid range
int fail_strcut_beyond_the_last_character()
{
	string cut = strcut("Привет", 0, 6);
	return 0;
}

// findSubStr refuses a start before the text with an error and -1 (a 1 here fails the check)
// expect-runtime-error: findSubStr: negative start -1
int fail_findsubstr_start_before_the_text()
{
	return findSubStr("a text of more than sixteen bytes", "z", -1) != -1;
}

// profile: Caribbean Legend
// A text meets a number as two doubles: the text read as a number (blanks and a + before it skipped, 0 if none)
int test_text_compares_with_numbers_as_doubles()
{
	string half = "50.5";
	string padded = " +7.25";
	string word = "abc";
	return half > 50 && 50 < half && half != 50 && half == 50.5 && 50.5 == half && padded == 7.25 && 7 < padded &&
	       word == 0 && !(half <= 50);
}

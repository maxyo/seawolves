// Backtick literals process C escapes, as Caribbean Legend's lexer; "..." literals keep backslashes
int test_backtick_escapes()
{
	string crlf = `\r\n`;
	return strlen(crlf) == 2 && strlen(`\t\a\b\f\v`) == 5 && `\x41Ж\U0001F600` == "AЖ😀" && `\\` == "\" &&
	       `a\`b` == "a`b" && `\?` == "?" && `a\qb` == "aqb" && "a\nb" != `a\nb` && strlen("\n") == 2 &&
	       `\n` != "n" && `\t` != "t";
}

// a numeric escape takes its full width; one cut by the closing quote ends the text
int test_backtick_escape_edges()
{
	string short_hex = `\x4G1`;
	return strlen(short_hex) == 2 && GetSymbol(short_hex, 1) == "1" && `ab\u12` == "ab";
}

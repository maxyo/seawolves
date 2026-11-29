// expect-error: unclosed_backtick.c(5): string literal not closed before the end of the file
// The file ends inside the literal, after an escape: the lexer stops at the end of the program
int test_open()
{
	string text = `open\
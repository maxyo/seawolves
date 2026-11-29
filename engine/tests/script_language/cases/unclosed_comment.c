// expect-error: unclosed_comment.c(7): comment not closed before the end of the file
// The file ends inside the comment: the lexer stops at the end of the program
int test_open()
{
	return 1;
}
/* open
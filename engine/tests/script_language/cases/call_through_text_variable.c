// A text variable followed by '(' calls nothing (the compiler warns); call name(...) calls the function it names
int calltext_called = 0;
void CallThroughTextTarget() { calltext_called = calltext_called + 1; }
int test_text_variable()
{
	string name = "CallThroughTextTarget";
	name();
	call name();
	return calltext_called == 1;
}

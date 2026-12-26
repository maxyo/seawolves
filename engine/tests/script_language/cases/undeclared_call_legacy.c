// expect-error: unexpected 'UndeclaredCallNowhere' in expression
// To Each His Own, as the original engine: a call of a function nothing declares is refused when compiled
int test_undeclared()
{
	return UndeclaredCallNowhere(1);
}

// loaded by undeclared_call_cl.c (not a test case: .h)
int UndeclaredCallLoaded(int n)
{
	return n + 1;
}

string UndeclaredCallLoadedText()
{
	return "word";
}

void UndeclaredCallLoadedFill(ref out)
{
	out.kind = "export";
}

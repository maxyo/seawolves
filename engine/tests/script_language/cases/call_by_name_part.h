// loaded by call_by_name.c (not a test case: .h): functions the case calls by their names only
int CallByNameLoaded()
{
	return 7;
}

void CallByNameLoadedFill(ref target)
{
	target.kind = "export";
}

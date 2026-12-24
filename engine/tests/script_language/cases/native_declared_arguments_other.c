// The native of native_declared_arguments.c declared with one argument.
#libriary "script_check_test_library"

native int ScriptCheckDeclaredArguments(float a);
native int ScriptCheckTwice(int a, string b);

int test_one_argument()
{
	string text = "kept";
	return ScriptCheckDeclaredArguments(0.5) == 7 && text == "kept";
}

int test_other_declaration()
{
	string text = "kept";
	return ScriptCheckTwice(4, "more") == -1 && text == "kept";
}

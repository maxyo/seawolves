// The native of native_declared_arguments.c declared with one argument.
#libriary "script_check_test_library"

native int ScriptCheckDeclaredArguments(float a);

int test_one_argument()
{
	string text = "kept";
	return ScriptCheckDeclaredArguments(0.5) == 7 && text == "kept";
}

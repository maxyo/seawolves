// A native declared with the arguments it takes (native_other_declaration.c declares it with others).
#libriary "script_check_test_library"

native int ScriptCheckTwice(int a);

int test_own_declaration()
{
	return ScriptCheckTwice(4) == 8;
}

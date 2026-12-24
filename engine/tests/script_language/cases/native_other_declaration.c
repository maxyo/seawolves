// The native of native_own_declaration.c declared with two arguments (IFUNCINFO::pOtherDeclaration): the call drops
// them, the values around it stay as they were.
#libriary "script_check_test_library"

native int ScriptCheckTwice(int a, string b);

int test_other_declaration()
{
	string text = "kept";
	return ScriptCheckTwice(4, "more") == -1 && text == "kept";
}

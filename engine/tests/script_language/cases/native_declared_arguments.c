// A native that takes its declaration's arguments (IFUNCINFO::bDeclaredArguments) binds to this declaration's three,
// and the call drops them: the values around the call stay as they were (native_declared_arguments_other.c declares
// the same native with one).
#libriary "script_check_test_library"

native int ScriptCheckDeclaredArguments(int a, string b, ref c);
native int ScriptCheckTwice(int a);

object holder;

int test_three_arguments()
{
	int before = 5;
	int answer = ScriptCheckDeclaredArguments(1, "two", &holder) + before;
	return answer == 12 && before == 5;
}

int test_own_declaration()
{
	return ScriptCheckTwice(4) == 8;
}

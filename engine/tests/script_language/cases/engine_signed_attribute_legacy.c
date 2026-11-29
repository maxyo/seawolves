// The narrow model keeps the engine's unsigned text of a negative int: its saves hold that text
#libriary "script_check_test_library"
native void ScriptCheckSetSigned(ref holder, int value);
object holder;

int test_engine_negative_int_text()
{
	ScriptCheckSetSigned(&holder, -1);
	return holder.number == "4294967295";
}

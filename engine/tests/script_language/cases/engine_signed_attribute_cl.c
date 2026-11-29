// profile: Caribbean Legend
// An engine int written to an attribute reads back as the number in the wide model: -1 is -1, not 4294967295
#libriary "script_check_test_library"
native void ScriptCheckSetSigned(ref holder, int value);
object holder;

int test_engine_negative_int()
{
	ScriptCheckSetSigned(&holder, -1);
	int read = holder.number;
	return read == -1 && holder.number == "-1";
}

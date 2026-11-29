// An entity's message answers as the scripts read them with 32-bit ints (the engine's ScriptCheckAnswers entity of
// the script check): a signed "none" is -1, and so is the unsigned 0xFFFFFFFF, cut to 32 bits.
object answers;

int test_signed_none()
{
	CreateEntity(&answers, "ScriptCheckAnswers");
	return SendMessage(&answers, "l", 1) == -1;
}

int test_unsigned_value_cut()
{
	CreateEntity(&answers, "ScriptCheckAnswers");
	return SendMessage(&answers, "l", 2) == -1;
}

int test_negative_argument()
{
	CreateEntity(&answers, "ScriptCheckAnswers");
	return SendMessage(&answers, "ll", 3, -7) == -7;
}
